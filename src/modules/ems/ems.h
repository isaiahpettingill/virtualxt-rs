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

#ifndef VXT_EMS_H
#define VXT_EMS_H

#include "vxt/peripheral.h"

// ── Lo-tech 2MB EMS Board ───────────────────────────────────────────────
//
// Emulates a simple ISA-bus expanded memory board with 2 MB of backing
// RAM. The board exposes a 64 KB page frame window in the upper memory
// area (default segment D000h) divided into four 16 KB frames. Each
// frame has a one-byte page selector controlled via I/O ports (default
// 0x260-0x263). Writing a value N to a port selects page N of the
// expanded memory for that frame.

#define VXT_EMS_MEMORY_SIZE 0x200000  // 2 MB backing store

typedef struct {
    vxt_peripheral_t base;                  // Must be at offset 0.
    uint8_t          mem[VXT_EMS_MEMORY_SIZE]; // 2 MB backing RAM.
    uint32_t         mem_base;              // Page frame base address (default 0xD0000).
    uint16_t         io_base;               // I/O port base (default 0x260).
    uint8_t          page_selectors[4];     // One selector per 16 KB frame.
} vxt_ems_t;

// Create an EMS peripheral with default settings.
// The caller must register the peripheral with vxt_register_peripheral().
vxt_ems_t *vxt_ems_create(void);

#endif // VXT_EMS_H
