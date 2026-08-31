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
#include "modules/rom/rom.h"
#include "vxt/frontend.h"
#include "utils/utils.h"

// ── ROM callbacks ───────────────────────────────────────────────────────

static bool rom_install(vxt_peripheral_t *self) {
    vxt_rom_t *rom = (vxt_rom_t *)self;
    if (!rom->rom_data || rom->rom_size == 0)
        return false;
    vxt_register_memory_range(self, rom->rom_base,
                              rom->rom_base + rom->rom_size - 1);
    return true;
}

static void rom_destroy(vxt_peripheral_t *self) {
    vxt_rom_t *rom = (vxt_rom_t *)self;
    if (rom->owns_data && rom->rom_data) {
        vxt_release_file(rom->rom_data);
        rom->rom_data = NULL;
        rom->owns_data = false;
    }
}

static const char *rom_name(vxt_peripheral_t *self) {
    return ((vxt_rom_t *)self)->rom_name;
}

static uint8_t rom_read(vxt_peripheral_t *self, uint32_t addr) {
    vxt_rom_t *rom = (vxt_rom_t *)self;
    return rom->rom_data[addr - rom->rom_base];
}

static void rom_write(vxt_peripheral_t *self, uint32_t addr, uint8_t data) {
    (void)self;
    (void)addr;
    (void)data;
    // ROM is read-only; silently ignore writes.
}

// Config callback: handles INI keys "name", "base", "mem".
// Section must match this ROM's rom_id.
static bool rom_config(vxt_peripheral_t *self, const char *section,
                       const char *key, const char *value) {
    vxt_rom_t *rom = (vxt_rom_t *)self;

    // Only respond to our own section.
    if (!rom->rom_id || utils_strcmp(section, rom->rom_id) != 0)
        return false;

    if (utils_strcmp(key, "name") == 0) {
        rom->rom_name = value;
        return true;
    }

    if (utils_strcmp(key, "base") == 0) {
        uint32_t base = (uint32_t)utils_strtoul(value, NULL, 0);
        rom->rom_base = base;
        return true;
    }

    if (utils_strcmp(key, "mem") == 0) {
        // Load ROM data from file via VFS.
        if (rom->owns_data && rom->rom_data) {
            vxt_release_file(rom->rom_data);
            rom->rom_data = NULL;
            rom->owns_data = false;
        }
        size_t size = 0;
        const uint8_t *data = vxt_load_file(value, &size);
        if (!data)
            return false;
        rom->rom_data = data;
        rom->rom_size = (uint32_t)size;
        rom->owns_data = true;
        return true;
    }

    return false;
}

// ── Public API ──────────────────────────────────────────────────────────

static void rom_init_vtable(vxt_rom_t *rom) {
    rom->base = (vxt_peripheral_t){
        .class   = VXT_CLASS_GENERIC,
        .install = rom_install,
        .destroy = rom_destroy,
        .config  = rom_config,
        .name    = rom_name,
        .read    = rom_read,
        .write   = rom_write,
    };
}

vxt_rom_t *vxt_rom_create(const char *name, uint32_t base,
                          const uint8_t *data, uint32_t size) {
    vxt_rom_t *rom = (vxt_rom_t *)vxt_allocate_peripheral(sizeof(vxt_rom_t));
    rom_init_vtable(rom);
    rom->rom_name  = name;
    rom->rom_id    = NULL;
    rom->rom_base  = base;
    rom->rom_data  = data;
    rom->rom_size  = size;
    rom->owns_data = false;
    return rom;
}

vxt_rom_t *vxt_rom_create_configurable(const char *id) {
    vxt_rom_t *rom = (vxt_rom_t *)vxt_allocate_peripheral(sizeof(vxt_rom_t));
    rom_init_vtable(rom);
    rom->rom_name  = "ROM";
    rom->rom_id    = id;
    rom->rom_base  = 0;
    rom->rom_data  = NULL;
    rom->rom_size  = 0;
    rom->owns_data = false;
    return rom;
}

void vxt_rom_set_data(vxt_rom_t *rom, const uint8_t *data, uint32_t size) {
    // Release any previously VFS-loaded data.
    if (rom->owns_data && rom->rom_data) {
        vxt_release_file(rom->rom_data);
        rom->owns_data = false;
    }
    rom->rom_data = data;
    rom->rom_size = size;
}

VXT_MODULE(rom) {
    vxt_rom_t *rom = vxt_rom_create_configurable(inst_name);
    vxt_register_peripheral(&rom->base, inst_name);
    return true;
}
