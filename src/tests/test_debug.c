// Copyright (c) 2019-2026 Andreas T Jonsson <mail@andreasjonsson.se>. All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are met:
//
// 1. Redistributions of source code must retain the above copyright notice,
//    this list of conditions and the following disclaimer.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS ``AS IS''
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
// IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
// DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDERS AND CONTRIBUTORS BE LIABLE
// FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
// DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
// SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
// CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
// OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
// OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

#include "tests/module.h"

#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>

#include "modules/debug/debug_server.h"
#include "vxt/machine.h"

static vxt_debug_server_t *debug_server = NULL;
static uint16_t debug_test_port = VXT_DEBUG_PORT_DEFAULT;

static int connect_debugger(void) {
    struct sockaddr_in addr;
    struct timeval timeout;
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
        return -1;

    timeout.tv_sec = 1;
    timeout.tv_usec = 0;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));

    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(debug_test_port);

    for (int i = 0; i < 100; i++) {
        if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) == 0)
            return fd;
        sleep(0);
    }

    close(fd);
    fprintf(stderr, "  ASSERT FAILED: debugger connect failed\n");
    g_test_fail_count++;
    return -1;
}

static void pump_debugger(unsigned int budget, int iterations) {
    for (int i = 0; i < iterations; i++) {
        vxt_debug_server_poll(debug_server, budget);
        sleep(0);
    }
}

static void send_command(int fd, const char *command) {
    size_t len = strlen(command);
    ASSERT(send(fd, command, len, 0) == (ssize_t)len);
}

static void recv_line(int fd, char *buf, size_t size) {
    size_t used = 0;
    while (used + 1 < size) {
        char ch;
        ssize_t r = recv(fd, &ch, 1, 0);
        ASSERT(r == 1);
        buf[used++] = ch;
        if (ch == '\n')
            break;
    }
    buf[used] = '\0';
}

static void request_response(int fd, const char *command, char *buf, size_t size) {
    fd_set rfds;
    struct timeval tv;

    send_command(fd, command);
    for (int i = 0; i < 200; i++) {
        pump_debugger(0, 1);

        FD_ZERO(&rfds);
        FD_SET(fd, &rfds);
        tv.tv_sec = 0;
        tv.tv_usec = 10000;
        if (select(fd + 1, &rfds, NULL, NULL, &tv) > 0) {
            recv_line(fd, buf, size);
            return;
        }
    }

    fprintf(stderr, "  ASSERT FAILED: debugger response timeout\n");
    g_test_fail_count++;
    if (size > 0)
        buf[0] = '\0';
}

static void setup_debug_machine(void) {
    ASSERT(vxt_machine_create());
    debug_test_port++;
    debug_server = vxt_debug_server_create(debug_test_port);
    ASSERT(vxt_register_peripheral(&debug_server->base, NULL) >= 0);
    ASSERT(vxt_machine_init(VXT_CPU_8088));
}

static void teardown_debug_machine(void) {
    vxt_machine_destroy();
}

static void test_debug_status_and_registers(void) {
    char line[512];
    setup_debug_machine();

    int fd = connect_debugger();
    ASSERT(fd >= 0);
    pump_debugger(0, 10);

    request_response(fd, "{\"cmd\":\"status\"}\n", line, sizeof(line));
    ASSERT(strstr(line, "\"ok\":true") != NULL);
    ASSERT(strstr(line, "\"_cpu_halted\":") != NULL);
    ASSERT(strstr(line, "\"_breakpoints\":") != NULL);
    ASSERT(strstr(line, "\"_watchpoints\":") != NULL);
    ASSERT(strstr(line, "\"_event_watches\":") != NULL);

    request_response(fd, "{\"cmd\":\"reg_write\",\"reg\":\"ax\",\"value\":4660}\n", line, sizeof(line));
    ASSERT(strstr(line, "\"ok\":true") != NULL);
    ASSERT(strstr(line, "\"_cpu_halted\":") != NULL);

    request_response(fd, "{\"cmd\":\"reg_read\",\"reg\":\"ax\"}\n", line, sizeof(line));
    ASSERT(strstr(line, "\"value\":4660") != NULL);
    ASSERT(strstr(line, "\"_cpu_halted\":") != NULL);

    /* Verify error responses also include debug context. */
    request_response(fd, "{\"cmd\":\"reg_read\",\"reg\":\"zz\"}\n", line, sizeof(line));
    ASSERT(strstr(line, "\"ok\":false") != NULL);
    ASSERT(strstr(line, "\"_cpu_halted\":") != NULL);
    ASSERT(strstr(line, "\"_breakpoints\":") != NULL);

    close(fd);
    teardown_debug_machine();
}

static void test_debug_memory_round_trip(void) {
    char line[512];
    setup_debug_machine();

    int fd = connect_debugger();
    ASSERT(fd >= 0);
    pump_debugger(0, 10);

    request_response(fd, "{\"cmd\":\"mem_write\",\"addr\":4096,\"data\":\"a1b2c3d4\"}\n", line, sizeof(line));
    ASSERT(strstr(line, "\"ok\":true") != NULL);
    ASSERT(strstr(line, "\"_cpu_halted\":") != NULL);

    request_response(fd, "{\"cmd\":\"mem_read\",\"addr\":4096,\"length\":4}\n", line, sizeof(line));
    ASSERT(strstr(line, "a1b2c3d4") != NULL);
    ASSERT(strstr(line, "\"_cpu_halted\":") != NULL);

    close(fd);
    teardown_debug_machine();
}

