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

#include "vxt/peripheral.h"
#include "vxt/frontend.h"
#include "utils/utils.h"

#if __STDC_HOSTED__
#include <stdlib.h>
#endif

// ── File-loader state ───────────────────────────────────────────────────

static vxt_file_loader_t file_loader = {0};

void vxt_set_file_loader(const vxt_file_loader_t *loader) {
    if (loader)
        file_loader = *loader;
}

const uint8_t *vxt_load_file(const char *path, size_t *size) {
    if (!file_loader.load)
        return NULL;
    return file_loader.load(path, size, file_loader.userdata);
}

void vxt_release_file(const uint8_t *data) {
    if (file_loader.release)
        file_loader.release(data, file_loader.userdata);
}

// ── Logging state ───────────────────────────────────────────────────────

static vxt_log_func_t log_func = NULL;

void vxt_set_log_func(vxt_log_func_t func) {
    log_func = func;
}

void vxt_log(vxt_log_level_t level, const char *fmt, ...) {
    if (log_func) {
        va_list ap;
        va_start(ap, fmt);
        log_func(level, fmt, ap);
        va_end(ap);
    }

    if (level == VXT_LOG_PANIC) {
#if __STDC_HOSTED__
        exit(EXIT_FAILURE);
#else
        volatile int zero = 0;
        (void)(1 / zero);
        for (;;) {}
#endif
    }
}

// ── Video configuration state ───────────────────────────────────────────

static vxt_video_config_t video_config = {0};

void vxt_set_video_config(const vxt_video_config_t *cfg) {
    if (cfg)
        video_config = *cfg;
}

const vxt_video_config_t *vxt_get_video_config(void) {
    return video_config.frame_buffer ? &video_config : NULL;
}

// ── Input state callback ────────────────────────────────────────────────

static vxt_input_state_fn input_state_cb = NULL;

void vxt_set_input_state_callback(vxt_input_state_fn cb) {
    input_state_cb = cb;
}

vxt_input_state_fn vxt_get_input_state_callback(void) {
    return input_state_cb;
}

// ── Peripheral arena (bump allocator) ───────────────────────────────────

#ifndef VXT_PERIPHERAL_ARENA_SIZE
#define VXT_PERIPHERAL_ARENA_SIZE (8 * 1024 * 1024)
#endif

static _Alignas(16) uint8_t peripheral_arena[VXT_PERIPHERAL_ARENA_SIZE];
static size_t peripheral_arena_offset = 0;

void *vxt_allocate_peripheral(size_t size) {
    size_t aligned = (peripheral_arena_offset + 15) & ~(size_t)15;
    if (aligned + size > VXT_PERIPHERAL_ARENA_SIZE) {
        vxt_log(VXT_LOG_PANIC, "peripheral arena exhausted (%lu bytes requested)\n",
                (unsigned long)size);
    }
    void *ptr = &peripheral_arena[aligned];
    peripheral_arena_offset = aligned + size;
    utils_memset(ptr, 0, size);
    return ptr;
}

void vxt_peripheral_zero_state(vxt_peripheral_t *p, size_t struct_size) {
    vxt_peripheral_t saved = *p;
    utils_memset(p, 0, struct_size);
    *p = saved;
}

// ── File-static state (singleton) ───────────────────────────────────────

static struct {
    vxt_peripheral_t *peripherals[VXT_MAX_PERIPHERALS];
    const char       *inst_names[VXT_MAX_PERIPHERALS];
    int               count;

    uint8_t memory_map[0x10000]; // 16-byte pages, 1 MB
    uint8_t io_map[0x10000];     // per-port, 64K ports

    vxt_peripheral_t *pic;

    struct {
        double       interval; // in seconds
        unsigned int ticks;    // accumulated cycles
        int          pidx;     // owning peripheral index
    } timers[VXT_MAX_TIMERS];
    int timer_count;

    unsigned int cpu_frequency;
} pm = {0};

static vxt_debug_event_hook_t debug_event_hook = NULL;
static void *debug_event_userdata = NULL;

// ── Registration ────────────────────────────────────────────────────────

int vxt_register_peripheral(vxt_peripheral_t *p, const char *name) {
    if (pm.count >= VXT_MAX_PERIPHERALS)
        return -1;
    int idx = pm.count++;
    pm.peripherals[idx] = p;
    pm.inst_names[idx] = name;
    return idx;
}

void vxt_register_memory_range(vxt_peripheral_t *p, uint32_t from, uint32_t to) {
    int idx = vxt_peripheral_index(p);
    if (idx < 0)
        return;

    uint32_t pfrom = (from >> 4) & 0xFFFF;
    uint32_t pto   = (to >> 4) & 0xFFFF;

    for (uint32_t i = pfrom; i <= pto; i++)
        pm.memory_map[i] = (uint8_t)idx;
}

