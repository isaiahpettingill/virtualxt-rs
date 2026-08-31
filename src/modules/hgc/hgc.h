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
// DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDERS OR CONTRIBUTORS BE LIABLE
// FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
// DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
// SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
// CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
// OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
// OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

#ifndef VXT_HGC_H
#define VXT_HGC_H

#include "vxt/peripheral.h"
#include "modules/video_common.h"

// ── HGC constants ───────────────────────────────────────────────────────

#define HGC_MEMORY_SIZE  0x10000   // 64 KB address window
#define HGC_MEMORY_BASE  0xB0000   // Start of HGC address range
#define HGC_VRAM_MASK    0xFFFF    // Actual VRAM is 64 KB (HGC+ compatible)
#define HGC_SCANLINE_US  16        // Scanline timer interval (microseconds)
#define HGC_CURSOR_US    333333    // Cursor blink timer (~3 Hz)
#define HGC_CRTC_REGS    18        // Motorola 6845 CRTC has 18 registers (R0-R17)

// ── HGC peripheral struct ───────────────────────────────────────────────

typedef struct {
    vxt_peripheral_t base;                // must be at offset 0

    uint8_t  mem[HGC_MEMORY_SIZE];        // VRAM (64 KB)
    bool     is_dirty;                    // redraw needed flag

    uint32_t *frame_buffer;               // pointer to external XRGB8888 FB
    void (*modeset_callback)(unsigned int width, unsigned int height);  // called on video mode change

    crtc_cursor_t cursor;                     // 6845 cursor state + blink phase

    vxt_timer_id_t scanline_timer;        // ID of scanline timer
    unsigned int   scanline;              // current scanline counter
    unsigned int   retrace;               // 4-phase retrace counter

    uint8_t  mode_ctrl_reg;               // 0x3B8: mode control register
    uint8_t  config_reg;                  // 0x3BF: configuration register
    uint8_t  status_reg;                  // 0x3BA: status register
    uint8_t  crt_addr;                    // CRTC address register
    uint8_t  crt_reg[HGC_CRTC_REGS];      // CRTC data registers (R0-R17)
} vxt_hgc_t;

// ── Public API ──────────────────────────────────────────────────────────

// Initialize an HGC peripheral struct.  VRAM is filled with pseudo-random
// data (LCG PRNG), matching hardware power-on behaviour.
vxt_hgc_t *vxt_hgc_create(void);

#endif // VXT_HGC_H