static void test_debug_breakpoint_protocol(void) {
    char line[512];
    setup_debug_machine();

    int fd = connect_debugger();
    ASSERT(fd >= 0);
    pump_debugger(0, 10);

    /* Before setting any breakpoints, count should be 0. */
    request_response(fd, "{\"cmd\":\"status\"}\n", line, sizeof(line));
    ASSERT(strstr(line, "\"_breakpoints\":0") != NULL);

    request_response(fd, "{\"cmd\":\"bp_set\",\"addr\":1048560}\n", line, sizeof(line));
    ASSERT(strstr(line, "\"index\":0") != NULL);
    /* After setting one breakpoint, count should be 1. */
    ASSERT(strstr(line, "\"_breakpoints\":1") != NULL);

    request_response(fd, "{\"cmd\":\"bp_list\"}\n", line, sizeof(line));
    ASSERT(strstr(line, "1048560") != NULL);
    ASSERT(strstr(line, "\"_breakpoints\":1") != NULL);

    request_response(fd, "{\"cmd\":\"bp_clear\",\"index\":0}\n", line, sizeof(line));
    ASSERT(strstr(line, "\"ok\":true") != NULL);
    /* After clearing, count should be 0 again. */
    ASSERT(strstr(line, "\"_breakpoints\":0") != NULL);

    close(fd);
    teardown_debug_machine();
}

static void test_debug_pause_toggle(void) {
    char line[512];
    uint16_t ip_before, ip_after;
    setup_debug_machine();

    ASSERT(!vxt_debug_server_active(debug_server));
    ASSERT(!vxt_debug_server_halted(debug_server));
    ASSERT(!vxt_debug_server_poll(debug_server, 64));

    ASSERT(vxt_debug_server_toggle_pause(debug_server));
    ASSERT(vxt_debug_server_active(debug_server));
    ASSERT(vxt_debug_server_halted(debug_server));

    ip_before = vxt_machine_registers()->ip;
    ASSERT(vxt_debug_server_poll(debug_server, 64));
    ip_after = vxt_machine_registers()->ip;
    ASSERT_EQ(ip_before, ip_after);

    int fd = connect_debugger();
    ASSERT(fd >= 0);
    pump_debugger(0, 10);

    request_response(fd, "{\"cmd\":\"status\"}\n", line, sizeof(line));
    ASSERT(strstr(line, "\"_cpu_halted\":true") != NULL);

    ASSERT(!vxt_debug_server_toggle_pause(debug_server));
    ASSERT(!vxt_debug_server_halted(debug_server));
    request_response(fd, "{\"cmd\":\"status\"}\n", line, sizeof(line));
    ASSERT(strstr(line, "\"_cpu_halted\":false") != NULL);

    ASSERT(vxt_debug_server_toggle_pause(debug_server));
    ASSERT(vxt_debug_server_halted(debug_server));
    request_response(fd, "{\"cmd\":\"status\"}\n", line, sizeof(line));
    ASSERT(strstr(line, "\"_cpu_halted\":true") != NULL);

    close(fd);
    teardown_debug_machine();
}

static void test_debug_connect_does_not_halt(void) {
    /* Regression test: opening a TCP connection (e.g. a probe-style call from
       the MCP bridge) must NOT auto-halt or auto-engage the machine.  Only
       explicit "stop"/"step" commands should set engaged+halted.  Otherwise
       the very first MCP tool call would permanently freeze the emulator. */
    char line[512];
    setup_debug_machine();

    ASSERT(!vxt_debug_server_active(debug_server));
    ASSERT(!vxt_debug_server_halted(debug_server));

    int fd = connect_debugger();
    ASSERT(fd >= 0);
    pump_debugger(0, 10);

    /* After accept, neither flag should be set. */
    ASSERT(!vxt_debug_server_active(debug_server));
    ASSERT(!vxt_debug_server_halted(debug_server));

    /* A status query also must not engage. */
    request_response(fd, "{\"cmd\":\"status\"}\n", line, sizeof(line));
    ASSERT(strstr(line, "\"_cpu_halted\":false") != NULL);
    ASSERT(!vxt_debug_server_active(debug_server));

    /* But "stop" must engage and halt. */
    request_response(fd, "{\"cmd\":\"stop\"}\n", line, sizeof(line));
    ASSERT(strstr(line, "\"ok\":true") != NULL);
    ASSERT(vxt_debug_server_active(debug_server));
    ASSERT(vxt_debug_server_halted(debug_server));

    close(fd);
    teardown_debug_machine();
}

void register_debug_tests(void) {
    REGISTER_TEST(test_debug_status_and_registers);
    REGISTER_TEST(test_debug_memory_round_trip);
    REGISTER_TEST(test_debug_breakpoint_protocol);
    REGISTER_TEST(test_debug_pause_toggle);
    REGISTER_TEST(test_debug_connect_does_not_halt);
}
