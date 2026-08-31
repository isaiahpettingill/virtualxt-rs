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

#ifndef VXT_VIDEO_COMMON_H
#define VXT_VIDEO_COMMON_H

// Shared helpers for video adapters built around the Motorola 6845 CRTC
// (CGA, EGA, HGC).

#include "vxt/frontend.h"

// Cursor state tracked from 6845 CRTC registers R10/R11/R14/R15, plus the
// adapter's blink phase (toggled by the cursor blink timer).
typedef struct {
    bool     blink;    // current blink phase
    bool     visible;  // cursor display enabled
    uint8_t  start;    // cursor start scanline
    uint8_t  end;      // cursor end scanline
    uint16_t offset;   // cursor position (character offset)
} crtc_cursor_t;

// Handle a write to a 6845 CRTC data register for the cursor registers
// (R10/R11/R14/R15). Returns true for cursor registers, false otherwise.
// cell_height is the character cell height in scanlines.
static inline bool crtc_cursor_write(crtc_cursor_t *c, uint8_t reg,
                                     uint8_t data, uint8_t cell_height) {
    switch (reg) {
    case 0xA:
        c->start   = data & 0x1F;
        c->visible = !(data & 0x20) && (c->start < cell_height);
        break;
    case 0xB:
        c->end = data;
        break;
    case 0xE:
        c->offset = (c->offset & 0x00FF) | ((uint16_t)data << 8);
        break;
    case 0xF:
        c->offset = (c->offset & 0xFF00) | (uint16_t)data;
        break;
    default:
        return false;
    }
    return true;
}

// Toggle the cursor blink phase and mark the adapter dirty (called from
// the cursor blink timer).
static inline void crtc_blink_tick(crtc_cursor_t *c, bool *is_dirty) {
    c->blink = !c->blink;
    *is_dirty = true;
}

// Install prologue: attach the frontend framebuffer and modeset callback,
// and report the initial video mode.
static inline void video_attach_frontend(uint32_t **frame_buffer,
                                         void (**modeset_callback)(unsigned int, unsigned int),
                                         unsigned int width, unsigned int height) {
    const vxt_video_config_t *cfg = vxt_get_video_config();
    if (cfg) {
        *frame_buffer = cfg->frame_buffer;
        *modeset_callback = cfg->modeset_callback;
        if (cfg->modeset_callback)
            cfg->modeset_callback(width, height);
    }
}

#endif // VXT_VIDEO_COMMON_H
