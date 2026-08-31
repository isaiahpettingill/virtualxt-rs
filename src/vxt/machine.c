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

#include "vxt/machine.h"
#include "utils/utils.h"

// ── Default peripheral (index 0): 1 MB RAM + open-bus I/O ──────────────

typedef struct {
    vxt_peripheral_t base;  // must be at offset 0
    uint8_t memory[VXT_MAIN_MEMORY_SIZE];
} default_peripheral_t;

static bool default_install(vxt_peripheral_t *self) {
    vxt_register_memory_range(self, 0, 0xFFFFF);
    vxt_register_io_range(self, 0, 0xFFFF);

    // Initialize memory with pseudo-random data, matching hardware
    // power-on behaviour.
    default_peripheral_t *d = (default_peripheral_t *)self;
    utils_fill_random(d->memory, VXT_MAIN_MEMORY_SIZE, 0xDEADBEEF);
    return true;
}

static const char *default_name(vxt_peripheral_t *self) {
    (void)self;
    return "Main Memory";
}

static uint8_t default_read(vxt_peripheral_t *self, uint32_t addr) {
    default_peripheral_t *d = (default_peripheral_t *)self;
    if (addr < VXT_MAIN_MEMORY_SIZE)
        return d->memory[addr];
    return 0xFF;
}

static void default_write(vxt_peripheral_t *self, uint32_t addr, uint8_t data) {
    default_peripheral_t *d = (default_peripheral_t *)self;
    if (addr < VXT_MAIN_MEMORY_SIZE)
        d->memory[addr] = data;
}

static uint8_t default_io_in(vxt_peripheral_t *self, uint16_t port) {
    (void)self;
    (void)port;
    return 0xFF;
}

static void default_io_out(vxt_peripheral_t *self, uint16_t port, uint8_t data) {
    (void)self;
    (void)port;
    (void)data;
}

static void setup_default_peripheral(void) {
    default_peripheral_t *dev =
        (default_peripheral_t *)vxt_allocate_peripheral(sizeof(default_peripheral_t));
    dev->base = (vxt_peripheral_t){
        .class   = VXT_CLASS_GENERIC,
        .install = default_install,
        .name    = default_name,
        .read    = default_read,
        .write   = default_write,
        .io_in   = default_io_in,
        .io_out  = default_io_out,
    };
    vxt_register_peripheral(&dev->base, NULL);
}

// ── Public API ──────────────────────────────────────────────────────────

bool vxt_machine_create(void) {
    vxt_peripheral_manager_reset();
    setup_default_peripheral();
    vxt_bus_set_frequency(VXT_DEFAULT_CPU_FREQUENCY);
    return true;
}

bool vxt_machine_init(vxt_cpu_type_t cpu_type) {
    if (!vxt_peripheral_install_all())
        return false;
    vxt_cpu_init(cpu_type);
    return vxt_machine_reset();
}

bool vxt_machine_reset(void) {
    if (!vxt_peripheral_reset_all())
        return false;
    vxt_cpu_reset();
    return true;
}

void vxt_machine_destroy(void) {
    vxt_peripheral_destroy_all();
}

vxt_step_t vxt_machine_step(unsigned int cycles) {
    vxt_step_t res = {0};

    while (res.cycles < cycles) {
        vxt_step_t s = vxt_cpu_step();
        if (s.undocumented)
            res.undocumented = true;
        if (s.invalid)
            res.invalid = true;
        res.cycles += s.cycles;
        res.repeat  = s.repeat;
        res.div_zero = s.div_zero;

        vxt_update_timers(s.cycles);
    }
    return res;
}

unsigned int vxt_machine_frequency(void) {
    return vxt_bus_frequency();
}

void vxt_machine_set_frequency(unsigned int freq) {
    if (freq > 0)
        vxt_bus_set_frequency(freq);
}

vxt_registers_t *vxt_machine_registers(void) {
    return vxt_cpu_registers();
}

bool vxt_machine_configure(const char *section, const char *key, const char *value) {
    // Handle machine-level configuration.
    if (utils_strcmp(section, "machine") == 0) {
        if (utils_strcmp(key, "cpu_frequency") == 0) {
            unsigned long freq = utils_strtoul(value, NULL, 0);
            vxt_machine_set_frequency((unsigned int)freq);
            return true;
        }
        return false;
    }

    // Broadcast to all peripherals.
    bool accepted = false;
    int count = vxt_peripheral_count();
    for (int i = 0; i < count; i++) {
        vxt_peripheral_t *p = vxt_peripheral_get(i);
        if (p && p->config) {
            if (p->config(p, section, key, value))
                accepted = true;
        }
    }
    return accepted;
}
