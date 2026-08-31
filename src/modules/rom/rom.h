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

#ifndef VXT_ROM_H
#define VXT_ROM_H

#include "vxt/peripheral.h"

// ROM peripheral: read-only memory mapped at a base address.
// The data pointer is borrowed (not copied), so the caller must keep
// the data alive for the lifetime of the ROM peripheral.

typedef struct {
    vxt_peripheral_t base;       // must be at offset 0
    const char      *rom_name;
    const char      *rom_id;     // instance ID for config matching
    uint32_t         rom_base;
    const uint8_t   *rom_data;
    uint32_t         rom_size;
    bool             owns_data;  // true if rom_data was loaded via VFS
} vxt_rom_t;

// Allocate and initialize a ROM peripheral with embedded data (borrowed pointer).
// Does not register it; caller must call vxt_register_peripheral() afterward.
vxt_rom_t *vxt_rom_create(const char *name, uint32_t base,
                          const uint8_t *data, uint32_t size);

// Allocate and initialize a configurable ROM peripheral (data set later via
// config or vxt_rom_set_data()). The id is used to match INI section names.
vxt_rom_t *vxt_rom_create_configurable(const char *id);

// Set ROM data directly (typed API for binary data that can't go through
// string-based config). The data pointer is borrowed.
void vxt_rom_set_data(vxt_rom_t *rom, const uint8_t *data, uint32_t size);

#endif // VXT_ROM_H
