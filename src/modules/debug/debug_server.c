#include "modules/debug/debug_server.h"

#ifdef DEBUG_SERVER

#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "modules/cga/cga.h"
#include "modules/chipset/ppi.h"
#include "utils/utils.h"
#include "vxt/cpu.h"

#define LINE_MAX_LEN 4096
#define CMD_QUEUE_SIZE 32
#define TRACE_SIZE 4096
#define WATCH_ACCESS_READ  1u
#define WATCH_ACCESS_WRITE 2u

enum {
    EVT_WATCH_INTERRUPT = 1,
    EVT_WATCH_SEGMENT = 2,
    EVT_WATCH_IO = 3,
};

static uint32_t linear_ip(void) {
    vxt_registers_t *r = vxt_machine_registers();
    return ((((uint32_t)r->cs) << 4) + (uint32_t)r->ip) & 0xFFFFF;
}

static void json_hex_byte(char *out, uint8_t value) {
    static const char digits[] = "0123456789abcdef";
    out[0] = digits[(value >> 4) & 0xF];
    out[1] = digits[value & 0xF];
}

static int send_all(int fd, const char *buf, size_t len) {
    while (len > 0) {
        ssize_t sent = send(fd, buf, len, 0);
        if (sent < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        buf += sent;
        len -= (size_t)sent;
    }
    return 0;
}

static void send_line(vxt_debug_server_t *srv, const char *line) {
    int fd;
    mtx_lock(&srv->lock);
    fd = srv->client_fd;
    mtx_unlock(&srv->lock);
    if (fd >= 0)
        send_all(fd, line, strlen(line));
}

/* Count active items in each debug list. */
static void count_debug_items(vxt_debug_server_t *srv, int *bp, int *wp, int *ew) {
    *bp = 0; *wp = 0; *ew = 0;
    for (int i = 0; i < 64; i++) if (srv->breakpoints[i].active) (*bp)++;
    for (int i = 0; i < 16; i++) if (srv->watches[i].active) (*wp)++;
    for (int i = 0; i < 16; i++) if (srv->event_watches[i].active) (*ew)++;
}

/* Build and send a JSON response with debug context appended.
   'body' contains the inner JSON fields WITHOUT the outer braces, e.g.:
     "\"ok\":true,\"index\":0"
   The function wraps it as:
     {"ok":true,"index":0,"_cpu_halted":true,"_breakpoints":1,...}\n  */
static void send_response(vxt_debug_server_t *srv, const char *body) {
    char line[LINE_MAX_LEN];
    int bp, wp, ew;
    count_debug_items(srv, &bp, &wp, &ew);
    snprintf(line, sizeof(line),
             "{%s,\"_cpu_halted\":%s,\"_breakpoints\":%d,"
             "\"_watchpoints\":%d,\"_event_watches\":%d}\n",
             body, srv->halted ? "true" : "false", bp, wp, ew);
    send_line(srv, line);
}

static void clear_connection(vxt_debug_server_t *srv) {
    if (srv->client_fd >= 0) {
        shutdown(srv->client_fd, SHUT_RDWR);
        close(srv->client_fd);
        srv->client_fd = -1;
    }
    /* Keep the debug session engaged across socket disconnects so the MCP
       bridge (which opens a new TCP connection per tool call) doesn't cause
       the frontend to fall back to vxt_machine_step() between calls. */
    srv->connected = false;
    srv->stop_notified = false;
}

static bool queue_command(vxt_debug_server_t *srv, const char *line) {
    unsigned int next = (srv->command_write + 1u) & (CMD_QUEUE_SIZE - 1u);
    if (next == srv->command_read)
        return false;
    utils_strlcpy(srv->command_queue[srv->command_write], line,
                  sizeof(srv->command_queue[srv->command_write]));
    srv->command_write = next;
    return true;
}

static int server_thread_main(void *userdata) {
    vxt_debug_server_t *srv = (vxt_debug_server_t *)userdata;

    while (!srv->stop_thread) {
        struct sockaddr_in addr;
        socklen_t addr_len = sizeof(addr);
        int fd = accept(srv->listen_fd, (struct sockaddr *)&addr, &addr_len);
        if (fd < 0) {
            if (errno == EINTR)
                continue;
            if (srv->stop_thread)
                break;
            continue;
        }

        mtx_lock(&srv->lock);
        if (srv->client_fd >= 0)
            close(srv->client_fd);
        srv->client_fd = fd;
        srv->connected = true;
        /* Do NOT auto-engage or auto-halt on accept.  A probe-style tool call
           (vxt_status, vxt_mem_read, ...) must not freeze the machine; only
           explicit "stop" or "step" commands should halt the CPU.  See
           handle_stop / handle_step which set engaged=true + halted=true. */
        srv->stop_notified = false;
        mtx_unlock(&srv->lock);

        for (;;) {
            char line[LINE_MAX_LEN];
            size_t used = 0;
            bool closed = false;

            while (used + 1 < sizeof(line)) {
                char ch;
                ssize_t r = recv(fd, &ch, 1, 0);
                if (r <= 0) {
                    closed = true;
                    break;
                }
                if (ch == '\n')
                    break;
                line[used++] = ch;
            }
            line[used] = '\0';

            if (closed)
                break;

            mtx_lock(&srv->lock);
            if (!queue_command(srv, line)) {
                send_all(fd, "{\"ok\":false,\"error\":\"queue_full\"}\n", 40);
            }
            mtx_unlock(&srv->lock);
        }

        mtx_lock(&srv->lock);
        clear_connection(srv);
        mtx_unlock(&srv->lock);
    }

    return 0;
}

static bool parse_uint_field(const char *line, const char *key, uint32_t *value) {
    const char *p = strstr(line, key);
    char *end;
    if (!p)
        return false;
    p += strlen(key);
    *value = (uint32_t)strtoul(p, &end, 0);
    return end != p;
}

static bool parse_string_field(const char *line, const char *key, char *out, size_t out_size) {
    const char *p = strstr(line, key);
    size_t n = 0;
    if (!p)
        return false;
    p += strlen(key);
    while (*p && *p != '"' && n + 1 < out_size)
        out[n++] = *p++;
    out[n] = '\0';
    return true;
}

static uint16_t *lookup_register(vxt_registers_t *r, const char *name) {
    if (utils_strcmp(name, "ax") == 0) return &r->ax;
    if (utils_strcmp(name, "bx") == 0) return &r->bx;
    if (utils_strcmp(name, "cx") == 0) return &r->cx;
    if (utils_strcmp(name, "dx") == 0) return &r->dx;
    if (utils_strcmp(name, "sp") == 0) return &r->sp;
    if (utils_strcmp(name, "bp") == 0) return &r->bp;
    if (utils_strcmp(name, "si") == 0) return &r->si;
    if (utils_strcmp(name, "di") == 0) return &r->di;
    if (utils_strcmp(name, "cs") == 0) return &r->cs;
    if (utils_strcmp(name, "ss") == 0) return &r->ss;
    if (utils_strcmp(name, "ds") == 0) return &r->ds;
    if (utils_strcmp(name, "es") == 0) return &r->es;
    if (utils_strcmp(name, "ip") == 0) return &r->ip;
    if (utils_strcmp(name, "flags") == 0) return &r->flags;
    return NULL;
}

static void record_trace(vxt_debug_server_t *srv) {
    vxt_registers_t *r = vxt_machine_registers();
    vxt_debug_trace_entry_t *entry = &srv->trace[srv->trace_head & (TRACE_SIZE - 1u)];
    uint32_t addr = linear_ip();
    entry->step = srv->step_counter;
    entry->linear = addr;
    entry->cs = r->cs;
    entry->ip = r->ip;
    for (int i = 0; i < 4; i++)
        entry->bytes[i] = vxt_bus_read((addr + (uint32_t)i) & 0xFFFFF);
    srv->trace_head++;
}

static bool breakpoint_hit(vxt_debug_server_t *srv, uint32_t addr) {
    for (int i = 0; i < 64; i++) {
        if (srv->breakpoints[i].active && srv->breakpoints[i].addr == addr)
            return true;
    }
    return false;
}

static bool watch_hit(vxt_debug_server_t *srv, uint32_t addr, uint8_t access) {
    for (int i = 0; i < 16; i++) {
        uint32_t end;
        if (!srv->watches[i].active)
            continue;
        if (!(srv->watches[i].access & access))
            continue;
        end = srv->watches[i].addr + srv->watches[i].length;
        if (addr >= srv->watches[i].addr && addr < end)
            return true;
    }
    return false;
}

static bool event_watch_hit(vxt_debug_server_t *srv, vxt_debug_event_t event) {
    for (int i = 0; i < 16; i++) {
        if (!srv->event_watches[i].active)
            continue;
        if (srv->event_watches[i].type == EVT_WATCH_INTERRUPT &&
            event.type == VXT_DEBUG_EVENT_INTERRUPT &&
            srv->event_watches[i].value == event.value)
            return true;
        if (srv->event_watches[i].type == EVT_WATCH_SEGMENT &&
            event.type == VXT_DEBUG_EVENT_SEGMENT_LOAD &&
            srv->event_watches[i].value == event.value)
            return true;
        if (srv->event_watches[i].type == EVT_WATCH_IO &&
            (event.type == VXT_DEBUG_EVENT_IO_IN || event.type == VXT_DEBUG_EVENT_IO_OUT) &&
            srv->event_watches[i].value == event.value)
            return true;
    }
    return false;
}

static void send_stop(vxt_debug_server_t *srv, const char *reason) {
    char line[256];
    vxt_registers_t *r = vxt_machine_registers();
    snprintf(line, sizeof(line),
             "{\"event\":\"stopped\",\"reason\":\"%s\",\"cs\":%u,\"ip\":%u,\"linear\":%u}\n",
             reason, (unsigned)r->cs, (unsigned)r->ip, (unsigned)linear_ip());
    send_line(srv, line);
    srv->stop_notified = true;
}

/* Returns the number of CPU cycles consumed, or 0 if execution was halted. */
static unsigned int step_once(vxt_debug_server_t *srv) {
    uint32_t before = linear_ip();
    vxt_step_t step;
    srv->last_event_pending = false;
    record_trace(srv);
    step = vxt_cpu_step();
    vxt_update_timers(step.cycles);
    srv->step_counter++;

    if (watch_hit(srv, before, WATCH_ACCESS_READ) || watch_hit(srv, linear_ip(), WATCH_ACCESS_WRITE)) {
        srv->halted = true;
        send_stop(srv, "watchpoint");
        return 0;
    }
    if (srv->last_event_pending && event_watch_hit(srv, srv->last_event)) {
        srv->halted = true;
        send_stop(srv, "event_watch");
        return 0;
    }
    if (breakpoint_hit(srv, linear_ip())) {
        srv->halted = true;
        send_stop(srv, "breakpoint");
        return 0;
    }
    if (step.undocumented) {
        srv->halted = true;
        send_stop(srv, step.div_zero ? "div_zero" : "undocumented");
        return 0;
    }
    return step.cycles;
}

static void handle_status(vxt_debug_server_t *srv, const char *line) {
    (void)line;
    char body[512];
    vxt_registers_t *r = vxt_machine_registers();
    snprintf(body, sizeof(body),
             "\"ok\":true,\"halted\":%s,\"cs\":%u,\"ip\":%u,\"flags\":%u,"
             "\"linear\":%u,\"session\":\"%s\"",
             srv->halted ? "true" : "false",
             (unsigned)r->cs, (unsigned)r->ip, (unsigned)r->flags,
             (unsigned)linear_ip(), srv->session_id);
    send_response(srv, body);
}

static void handle_reg_read(vxt_debug_server_t *srv, const char *line) {
    char name[32];
    uint16_t *reg;
    char body[128];
    vxt_registers_t *r = vxt_machine_registers();
    if (!parse_string_field(line, "\"reg\":\"", name, sizeof(name))) {
        send_response(srv, "\"ok\":false,\"error\":\"missing_reg\"");
        return;
    }
    reg = lookup_register(r, name);
    if (!reg) {
        send_response(srv, "\"ok\":false,\"error\":\"bad_reg\"");
        return;
    }
    snprintf(body, sizeof(body), "\"ok\":true,\"reg\":\"%s\",\"value\":%u", name, (unsigned)*reg);
    send_response(srv, body);
}

static void handle_reg_write(vxt_debug_server_t *srv, const char *line) {
    char name[32];
    uint32_t value;
    uint16_t *reg;
    char body[128];
    vxt_registers_t *r = vxt_machine_registers();
    if (!parse_string_field(line, "\"reg\":\"", name, sizeof(name)) ||
        !parse_uint_field(line, "\"value\":", &value)) {
        send_response(srv, "\"ok\":false,\"error\":\"bad_args\"");
        return;
    }
    reg = lookup_register(r, name);
    if (!reg) {
        send_response(srv, "\"ok\":false,\"error\":\"bad_reg\"");
        return;
    }
    *reg = (uint16_t)value;
    snprintf(body, sizeof(body), "\"ok\":true,\"reg\":\"%s\",\"value\":%u", name, (unsigned)*reg);
    send_response(srv, body);
}

static void handle_mem_read(vxt_debug_server_t *srv, const char *line) {
    uint32_t addr = 0, length = 0;
    char body[LINE_MAX_LEN];
    size_t pos = 0;
    if (!parse_uint_field(line, "\"addr\":", &addr) ||
        !parse_uint_field(line, "\"length\":", &length) ||
        length > 256) {
        send_response(srv, "\"ok\":false,\"error\":\"bad_args\"");
        return;
    }

    pos += (size_t)snprintf(body + pos, sizeof(body) - pos, "\"ok\":true,\"addr\":%u,\"data\":\"", (unsigned)(addr & 0xFFFFF));
    for (uint32_t i = 0; i < length && pos + 3 < sizeof(body); i++) {
        json_hex_byte(body + pos, vxt_bus_read((addr + i) & 0xFFFFF));
        pos += 2;
    }
    pos += (size_t)snprintf(body + pos, sizeof(body) - pos, "\"");
    send_response(srv, body);
}

static int hex_value(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

static void handle_mem_write(vxt_debug_server_t *srv, const char *line) {
    uint32_t addr = 0;
    char data[1024];
    if (!parse_uint_field(line, "\"addr\":", &addr) ||
        !parse_string_field(line, "\"data\":\"", data, sizeof(data))) {
        send_response(srv, "\"ok\":false,\"error\":\"bad_args\"");
        return;
    }

    for (size_t i = 0; data[i] && data[i + 1]; i += 2) {
        int hi = hex_value(data[i]);
        int lo = hex_value(data[i + 1]);
        if (hi < 0 || lo < 0)
            break;
        vxt_bus_write((addr + (uint32_t)(i / 2)) & 0xFFFFF, (uint8_t)((hi << 4) | lo));
    }
    send_response(srv, "\"ok\":true");
}

static void handle_bp_set(vxt_debug_server_t *srv, const char *line) {
    uint32_t addr = 0;
    char body[128];
    if (!parse_uint_field(line, "\"addr\":", &addr)) {
        send_response(srv, "\"ok\":false,\"error\":\"missing_addr\"");
        return;
    }
    for (int i = 0; i < 64; i++) {
        if (!srv->breakpoints[i].active) {
            srv->breakpoints[i].active = true;
            srv->breakpoints[i].addr = addr & 0xFFFFF;
            snprintf(body, sizeof(body), "\"ok\":true,\"index\":%d,\"addr\":%u", i, (unsigned)srv->breakpoints[i].addr);
            send_response(srv, body);
            return;
        }
    }
    send_response(srv, "\"ok\":false,\"error\":\"bp_full\"");
}

static void handle_bp_clear(vxt_debug_server_t *srv, const char *line) {
    uint32_t index = 0;
    if (!parse_uint_field(line, "\"index\":", &index) || index >= 64) {
        send_response(srv, "\"ok\":false,\"error\":\"bad_index\"");
        return;
    }
    srv->breakpoints[index].active = false;
    send_response(srv, "\"ok\":true");
}

static void handle_bp_list(vxt_debug_server_t *srv, const char *line) {
    (void)line;
    char body[LINE_MAX_LEN];
    size_t pos = 0;
    pos += (size_t)snprintf(body + pos, sizeof(body) - pos, "\"ok\":true,\"breakpoints\":[");
    bool first = true;
    for (int i = 0; i < 64; i++) {
        if (!srv->breakpoints[i].active)
            continue;
        pos += (size_t)snprintf(body + pos, sizeof(body) - pos,
                                "%s{\"index\":%d,\"addr\":%u}",
                                first ? "" : ",", i, (unsigned)srv->breakpoints[i].addr);
        first = false;
    }
    pos += (size_t)snprintf(body + pos, sizeof(body) - pos, "]");
    send_response(srv, body);
}

static void handle_watch_set(vxt_debug_server_t *srv, const char *line) {
    uint32_t addr = 0, length = 1;
    char access_name[16];
    uint8_t access = WATCH_ACCESS_READ | WATCH_ACCESS_WRITE;
    char body[128];
    if (!parse_uint_field(line, "\"addr\":", &addr)) {
        send_response(srv, "\"ok\":false,\"error\":\"missing_addr\"");
        return;
    }
    parse_uint_field(line, "\"length\":", &length);
    if (parse_string_field(line, "\"access\":\"", access_name, sizeof(access_name))) {
        if (utils_strcmp(access_name, "read") == 0)
            access = WATCH_ACCESS_READ;
        else if (utils_strcmp(access_name, "write") == 0)
            access = WATCH_ACCESS_WRITE;
    }
    for (int i = 0; i < 16; i++) {
        if (!srv->watches[i].active) {
            srv->watches[i].active = true;
            srv->watches[i].addr = addr & 0xFFFFF;
            srv->watches[i].length = length ? length : 1;
            srv->watches[i].access = access;
            snprintf(body, sizeof(body), "\"ok\":true,\"index\":%d", i);
            send_response(srv, body);
            return;
        }
    }
    send_response(srv, "\"ok\":false,\"error\":\"watch_full\"");
}

static void handle_watch_clear(vxt_debug_server_t *srv, const char *line) {
    uint32_t index = 0;
    if (!parse_uint_field(line, "\"index\":", &index) || index >= 16) {
        send_response(srv, "\"ok\":false,\"error\":\"bad_index\"");
        return;
    }
    srv->watches[index].active = false;
    send_response(srv, "\"ok\":true");
}

static void handle_watch_list(vxt_debug_server_t *srv, const char *line) {
    (void)line;
    char body[LINE_MAX_LEN];
    size_t pos = 0;
    pos += (size_t)snprintf(body + pos, sizeof(body) - pos, "\"ok\":true,\"watches\":[");
    bool first = true;
    for (int i = 0; i < 16; i++) {
        if (!srv->watches[i].active)
            continue;
        pos += (size_t)snprintf(body + pos, sizeof(body) - pos,
                                "%s{\"index\":%d,\"addr\":%u,\"length\":%u,\"access\":%u}",
                                first ? "" : ",", i,
                                (unsigned)srv->watches[i].addr,
                                (unsigned)srv->watches[i].length,
                                (unsigned)srv->watches[i].access);
        first = false;
    }
    pos += (size_t)snprintf(body + pos, sizeof(body) - pos, "]");
    send_response(srv, body);
}

static void handle_evt_watch_set(vxt_debug_server_t *srv, const char *line) {
    char type[16];
    uint32_t value = 0;
    char body[128];
    if (!parse_string_field(line, "\"type\":\"", type, sizeof(type)) ||
        !parse_uint_field(line, "\"value\":", &value)) {
        send_response(srv, "\"ok\":false,\"error\":\"bad_args\"");
        return;
    }
    for (int i = 0; i < 16; i++) {
        if (!srv->event_watches[i].active) {
            srv->event_watches[i].active = true;
            srv->event_watches[i].value = (uint16_t)value;
            if (utils_strcmp(type, "interrupt") == 0)
                srv->event_watches[i].type = EVT_WATCH_INTERRUPT;
            else if (utils_strcmp(type, "segment") == 0)
                srv->event_watches[i].type = EVT_WATCH_SEGMENT;
            else
                srv->event_watches[i].type = EVT_WATCH_IO;
            snprintf(body, sizeof(body), "\"ok\":true,\"index\":%d", i);
            send_response(srv, body);
            return;
        }
    }
    send_response(srv, "\"ok\":false,\"error\":\"evt_watch_full\"");
}

static void handle_evt_watch_clear(vxt_debug_server_t *srv, const char *line) {
    uint32_t index = 0;
    if (!parse_uint_field(line, "\"index\":", &index) || index >= 16) {
        send_response(srv, "\"ok\":false,\"error\":\"bad_index\"");
        return;
    }
    srv->event_watches[index].active = false;
    send_response(srv, "\"ok\":true");
}

static void handle_evt_watch_list(vxt_debug_server_t *srv, const char *line) {
    (void)line;
    char body[LINE_MAX_LEN];
    size_t pos = 0;
    pos += (size_t)snprintf(body + pos, sizeof(body) - pos, "\"ok\":true,\"event_watches\":[");
    bool first = true;
    for (int i = 0; i < 16; i++) {
        if (!srv->event_watches[i].active)
            continue;
        pos += (size_t)snprintf(body + pos, sizeof(body) - pos,
                                "%s{\"index\":%d,\"type\":%u,\"value\":%u}",
                                first ? "" : ",", i,
                                (unsigned)srv->event_watches[i].type,
                                (unsigned)srv->event_watches[i].value);
        first = false;
    }
    pos += (size_t)snprintf(body + pos, sizeof(body) - pos, "]");
    send_response(srv, body);
}

static void handle_trace_dump(vxt_debug_server_t *srv, const char *line) {
    uint32_t count = 16;
    char body[LINE_MAX_LEN];
    size_t pos = 0;
    parse_uint_field(line, "\"count\":", &count);
    if (count > 64)
        count = 64;
    pos += (size_t)snprintf(body + pos, sizeof(body) - pos, "\"ok\":true,\"trace\":[");
    for (uint32_t i = 0; i < count && i < srv->trace_head; i++) {
        uint32_t idx = (srv->trace_head - count + i) & (TRACE_SIZE - 1u);
        vxt_debug_trace_entry_t *e = &srv->trace[idx];
        pos += (size_t)snprintf(body + pos, sizeof(body) - pos,
                                "%s{\"step\":%u,\"linear\":%u,\"cs\":%u,\"ip\":%u}",
                                (i > 0) ? "," : "",
                                (unsigned)e->step, (unsigned)e->linear,
                                (unsigned)e->cs, (unsigned)e->ip);
    }
    pos += (size_t)snprintf(body + pos, sizeof(body) - pos, "]");
    send_response(srv, body);
}

// ── Keyboard support ─────────────────────────────────────────────────────

#define KEY_TAP_CYCLES     5000

typedef struct {
    uint8_t scancode;
    bool shift;
} ascii_key_t;

// ASCII (0-127) to XT scan code set 1.  scancode==0 means unmapped.
static const ascii_key_t ascii_to_key[128] = {
    ['\b'] = {0x0E, false},
    ['\t'] = {0x0F, false},
    ['\n'] = {0x1C, false},
    ['\r'] = {0x1C, false},
    [0x1B] = {0x01, false},  // Escape
    [' ']  = {0x39, false},
    ['!']  = {0x02, true},  ['@'] = {0x03, true},  ['#'] = {0x04, true},
    ['$']  = {0x05, true},  ['%'] = {0x06, true},  ['^'] = {0x07, true},
    ['&']  = {0x08, true},  ['*'] = {0x09, true},  ['('] = {0x0A, true},
    [')']  = {0x0B, true},
    ['0']  = {0x0B, false}, ['1'] = {0x02, false}, ['2'] = {0x03, false},
    ['3']  = {0x04, false}, ['4'] = {0x05, false}, ['5'] = {0x06, false},
    ['6']  = {0x07, false}, ['7'] = {0x08, false}, ['8'] = {0x09, false},
    ['9']  = {0x0A, false},
    ['-']  = {0x0C, false}, ['_'] = {0x0C, true},
    ['=']  = {0x0D, false}, ['+'] = {0x0D, true},
    ['[']  = {0x1A, false}, ['{'] = {0x1A, true},
    [']']  = {0x1B, false}, ['}'] = {0x1B, true},
    [';']  = {0x27, false}, [':'] = {0x27, true},
    ['\''] = {0x28, false}, ['"'] = {0x28, true},
    ['`']  = {0x29, false}, ['~'] = {0x29, true},
    ['\\'] = {0x2B, false}, ['|'] = {0x2B, true},
    [',']  = {0x33, false}, ['<'] = {0x33, true},
    ['.']  = {0x34, false}, ['>'] = {0x34, true},
    ['/']  = {0x35, false}, ['?'] = {0x35, true},
    ['a']  = {0x1E, false}, ['A'] = {0x1E, true},
    ['b']  = {0x30, false}, ['B'] = {0x30, true},
    ['c']  = {0x2E, false}, ['C'] = {0x2E, true},
    ['d']  = {0x20, false}, ['D'] = {0x20, true},
    ['e']  = {0x12, false}, ['E'] = {0x12, true},
    ['f']  = {0x21, false}, ['F'] = {0x21, true},
    ['g']  = {0x22, false}, ['G'] = {0x22, true},
    ['h']  = {0x23, false}, ['H'] = {0x23, true},
    ['i']  = {0x17, false}, ['I'] = {0x17, true},
    ['j']  = {0x24, false}, ['J'] = {0x24, true},
    ['k']  = {0x25, false}, ['K'] = {0x25, true},
    ['l']  = {0x26, false}, ['L'] = {0x26, true},
    ['m']  = {0x32, false}, ['M'] = {0x32, true},
    ['n']  = {0x31, false}, ['N'] = {0x31, true},
    ['o']  = {0x18, false}, ['O'] = {0x18, true},
    ['p']  = {0x19, false}, ['P'] = {0x19, true},
    ['q']  = {0x10, false}, ['Q'] = {0x10, true},
    ['r']  = {0x13, false}, ['R'] = {0x13, true},
    ['s']  = {0x1F, false}, ['S'] = {0x1F, true},
    ['t']  = {0x14, false}, ['T'] = {0x14, true},
    ['u']  = {0x16, false}, ['U'] = {0x16, true},
    ['v']  = {0x2F, false}, ['V'] = {0x2F, true},
    ['w']  = {0x11, false}, ['W'] = {0x11, true},
    ['x']  = {0x2D, false}, ['X'] = {0x2D, true},
    ['y']  = {0x15, false}, ['Y'] = {0x15, true},
    ['z']  = {0x2C, false}, ['Z'] = {0x2C, true},
};

typedef struct {
    const char *name;
    uint8_t scancode;
} named_key_t;

static const named_key_t named_keys[] = {
    {"esc",        0x01}, {"escape",     0x01},
    {"1",          0x02}, {"2",          0x03}, {"3",          0x04},
    {"4",          0x05}, {"5",          0x06}, {"6",          0x07},
    {"7",          0x08}, {"8",          0x09}, {"9",          0x0A},
    {"0",          0x0B},
    {"minus",      0x0C}, {"equals",     0x0D},
    {"backspace",  0x0E}, {"bksp",       0x0E},
    {"tab",        0x0F},
    {"q",          0x10}, {"w",          0x11}, {"e",          0x12},
    {"r",          0x13}, {"t",          0x14}, {"y",          0x15},
    {"u",          0x16}, {"i",          0x17}, {"o",          0x18},
    {"p",          0x19},
    {"lbracket",   0x1A}, {"rbracket",   0x1B},
    {"enter",      0x1C}, {"return",     0x1C},
    {"ctrl",       0x1D}, {"lctrl",      0x1D},
    {"a",          0x1E}, {"s",          0x1F}, {"d",          0x20},
    {"f",          0x21}, {"g",          0x22}, {"h",          0x23},
    {"j",          0x24}, {"k",          0x25}, {"l",          0x26},
    {"semicolon",  0x27}, {"quote",      0x28}, {"backtick",   0x29},
    {"lshift",     0x2A},
    {"backslash",  0x2B},
    {"z",          0x2C}, {"x",          0x2D}, {"c",          0x2E},
    {"v",          0x2F}, {"b",          0x30}, {"n",          0x31},
    {"m",          0x32},
    {"comma",      0x33}, {"period",     0x34}, {"slash",      0x35},
    {"rshift",     0x36},
    {"prtsc",      0x37},
    {"alt",        0x38}, {"lalt",       0x38},
    {"space",      0x39},
    {"capslock",   0x3A},
    {"f1",         0x3B}, {"f2",         0x3C}, {"f3",         0x3D},
    {"f4",         0x3E}, {"f5",         0x3F}, {"f6",         0x40},
    {"f7",         0x41}, {"f8",         0x42}, {"f9",         0x43},
    {"f10",        0x44},
    {"numlock",    0x45}, {"scrolllock", 0x46},
    {"home",       0x47}, {"up",         0x48}, {"pgup",       0x49},
    {"numminus",   0x4A},
    {"left",       0x4B}, {"num5",       0x4C}, {"right",      0x4D},
    {"numplus",    0x4E},
    {"end",        0x4F}, {"down",       0x50}, {"pgdn",       0x51},
    {"ins",        0x52}, {"insert",     0x52},
    {"del",        0x53}, {"delete",     0x53},
};

static int lookup_named_key(const char *name) {
    for (size_t i = 0; i < sizeof(named_keys) / sizeof(named_keys[0]); i++) {
        if (utils_strcmp(name, named_keys[i].name) == 0)
            return named_keys[i].scancode;
    }
    return -1;
}

/* Run the CPU for approximately 'budget' cycles without debug checks. */
static void run_cycles(unsigned int budget) {
    (void)vxt_machine_step(budget);
}

static void tap_key(vxt_ppi_t *ppi, uint8_t scancode) {
    vxt_ppi_push_event(ppi, scancode);
    run_cycles(KEY_TAP_CYCLES);
    vxt_ppi_push_event(ppi, scancode | 0x80u);
    run_cycles(KEY_TAP_CYCLES);
}

static void tap_shifted_key(vxt_ppi_t *ppi, uint8_t scancode) {
    vxt_ppi_push_event(ppi, 0x2A);              // LShift make
    run_cycles(KEY_TAP_CYCLES);
    vxt_ppi_push_event(ppi, scancode);           // key make
    run_cycles(KEY_TAP_CYCLES);
    vxt_ppi_push_event(ppi, scancode | 0x80u);   // key break
    run_cycles(KEY_TAP_CYCLES);
    vxt_ppi_push_event(ppi, 0xAA);              // LShift break
    run_cycles(KEY_TAP_CYCLES);
}

static void handle_key(vxt_debug_server_t *srv, const char *line) {
    uint32_t scancode = 0;
    char body[128];
    vxt_peripheral_t *p;

    if (!parse_uint_field(line, "\"scancode\":", &scancode) || scancode > 255) {
        send_response(srv, "\"ok\":false,\"error\":\"bad_args\"");
        return;
    }

    p = vxt_peripheral_find_class(VXT_CLASS_PPI);
    if (!p) {
        send_response(srv, "\"ok\":false,\"error\":\"no_ppi\"");
        return;
    }

    vxt_ppi_push_event((vxt_ppi_t *)p, (uint8_t)scancode);
    snprintf(body, sizeof(body), "\"ok\":true,\"scancode\":%u", (unsigned)scancode);
    send_response(srv, body);
}

static void handle_key_tap(vxt_debug_server_t *srv, const char *line) {
    uint32_t scancode_val = 0;
    char key_name[32];
    uint8_t scancode;
    char body[128];
    vxt_peripheral_t *p;

    p = vxt_peripheral_find_class(VXT_CLASS_PPI);
    if (!p) {
        send_response(srv, "\"ok\":false,\"error\":\"no_ppi\"");
        return;
    }

    if (parse_string_field(line, "\"key\":\"", key_name, sizeof(key_name))) {
        int sc = lookup_named_key(key_name);
        if (sc < 0) {
            send_response(srv, "\"ok\":false,\"error\":\"unknown_key\"");
            return;
        }
        scancode = (uint8_t)sc;
    } else if (parse_uint_field(line, "\"scancode\":", &scancode_val) && scancode_val <= 0x7F) {
        scancode = (uint8_t)scancode_val;
    } else {
        send_response(srv, "\"ok\":false,\"error\":\"bad_args\"");
        return;
    }

    tap_key((vxt_ppi_t *)p, scancode);
    snprintf(body, sizeof(body), "\"ok\":true,\"scancode\":%u", (unsigned)scancode);
    send_response(srv, body);
}

static void handle_key_string(vxt_debug_server_t *srv, const char *line) {
    char text[1024];
    char body[128];
    vxt_peripheral_t *p;
    vxt_ppi_t *ppi;
    uint32_t count = 0;

    if (!parse_string_field(line, "\"text\":\"", text, sizeof(text))) {
        send_response(srv, "\"ok\":false,\"error\":\"bad_args\"");
        return;
    }

    p = vxt_peripheral_find_class(VXT_CLASS_PPI);
    if (!p) {
        send_response(srv, "\"ok\":false,\"error\":\"no_ppi\"");
        return;
    }
    ppi = (vxt_ppi_t *)p;

    for (size_t i = 0; text[i]; i++) {
        unsigned char ch = (unsigned char)text[i];
        const ascii_key_t *key;

        // Handle JSON escape sequences (parse_string_field doesn't unescape).
        if (ch == '\\' && text[i + 1]) {
            switch (text[i + 1]) {
            case 'n':  ch = '\n'; break;
            case 'r':  ch = '\r'; break;
            case 't':  ch = '\t'; break;
            case 'b':  ch = '\b'; break;
            case '\\': ch = '\\'; break;
            case '/':  ch = '/';  break;
            default:   i++; continue;  // skip unknown escape
            }
            i++;
        }

        if (ch >= 128)
            continue;

        key = &ascii_to_key[ch];
        if (key->scancode == 0)
            continue;

        if (key->shift)
            tap_shifted_key(ppi, key->scancode);
        else
            tap_key(ppi, key->scancode);

        count++;
    }

    snprintf(body, sizeof(body), "\"ok\":true,\"length\":%u", (unsigned)count);
    send_response(srv, body);
}

static vxt_cga_t *find_cga(void) {
    vxt_peripheral_t *p = vxt_peripheral_find_class(VXT_CLASS_VIDEO);
    if (!p || strcmp(p->name(p), CGA_ADAPTER_NAME))
        return NULL;
    return (vxt_cga_t *)p;
}

static void handle_cga_regs(vxt_debug_server_t *srv, const char *line) {
    (void)line;
    char body[256];
    vxt_cga_t *cga = find_cga();
    if (!cga) {
        send_response(srv, "\"ok\":false,\"error\":\"no_cga\"");
        return;
    }
    snprintf(body, sizeof(body),
             "\"ok\":true,\"mode_ctrl\":%u,\"color_ctrl\":%u,\"status\":%u,\"crt_addr\":%u",
             (unsigned)cga->mode_ctrl_reg, (unsigned)cga->color_ctrl_reg,
             (unsigned)cga->status_reg, (unsigned)cga->crt_addr);
    send_response(srv, body);
}

// ── Screen capture (PNG) ─────────────────────────────────────────────────

void vxt_debug_server_set_framebuffer(vxt_debug_server_t *srv, uint32_t *fb,
                                      unsigned int width, unsigned int height) {
    srv->frame_buffer = fb;
    srv->fb_width     = width;
    srv->fb_height    = height;
}

static const char b64_table[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static size_t base64_encode(const uint8_t *src, size_t len, char *dst) {
    size_t i, j = 0;
    for (i = 0; i + 2 < len; i += 3) {
        uint32_t v = ((uint32_t)src[i] << 16) | ((uint32_t)src[i+1] << 8) | src[i+2];
        dst[j++] = b64_table[(v >> 18) & 0x3F];
        dst[j++] = b64_table[(v >> 12) & 0x3F];
        dst[j++] = b64_table[(v >>  6) & 0x3F];
        dst[j++] = b64_table[v & 0x3F];
    }
    if (i < len) {
        uint32_t v = (uint32_t)src[i] << 16;
        if (i + 1 < len) v |= (uint32_t)src[i+1] << 8;
        dst[j++] = b64_table[(v >> 18) & 0x3F];
        dst[j++] = b64_table[(v >> 12) & 0x3F];
        dst[j++] = (i + 1 < len) ? b64_table[(v >> 6) & 0x3F] : '=';
        dst[j++] = '=';
    }
    dst[j] = '\0';
    return j;
}

static uint32_t crc32_table[256];
static bool crc32_table_ready = false;

static void crc32_init(void) {
    if (crc32_table_ready) return;
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int k = 0; k < 8; k++)
            c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        crc32_table[i] = c;
    }
    crc32_table_ready = true;
}

static uint32_t crc32_update(uint32_t crc, const uint8_t *buf, size_t len) {
    crc = ~crc;
    for (size_t i = 0; i < len; i++)
        crc = crc32_table[(crc ^ buf[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

static uint32_t adler32(const uint8_t *buf, size_t len) {
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < len; i++) {
        a = (a + buf[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16) | a;
}

/* Write a big-endian 32-bit value to dst. */
static void put_be32(uint8_t *dst, uint32_t v) {
    dst[0] = (uint8_t)(v >> 24);
    dst[1] = (uint8_t)(v >> 16);
    dst[2] = (uint8_t)(v >> 8);
    dst[3] = (uint8_t)v;
}

/* Write a little-endian 16-bit value to dst. */
static void put_le16(uint8_t *dst, uint16_t v) {
    dst[0] = (uint8_t)v;
    dst[1] = (uint8_t)(v >> 8);
}

/* Write a PNG chunk (type is 4 bytes, data may be NULL if data_len==0). */
static size_t write_png_chunk(uint8_t *out, const char *type,
                              const uint8_t *data, size_t data_len) {
    size_t pos = 0;
    put_be32(out + pos, (uint32_t)data_len); pos += 4;
    memcpy(out + pos, type, 4); pos += 4;
    if (data && data_len) { memcpy(out + pos, data, data_len); pos += data_len; }
    uint32_t crc = crc32_update(0, (const uint8_t *)(out + 4), 4 + data_len);
    put_be32(out + pos, crc); pos += 4;
    return pos;
}

static void handle_screen(vxt_debug_server_t *srv, const char *line) {
    (void)line;
    unsigned int w = srv->fb_width;
    unsigned int h = srv->fb_height;
    const uint32_t *fb = srv->frame_buffer;

    if (!fb || w == 0 || h == 0) {
        send_response(srv, "\"ok\":false,\"error\":\"no_framebuffer\"");
        return;
    }

    crc32_init();

    /* Compute sizes.  Each PNG row = 1 filter byte + w*3 RGB bytes. */
    size_t row_bytes = 1 + (size_t)w * 3;
    size_t raw_size  = row_bytes * h;           /* uncompressed pixel data */

    /* Deflate stored-mode: max block payload is 65535.  We need
       ceil(raw_size / 65535) blocks, each with a 5-byte header. */
    size_t num_blocks = (raw_size + 65534) / 65535;
    size_t deflate_size = 2 /* zlib header */ + num_blocks * 5 + raw_size + 4 /* adler32 */;

    /* PNG file: signature(8) + IHDR(25) + IDAT(12+deflate_size) + IEND(12) */
    size_t png_size = 8 + 25 + 12 + deflate_size + 12;

    /* Base64 output: ceil(png_size/3)*4 + 1 for NUL */
    size_t b64_size = ((png_size + 2) / 3) * 4 + 1;

    /* JSON wrapper: {"ok":true,"width":NNN,"height":NNN,"data":".....",
       "_cpu_halted":false,"_breakpoints":0,"_watchpoints":0,"_event_watches":0}\n
       Generous header+tail: 256 bytes for the JSON scaffolding + context. */
    size_t json_size = 256 + b64_size + 2;

    /* Allocate working buffers. */
    uint8_t *png_buf = (uint8_t *)malloc(png_size);
    char    *json_buf = (char *)malloc(json_size);
    if (!png_buf || !json_buf) {
        free(png_buf);
        free(json_buf);
        send_response(srv, "\"ok\":false,\"error\":\"alloc_failed\"");
        return;
    }

    /* ── Build PNG ────────────────────────────────────────────────── */
    size_t pos = 0;

    /* PNG signature */
    static const uint8_t sig[8] = {137,80,78,71,13,10,26,10};
    memcpy(png_buf + pos, sig, 8); pos += 8;

    /* IHDR */
    uint8_t ihdr[13];
    put_be32(ihdr + 0, w);
    put_be32(ihdr + 4, h);
    ihdr[8]  = 8;   /* bit depth */
    ihdr[9]  = 2;   /* color type: RGB */
    ihdr[10] = 0;   /* compression */
    ihdr[11] = 0;   /* filter */
    ihdr[12] = 0;   /* interlace */
    pos += write_png_chunk(png_buf + pos, "IHDR", ihdr, sizeof(ihdr));

    /* IDAT: build zlib stream with stored (uncompressed) deflate blocks. */
    uint8_t *idat = (uint8_t *)malloc(deflate_size);
    if (!idat) {
        free(png_buf); free(json_buf);
        send_response(srv, "\"ok\":false,\"error\":\"alloc_failed\"");
        return;
    }

    /* First, build the raw pixel data (filter byte 0x00 + RGB per row)
       into a temporary buffer so we can compute adler32 and write blocks. */
    uint8_t *raw = (uint8_t *)malloc(raw_size);
    if (!raw) {
        free(idat); free(png_buf); free(json_buf);
        send_response(srv, "\"ok\":false,\"error\":\"alloc_failed\"");
        return;
    }

    for (unsigned int y = 0; y < h; y++) {
        size_t row_off = y * row_bytes;
        raw[row_off] = 0;  /* filter: None */
        for (unsigned int x = 0; x < w; x++) {
            uint32_t pixel = fb[y * w + x];
            raw[row_off + 1 + x * 3 + 0] = (uint8_t)((pixel >> 16) & 0xFF); /* R */
            raw[row_off + 1 + x * 3 + 1] = (uint8_t)((pixel >>  8) & 0xFF); /* G */
            raw[row_off + 1 + x * 3 + 2] = (uint8_t)(pixel & 0xFF);         /* B */
        }
    }

    uint32_t adler = adler32(raw, raw_size);

    /* Zlib header: CMF=0x78 (deflate, window 32K), FLG=0x01 (check bits). */
    size_t dp = 0;
    idat[dp++] = 0x78;
    idat[dp++] = 0x01;

    /* Write stored deflate blocks. */
    size_t remaining = raw_size;
    size_t src_off = 0;
    while (remaining > 0) {
        uint16_t block_len = (remaining > 65535) ? 65535 : (uint16_t)remaining;
        bool is_last = (remaining <= 65535);
        idat[dp++] = is_last ? 0x01 : 0x00;   /* BFINAL + BTYPE=00 (stored) */
        put_le16(idat + dp, block_len); dp += 2;
        put_le16(idat + dp, (uint16_t)~block_len); dp += 2;
        memcpy(idat + dp, raw + src_off, block_len); dp += block_len;
        src_off   += block_len;
        remaining -= block_len;
    }

    /* Adler-32 checksum (big-endian). */
    put_be32(idat + dp, adler); dp += 4;

    free(raw);

    pos += write_png_chunk(png_buf + pos, "IDAT", idat, dp);
    free(idat);

    /* IEND */
    pos += write_png_chunk(png_buf + pos, "IEND", NULL, 0);

    /* ── Base64-encode the PNG and build JSON response ────────────── */
    int bp, wp, ew;
    count_debug_items(srv, &bp, &wp, &ew);

    size_t hdr_len = (size_t)snprintf(json_buf, json_size,
                                      "{\"ok\":true,\"width\":%u,\"height\":%u,\"data\":\"",
                                      w, h);
    size_t b64_len = base64_encode(png_buf, pos, json_buf + hdr_len);
    size_t tail_off = hdr_len + b64_len;
    tail_off += (size_t)snprintf(json_buf + tail_off, json_size - tail_off,
                                 "\",\"_cpu_halted\":%s,\"_breakpoints\":%d,"
                                 "\"_watchpoints\":%d,\"_event_watches\":%d}\n",
                                 srv->halted ? "true" : "false", bp, wp, ew);

    free(png_buf);
    send_line(srv, json_buf);
    free(json_buf);
}

static void handle_cga_vram(vxt_debug_server_t *srv, const char *line) {
    uint32_t offset = 0, length = 0;
    char body[LINE_MAX_LEN];
    size_t pos = 0;
    vxt_cga_t *cga = find_cga();
    if (!cga) {
        send_response(srv, "\"ok\":false,\"error\":\"no_cga\"");
        return;
    }
    parse_uint_field(line, "\"offset\":", &offset);
    if (!parse_uint_field(line, "\"length\":", &length))
        length = 128;
    if (length > 512)
        length = 512;
    pos += (size_t)snprintf(body + pos, sizeof(body) - pos, "\"ok\":true,\"data\":\"");
    for (uint32_t i = 0; i < length && pos + 3 < sizeof(body); i++) {
        json_hex_byte(body + pos, cga->mem[(offset + i) & CGA_VRAM_MASK]);
        pos += 2;
    }
    pos += (size_t)snprintf(body + pos, sizeof(body) - pos, "\"");
    send_response(srv, body);
}

static void handle_step(vxt_debug_server_t *srv, const char *line) {
    uint32_t count = 1;
    parse_uint_field(line, "\"count\":", &count);
    if (count == 0)
        count = 1;
    srv->halted = false;
    while (count-- > 0) {
        if (!step_once(srv))
            break;
    }
    srv->halted = true;
    handle_status(srv, line);
}

static void handle_continue(vxt_debug_server_t *srv, const char *line) {
    (void)line;
    srv->engaged = true;
    srv->halted = false;
    srv->run_requested = true;
    srv->stop_notified = false;
    send_response(srv, "\"ok\":true,\"running\":true");
}

static void handle_stop(vxt_debug_server_t *srv, const char *line) {
    (void)line;
    srv->engaged = true;
    srv->halted = true;
    srv->run_requested = false;
    send_response(srv, "\"ok\":true,\"halted\":true");
}

typedef void (*cmd_handler_t)(vxt_debug_server_t *srv, const char *line);

static const struct {
    const char   *name;
    cmd_handler_t fn;
} command_table[] = {
    { "status",         handle_status },
    { "step",           handle_step },
    { "continue",       handle_continue },
    { "stop",           handle_stop },
    { "reg_read",       handle_reg_read },
    { "reg_write",      handle_reg_write },
    { "mem_read",       handle_mem_read },
    { "mem_write",      handle_mem_write },
    { "bp_set",         handle_bp_set },
    { "bp_clear",       handle_bp_clear },
    { "bp_list",        handle_bp_list },
    { "watch_set",      handle_watch_set },
    { "watch_clear",    handle_watch_clear },
    { "watch_list",     handle_watch_list },
    { "evt_watch_set",  handle_evt_watch_set },
    { "evt_watch_clear", handle_evt_watch_clear },
    { "evt_watch_list", handle_evt_watch_list },
    { "trace_dump",     handle_trace_dump },
    { "key",            handle_key },
    { "key_string",     handle_key_string },
    { "key_tap",        handle_key_tap },
    { "cga_regs",       handle_cga_regs },
    { "cga_vram",       handle_cga_vram },
    { "screen",         handle_screen },
};

static void process_command(vxt_debug_server_t *srv, const char *line) {
    char cmd[32];
    if (parse_string_field(line, "\"cmd\":\"", cmd, sizeof(cmd))) {
        for (unsigned i = 0; i < sizeof(command_table) / sizeof(command_table[0]); i++) {
            if (strcmp(cmd, command_table[i].name) == 0) {
                command_table[i].fn(srv, line);
                return;
            }
        }
    }
    send_response(srv, "\"ok\":false,\"error\":\"unknown_cmd\"");
}

static void debug_event_hook(vxt_debug_event_t event, void *userdata) {
    vxt_debug_server_t *srv = (vxt_debug_server_t *)userdata;
    if (!srv)
        return;
    srv->last_event = event;
    srv->last_event_pending = true;
}

static bool debug_install(vxt_peripheral_t *self) {
    vxt_debug_server_t *srv = (vxt_debug_server_t *)self;
    struct sockaddr_in addr;
    int one = 1;

    // The debug server is an optional diagnostics facility. If anything
    // here fails (e.g. the port is already bound by another VirtualXT
    // instance), we log and continue without it rather than refusing to
    // boot the machine.

    srv->listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (srv->listen_fd < 0) {
        vxt_log(VXT_LOG_WARN,
                "Debug server: socket() failed; disabled.\n");
        srv->listen_fd = -1;
        return true;
    }
    setsockopt(srv->listen_fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(srv->port);
    if (bind(srv->listen_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        vxt_log(VXT_LOG_WARN,
                "Debug server: port %u in use; disabled.\n",
                (unsigned)srv->port);
        close(srv->listen_fd);
        srv->listen_fd = -1;
        return true;
    }
    if (listen(srv->listen_fd, 1) < 0) {
        vxt_log(VXT_LOG_WARN,
                "Debug server: listen() failed; disabled.\n");
        close(srv->listen_fd);
        srv->listen_fd = -1;
        return true;
    }

    srv->thread_running = true;
    vxt_set_debug_event_hook(debug_event_hook, srv);
    if (thrd_create(&srv->server_thread, server_thread_main, srv) != thrd_success) {
        vxt_log(VXT_LOG_WARN,
                "Debug server: thread create failed; disabled.\n");
        vxt_set_debug_event_hook(NULL, NULL);
        srv->thread_running = false;
        close(srv->listen_fd);
        srv->listen_fd = -1;
        return true;
    }
    return true;
}

static void debug_destroy(vxt_peripheral_t *self) {
    vxt_debug_server_t *srv = (vxt_debug_server_t *)self;
    int result;
    srv->stop_thread = true;
    vxt_set_debug_event_hook(NULL, NULL);
    if (srv->listen_fd >= 0) {
        shutdown(srv->listen_fd, SHUT_RDWR);
        close(srv->listen_fd);
    }
    if (srv->thread_running)
        thrd_join(srv->server_thread, &result);
    if (srv->client_fd >= 0)
        close(srv->client_fd);
    mtx_destroy(&srv->lock);
}

static bool debug_reset(vxt_peripheral_t *self) {
    vxt_debug_server_t *srv = (vxt_debug_server_t *)self;
    utils_memset(srv->breakpoints, 0, sizeof(srv->breakpoints));
    utils_memset(srv->watches, 0, sizeof(srv->watches));
    utils_memset(srv->event_watches, 0, sizeof(srv->event_watches));
    utils_memset(srv->trace, 0, sizeof(srv->trace));
    srv->command_read = 0;
    srv->command_write = 0;
    srv->trace_head = 0;
    srv->step_counter = 0;
    srv->engaged = false;
    srv->halted = false;
    srv->run_requested = false;
    srv->stop_notified = false;
    srv->last_event_pending = false;
    return true;
}

static const char *debug_name(vxt_peripheral_t *self) {
    (void)self;
    return "VirtualXT Debug Server";
}

vxt_debug_server_t *vxt_debug_server_create(uint16_t port) {
    vxt_debug_server_t *srv = (vxt_debug_server_t *)vxt_allocate_peripheral(sizeof(vxt_debug_server_t));
    srv->port = port;
    srv->listen_fd = -1;
    srv->client_fd = -1;
    mtx_init(&srv->lock, mtx_plain);

    // Generate random session ID (16 hex chars).
    srand((unsigned)time(NULL));
    for (int i = 0; i < 16; i++)
        srv->session_id[i] = "0123456789abcdef"[rand() % 16];
    srv->session_id[16] = '\0';

    srv->base = (vxt_peripheral_t){
        .class = VXT_CLASS_DEBUGGER,
        .install = debug_install,
        .destroy = debug_destroy,
        .reset = debug_reset,
        .name = debug_name,
    };

    vxt_log(VXT_LOG_INFO, "Debug session: %s\n", srv->session_id);
    return srv;
}

bool vxt_debug_server_active(vxt_debug_server_t *srv) {
    bool active;
    mtx_lock(&srv->lock);
    active = srv->engaged;
    mtx_unlock(&srv->lock);
    return active;
}

bool vxt_debug_server_halted(vxt_debug_server_t *srv) {
    bool halted;
    mtx_lock(&srv->lock);
    halted = srv->halted;
    mtx_unlock(&srv->lock);
    return halted;
}

bool vxt_debug_server_toggle_pause(vxt_debug_server_t *srv) {
    bool halted;
    mtx_lock(&srv->lock);
    srv->engaged = true;
    if (srv->halted) {
        srv->halted = false;
        srv->run_requested = true;
        srv->stop_notified = false;
    } else {
        srv->halted = true;
        srv->run_requested = false;
    }
    halted = srv->halted;
    mtx_unlock(&srv->lock);
    return halted;
}

bool vxt_debug_server_poll(vxt_debug_server_t *srv, unsigned int cycle_budget) {
    char line[LINE_MAX_LEN];
    bool ran = false;

    while (srv->command_read != srv->command_write) {
        mtx_lock(&srv->lock);
        utils_strlcpy(line, srv->command_queue[srv->command_read], sizeof(line));
        srv->command_read = (srv->command_read + 1u) & (CMD_QUEUE_SIZE - 1u);
        mtx_unlock(&srv->lock);
        process_command(srv, line);
    }

    if (srv->engaged && srv->run_requested && !srv->halted) {
        unsigned int spent = 0;
        while (spent < cycle_budget) {
            unsigned int cycles = step_once(srv);
            if (cycles == 0)
                break;
            spent += cycles;
            ran = true;
        }
        if (srv->halted)
            srv->run_requested = false;
    }

    return ran || srv->engaged;
}

#endif
