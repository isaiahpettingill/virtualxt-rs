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

#ifndef VXT_EGA_H
#define VXT_EGA_H

#include "vxt/peripheral.h"
#include "modules/video_common.h"

#define EGA_PLANE_SIZE  0x10000
#define EGA_MEMORY_SIZE 0x40000
#define EGA_MEMORY_BASE 0xA0000
#define EGA_CGA_BASE    0x18000
#define EGA_CURSOR_US   333333
#define EGA_MAX_CRTC    0x100

typedef struct {
    vxt_peripheral_t base;

    uint8_t  mem[EGA_MEMORY_SIZE];
    bool     is_dirty;

    uint32_t *frame_buffer;
    void (*modeset_callback)(unsigned int width, unsigned int height);

    crtc_cursor_t cursor;

    vxt_timer_id_t scanline_timer;
    vxt_timer_id_t refresh_timer;
    unsigned int   scanline;
    unsigned int   vtotal;
    bool           retrace_phase;

    unsigned int width;
    unsigned int height;
    uint8_t      bpp;
    bool         textmode;

    uint8_t  mem_latch[4];
    uint8_t  dip_switches;    // 4-bit EGA DIP switch config (default 0x09 = ECD)

    struct {
        uint8_t feature_ctrl_reg;
        uint8_t status_reg;     // Input Status Register 1 (port 0x3DA read)
        uint8_t status_reg_0;   // Input Status Register 0 (port 0x3C2 read)
        bool    flip_3C0;
        uint8_t misc_output;

        uint8_t crt_addr;
        uint8_t attr_addr;
        uint8_t seq_addr;
        uint8_t gfx_addr;

        uint8_t crt_reg[EGA_MAX_CRTC];
        uint8_t attr_reg[EGA_MAX_CRTC];
        uint8_t seq_reg[EGA_MAX_CRTC];
        uint8_t gfx_reg[EGA_MAX_CRTC];
    } regs;
} vxt_ega_t;

vxt_ega_t *vxt_ega_create(void);

#endif // VXT_EGA_H
