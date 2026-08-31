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

#include "modules/modules.h"
#include "modules/ems/ems.h"
#include "utils/utils.h"

// ── Address translation ─────────────────────────────────────────────────

static uint32_t ems_physical_address(const vxt_ems_t *ems, uint32_t addr) {
    uint32_t frame_addr  = addr - ems->mem_base;
    uint32_t page_offset = frame_addr & 0x3FFF;
    uint8_t  selector    = ems->page_selectors[(frame_addr >> 14) & 3];
    return (uint32_t)selector * 0x4000 + page_offset;
}

// ── Peripheral callbacks ────────────────────────────────────────────────

static bool ems_install(vxt_peripheral_t *self) {
    vxt_ems_t *ems = (vxt_ems_t *)self;
    vxt_register_memory_range(self, ems->mem_base, ems->mem_base + 0xFFFF);
    vxt_register_io_range(self, ems->io_base, ems->io_base + 3);
    return true;
}

static bool ems_reset(vxt_peripheral_t *self) {
    vxt_ems_t *ems = (vxt_ems_t *)self;
    // Zero backing memory and page selectors; preserve config.
    uint32_t mem_base = ems->mem_base;
    uint16_t io_base  = ems->io_base;
    vxt_peripheral_zero_state(self, sizeof(*ems));
    ems->mem_base = mem_base;
    ems->io_base  = io_base;
    return true;
}

static bool ems_config(vxt_peripheral_t *self, const char *section,
                       const char *key, const char *value) {
    vxt_ems_t *ems = (vxt_ems_t *)self;

    if (utils_strcmp(section, "ems") != 0)
        return false;

    if (utils_strcmp(key, "address") == 0) {
        ems->mem_base = (uint32_t)utils_strtoul(value, NULL, 0);
        return true;
    }

    if (utils_strcmp(key, "port") == 0) {
        ems->io_base = (uint16_t)utils_strtoul(value, NULL, 0);
        return true;
    }

    return false;
}

static const char *ems_name(vxt_peripheral_t *self) {
    (void)self;
    return "Lo-tech 2MB EMS Board";
}

static uint8_t ems_read(vxt_peripheral_t *self, uint32_t addr) {
    vxt_ems_t *ems = (vxt_ems_t *)self;
    uint32_t phys = ems_physical_address(ems, addr);
    return (phys < VXT_EMS_MEMORY_SIZE) ? ems->mem[phys] : 0xFF;
}

static void ems_write(vxt_peripheral_t *self, uint32_t addr, uint8_t data) {
    vxt_ems_t *ems = (vxt_ems_t *)self;
    uint32_t phys = ems_physical_address(ems, addr);
    if (phys < VXT_EMS_MEMORY_SIZE)
        ems->mem[phys] = data;
}

static uint8_t ems_io_in(vxt_peripheral_t *self, uint16_t port) {
    (void)self;
    (void)port;
    vxt_log(VXT_LOG_DEBUG, "EMS: register read not supported\n");
    return 0xFF;
}

static void ems_io_out(vxt_peripheral_t *self, uint16_t port, uint8_t data) {
    vxt_ems_t *ems = (vxt_ems_t *)self;
    uint16_t sel = port - ems->io_base;
    ems->page_selectors[sel & 3] = data;
}

// ── Public API ──────────────────────────────────────────────────────────

vxt_ems_t *vxt_ems_create(void) {
    vxt_ems_t *ems = (vxt_ems_t *)vxt_allocate_peripheral(sizeof(vxt_ems_t));
    ems->base = (vxt_peripheral_t){
        .class   = VXT_CLASS_GENERIC,
        .install = ems_install,
        .reset   = ems_reset,
        .config  = ems_config,
        .name    = ems_name,
        .read    = ems_read,
        .write   = ems_write,
        .io_in   = ems_io_in,
        .io_out  = ems_io_out,
    };
    ems->mem_base = 0xD0000;
    ems->io_base  = 0x260;
    return ems;
}

VXT_MODULE(ems) {
    vxt_ems_t *ems = vxt_ems_create();
    vxt_register_peripheral(&ems->base, inst_name);
    return true;
}