void vxt_register_io_range(vxt_peripheral_t *p, uint16_t from, uint16_t to) {
    int idx = vxt_peripheral_index(p);
    if (idx < 0)
        return;

    for (uint32_t i = from; i <= to; i++)
        pm.io_map[i] = (uint8_t)idx;
}

vxt_timer_id_t vxt_register_timer(vxt_peripheral_t *p, unsigned int interval_us) {
    int idx = vxt_peripheral_index(p);
    if (idx < 0 || pm.timer_count >= VXT_MAX_TIMERS)
        return -1;

    int tid = pm.timer_count++;
    pm.timers[tid].interval = (double)interval_us / 1000000.0;
    pm.timers[tid].ticks    = 0;
    pm.timers[tid].pidx     = idx;
    return tid;
}

void vxt_set_timer_interval(vxt_peripheral_t *p, vxt_timer_id_t id, unsigned int interval_us) {
    (void)p;
    if (id < 0 || id >= pm.timer_count)
        return;
    pm.timers[id].interval = (double)interval_us / 1000000.0;
}

// ── Bus dispatch ────────────────────────────────────────────────────────

uint8_t vxt_bus_read(uint32_t addr) {
    uint32_t a = addr & 0xFFFFF;
    vxt_peripheral_t *p = pm.peripherals[pm.memory_map[a >> 4]];
    if (p && p->read)
        return p->read(p, a);
    return 0xFF;
}

void vxt_bus_write(uint32_t addr, uint8_t data) {
    uint32_t a = addr & 0xFFFFF;
    vxt_peripheral_t *p = pm.peripherals[pm.memory_map[a >> 4]];
    if (p && p->write)
        p->write(p, a, data);
}

uint8_t vxt_bus_io_in(uint16_t port) {
    vxt_peripheral_t *p = pm.peripherals[pm.io_map[port]];
    uint8_t value = 0xFF;
    if (p && p->io_in)
        value = p->io_in(p, port);

    vxt_bus_debug_event((vxt_debug_event_t){
        .type = VXT_DEBUG_EVENT_IO_IN,
        .value = port,
        .aux = value,
    });
    return value;
}

void vxt_bus_io_out(uint16_t port, uint8_t data) {
    vxt_peripheral_t *p = pm.peripherals[pm.io_map[port]];
    if (p && p->io_out)
        p->io_out(p, port, data);

    vxt_bus_debug_event((vxt_debug_event_t){
        .type = VXT_DEBUG_EVENT_IO_OUT,
        .value = port,
        .aux = data,
    });
}

void vxt_set_debug_event_hook(vxt_debug_event_hook_t hook, void *userdata) {
    debug_event_hook = hook;
    debug_event_userdata = userdata;
}

void vxt_bus_debug_event(vxt_debug_event_t event) {
    if (debug_event_hook)
        debug_event_hook(event, debug_event_userdata);
}

// ── Interrupt routing ───────────────────────────────────────────────────

void vxt_bus_interrupt(unsigned int irq) {
    if (pm.pic && pm.pic->pic_irq)
        pm.pic->pic_irq(pm.pic, irq);
}

int vxt_bus_pic_next(void) {
    if (pm.pic && pm.pic->pic_next)
        return pm.pic->pic_next(pm.pic);
    return -1;
}

// ── Peripheral queries ──────────────────────────────────────────────────

int vxt_peripheral_count(void) {
    return pm.count;
}

vxt_peripheral_t *vxt_peripheral_get(int index) {
    if (index < 0 || index >= pm.count)
        return NULL;
    return pm.peripherals[index];
}

vxt_peripheral_t *vxt_peripheral_find_class(uint32_t class_mask) {
    for (int i = 0; i < pm.count; i++) {
        if (pm.peripherals[i]->class & class_mask)
            return pm.peripherals[i];
    }
    return NULL;
}

vxt_peripheral_t *vxt_peripheral_find_by_name(const char *name) {
    if (!name)
        return NULL;
    for (int i = 0; i < pm.count; i++) {
        if (pm.inst_names[i] && utils_strcmp(pm.inst_names[i], name) == 0)
            return pm.peripherals[i];
    }
    return NULL;
}

int vxt_peripheral_index(const vxt_peripheral_t *p) {
    for (int i = 0; i < pm.count; i++) {
        if (pm.peripherals[i] == p)
            return i;
    }
    return -1;
}

// ── Timers ──────────────────────────────────────────────────────────────

