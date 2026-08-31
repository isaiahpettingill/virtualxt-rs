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

#ifndef VXT_GUEST_MEM_H
#define VXT_GUEST_MEM_H

// Helpers for peripherals that access guest (emulated) memory through
// the bus, e.g. BIOS-level disk and HostFS services.

#include "vxt/peripheral.h"

static inline uint16_t guest_rd16(uint32_t addr) {
    return (uint16_t)vxt_bus_read(addr) |
           ((uint16_t)vxt_bus_read(addr + 1) << 8);
}

static inline uint32_t guest_rd32(uint32_t addr) {
    return (uint32_t)vxt_bus_read(addr) |
           ((uint32_t)vxt_bus_read(addr + 1) << 8) |
           ((uint32_t)vxt_bus_read(addr + 2) << 16) |
           ((uint32_t)vxt_bus_read(addr + 3) << 24);
}

static inline void guest_wr16(uint32_t addr, uint16_t v) {
    vxt_bus_write(addr, (uint8_t)(v & 0xFF));
    vxt_bus_write(addr + 1, (uint8_t)(v >> 8));
}

static inline void guest_wr32(uint32_t addr, uint32_t v) {
    vxt_bus_write(addr, (uint8_t)(v & 0xFF));
    vxt_bus_write(addr + 1, (uint8_t)((v >> 8) & 0xFF));
    vxt_bus_write(addr + 2, (uint8_t)((v >> 16) & 0xFF));
    vxt_bus_write(addr + 3, (uint8_t)((v >> 24) & 0xFF));
}

// Read a null-terminated string from guest memory into a local buffer.
static inline void guest_read_str(uint32_t addr, char *buf, size_t max) {
    size_t i = 0;
    while (i < max - 1) {
        uint8_t ch = vxt_bus_read(addr + (uint32_t)i);
        if (ch == 0) break;
        buf[i++] = (char)ch;
    }
    buf[i] = '\0';
}

// Write a buffer of bytes to guest memory.
static inline void guest_write_bytes(uint32_t addr, const uint8_t *buf, size_t len) {
    for (size_t i = 0; i < len; i++)
        vxt_bus_write(addr + (uint32_t)i, buf[i]);
}

// Read a buffer of bytes from guest memory.
static inline void guest_read_bytes(uint32_t addr, uint8_t *buf, size_t len) {
    for (size_t i = 0; i < len; i++)
        buf[i] = vxt_bus_read(addr + (uint32_t)i);
}

#endif // VXT_GUEST_MEM_H