void vxt_update_timers(unsigned int cycles) {
    unsigned int cpu_frequency = vxt_bus_frequency();
    for (int i = 0; i < pm.timer_count; i++) {
        pm.timers[i].ticks += cycles;

        unsigned int threshold;
        if (pm.timers[i].interval <= 0.0)
            threshold = 0;
        else
            threshold = (unsigned int)(pm.timers[i].interval * (double)cpu_frequency);

        if (pm.timers[i].ticks >= threshold) {
            vxt_peripheral_t *p = pm.peripherals[pm.timers[i].pidx];
            if (p && p->timer)
                p->timer(p, (vxt_timer_id_t)i, pm.timers[i].ticks);
            pm.timers[i].ticks = threshold > 0 ? pm.timers[i].ticks - threshold : 0;
        }
    }
}

// ── Lifecycle helpers ───────────────────────────────────────────────────

static void clear_bus_maps(void) {
    utils_memset(pm.memory_map, 0, sizeof(pm.memory_map));
    utils_memset(pm.io_map, 0, sizeof(pm.io_map));
}

void vxt_peripheral_manager_reset(void) {
    peripheral_arena_offset = 0;
    pm.count = 0;
    pm.timer_count = 0;
    pm.pic = NULL;
    debug_event_hook = NULL;
    debug_event_userdata = NULL;
    clear_bus_maps();
}

void vxt_peripheral_destroy_all(void) {
    for (int i = 0; i < pm.count; i++) {
        if (pm.peripherals[i] && pm.peripherals[i]->destroy)
            pm.peripherals[i]->destroy(pm.peripherals[i]);
    }
    pm.count = 0;
    pm.timer_count = 0;
    pm.pic = NULL;
    debug_event_hook = NULL;
    debug_event_userdata = NULL;

    // Clear stale bus lookup tables so destroyed peripheral indices
    // are not dereferenced if the machine is reused after destroy.
    clear_bus_maps();
}

bool vxt_peripheral_install_all(void) {
    for (int i = 0; i < pm.count; i++) {
        vxt_peripheral_t *p = pm.peripherals[i];
        if (p->install) {
            if (!p->install(p))
                return false;
        }
        if (p->class & VXT_CLASS_PIC)
            pm.pic = p;
    }
    return true;
}

bool vxt_peripheral_reset_all(void) {
    for (int i = 0; i < pm.count; i++) {
        vxt_peripheral_t *p = pm.peripherals[i];
        if (p->reset) {
            if (!p->reset(p))
                return false;
        }
    }
    return true;
}

// ── CPU frequency ───────────────────────────────────────────────────────

void vxt_bus_set_frequency(unsigned int freq) {
    pm.cpu_frequency = freq;
}

unsigned int vxt_bus_frequency(void) {
    return pm.cpu_frequency;
}

// ── Status print ────────────────────────────────────────────────────────

static void print_map_ranges(const uint8_t *map, bool io) {
    uint8_t prev_idx = map[0];
    uint16_t start = 0;
    for (uint32_t i = 1; i <= 0x10000; i++) {
        uint8_t idx = (i < 0x10000) ? map[i] : 0xFF;
        if (idx != prev_idx) {
            vxt_peripheral_t *p = pm.peripherals[prev_idx];
            const char *name = (p && p->name) ? p->name(p) : "?";
            if (io) {
                vxt_log(VXT_LOG_INFO, "  %04X..%04X\t%s\n",
                        start, (uint16_t)(i - 1), name);
            } else {
                // Memory map is indexed by 16-byte page.
                uint32_t start_byte = ((uint32_t)start << 4);
                uint32_t end_byte   = ((i - 1) << 4) + 0xF;
                vxt_log(VXT_LOG_INFO, "  %05X..%05X\t%s\n",
                        start_byte, end_byte, name);
            }
            start = (uint16_t)i;
            prev_idx = idx;
        }
    }
}

void vxt_peripheral_print_status(vxt_cpu_type_t cpu_type) {
    const char *cpu_name = (cpu_type == VXT_CPU_V20) ? "V20" : "8088";
    double freq_mhz = (double)vxt_bus_frequency() / 1000000.0;

    vxt_log(VXT_LOG_INFO, "----------------------------------------\n");
    vxt_log(VXT_LOG_INFO, "CPU: %s @ %.2fMHz\n", cpu_name, freq_mhz);
    vxt_log(VXT_LOG_INFO, "Peripherals:\n");

    for (int i = 1; i < pm.count; i++) {
        vxt_peripheral_t *p = pm.peripherals[i];
        if (p && p->name) {
            vxt_log(VXT_LOG_INFO, "  %s\n", p->name(p));
        }
    }

    vxt_log(VXT_LOG_INFO, "IO map:\n");
    print_map_ranges(pm.io_map, true);
    vxt_log(VXT_LOG_INFO, "Memory map:\n");
    print_map_ranges(pm.memory_map, false);

    vxt_log(VXT_LOG_INFO, "----------------------------------------\n");
}
