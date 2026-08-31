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
#include "modules/cga/cga.h"
#include "modules/cga/cga_font.h"
#include "utils/utils.h"
#include "vxt/frontend.h"

// ── CGA palette ─────────────────────────────────────────────────────────
//
// First 16 entries: standard CGA text-mode colours.
// Next 16 entries:  CGA graphics palette 5 (black/cyan/red/white).

static const uint32_t palette[32] = {
    // Standard CGA text colours (0-15).
    0x000000, 0x0000AA, 0x00AA00, 0x00AAAA,
    0xAA0000, 0xAA00AA, 0xAA5500, 0xAAAAAA,
    0x555555, 0x5555FF, 0x55FF55, 0x55FFFF,
    0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF,
    // CGA graphics palette 5 (black/cyan/red/white).
    0x000000, 0x000000, 0x00AAAA, 0x000000,
    0xAA0000, 0x000000, 0xAAAAAA, 0x000000,
    0x000000, 0x000000, 0x55FFFF, 0x000000,
    0xFF5555, 0x000000, 0xFFFFFF, 0x000000,
};

// ── Helpers ─────────────────────────────────────────────────────────────

static inline uint32_t sanitize_address(uint32_t ptr) {
    return ptr & (CGA_MEMORY_SIZE - 1);
}

// ── Rendering ───────────────────────────────────────────────────────────

// Blit a single 8x8 character cell into the framebuffer.
// ch < 0 means "draw cursor block" (uses cursor_start/cursor_end range
// and glyph 0xDB as the cursor shape).
static void blit_char(vxt_cga_t *cga, int ch, uint8_t attr, int x, int y) {
    uint8_t bg_color_index = (attr & 0x70) >> 4;
    uint8_t fg_color_index = attr & 0xF;

    if (attr & 0x80) {
        if (cga->mode_ctrl_reg & 0x20) {
            fg_color_index = cga->cursor.blink ? bg_color_index : fg_color_index;
        } else {
            // High intensity background.
            bg_color_index += 8;
        }
    }

    uint32_t bg_color = palette[bg_color_index];
    uint32_t fg_color = palette[fg_color_index];
    int width = (cga->mode_ctrl_reg & 1) ? 640 : 320;
    int ch_idx = ch;

    int start = 0;
    int end   = 7;

    if (ch < 0) {
        ch_idx = 0xDB;
        start  = (int)cga->cursor.start;
        end    = (int)cga->cursor.end;
    }

    for (;;) {
        int n = start % 8;
        uint8_t glyph_line = cga_font[ch_idx * 8 + n];

        for (int j = 0; j < 8; j++) {
            uint8_t mask = (uint8_t)(0x80 >> j);
            uint32_t color = (glyph_line & mask) ? fg_color : bg_color;
            int offset = width * (y + n) + x + j;
            cga->frame_buffer[offset] = color;
        }

        if (n == end)
            break;
        start++;
    }
}

// Render a single graphics scanline.
static void render_scanline(vxt_cga_t *cga, unsigned int y) {
    if (y >= 200 || !(cga->mode_ctrl_reg & 2))
        return;

    cga->is_dirty = true;
    uint8_t border_color = cga->color_ctrl_reg & 0xF;

    // High-resolution mode (640x200 monochrome).
    if (cga->mode_ctrl_reg & 0x10) {
        for (unsigned int x = 0; x < 640; x++) {
            uint32_t addr = (y >> 1) * 80 + (y & 1) * 8192 + (x >> 3);
            uint8_t pixel = (cga->mem[sanitize_address(addr)] >> (7 - (x & 7))) & 1;
            uint32_t color = palette[pixel * border_color];
            cga->frame_buffer[y * 640 + x] = color;
        }
    } else {
        // 320x200 4-colour mode.
        uint8_t intensity = ((cga->color_ctrl_reg >> 4) & 1) << 3;
        bool pal5 = !!(cga->mode_ctrl_reg & 4);
        uint8_t color_index = pal5 ? 16 : ((cga->color_ctrl_reg >> 5) & 1);

        for (unsigned int x = 0; x < 320; x++) {
            uint32_t addr = (y >> 1) * 80 + (y & 1) * 8192 + (x >> 2);
            uint8_t pixel = (cga->mem[sanitize_address(addr)] >> (6 - (x & 3) * 2)) & 3;
            uint32_t c;
            if (pixel != 0)
                c = palette[pixel * 2 + color_index + intensity];
            else
                c = palette[border_color];
            cga->frame_buffer[y * 320 + x] = c;
        }
    }
}

// Render the full text-mode screen (called once per 256-scanline frame).
static void render_textmode(vxt_cga_t *cga) {
    if (!cga->is_dirty || (cga->mode_ctrl_reg & 2))
        return;

    cga->is_dirty = false;
    int video_page = ((int)cga->crt_reg[0xC] << 8) + (int)cga->crt_reg[0xD];
    int num_col = (cga->mode_ctrl_reg & 1) ? 80 : 40;
    int num_char = num_col * 25;

    for (int i = 0; i < num_char; i++) {
        int cell_offset = video_page + i * 2;
        uint8_t ch   = cga->mem[sanitize_address((uint32_t)cell_offset)];
        uint8_t attr = cga->mem[sanitize_address((uint32_t)(cell_offset + 1))];
        blit_char(cga, (int)ch, attr, (i % num_col) * 8, (i / num_col) * 8);
    }

    if (cga->cursor.blink && cga->cursor.visible) {
        int cx = (int)cga->cursor.offset % num_col;
        int cy = (int)cga->cursor.offset / num_col;

        if (cx < num_col && cy < 25) {
            uint32_t offset = sanitize_address(
                (uint32_t)(video_page + (num_col * 2 * cy + cx * 2 + 1)));
            uint8_t attr = (cga->mem[offset] & 0x70) | 0xF;
            blit_char(cga, -1, attr, cx * 8, cy * 8);
        }
    }
}

// ── Vtable callbacks ────────────────────────────────────────────────────

static bool cga_install(vxt_peripheral_t *self) {
    vxt_cga_t *cga = (vxt_cga_t *)self;

    video_attach_frontend(&cga->frame_buffer, &cga->modeset_callback, 640, 200);

    vxt_register_memory_range(self, CGA_MEMORY_BASE,
                              CGA_MEMORY_BASE + CGA_MEMORY_SIZE - 1);
    vxt_register_io_range(self, 0x3D0, 0x3DF);

    vxt_register_timer(self, CGA_CURSOR_US);
    cga->scanline_timer = vxt_register_timer(self, CGA_SCANLINE_US);

    return true;
}

static const char *cga_name(vxt_peripheral_t *self) {
    (void)self;
    return CGA_ADAPTER_NAME;
}

static bool cga_reset(vxt_peripheral_t *self) {
    vxt_cga_t *cga = (vxt_cga_t *)self;

    // Selective reset: only reset cursor / register state.
    // Preserves framebuffer pointer, modeset callback, timer IDs, and VRAM.
    cga->cursor.visible = true;
    cga->cursor.start   = 6;
    cga->cursor.end     = 7;
    cga->cursor.offset  = 0;
    cga->is_dirty       = true;

    cga->mode_ctrl_reg  = 1;
    cga->color_ctrl_reg = 0x20;
    cga->status_reg     = 0;

    return true;
}

static uint8_t cga_read(vxt_peripheral_t *self, uint32_t addr) {
    vxt_cga_t *cga = (vxt_cga_t *)self;
    return cga->mem[(addr - CGA_MEMORY_BASE) & CGA_VRAM_MASK];
}

static void cga_write(vxt_peripheral_t *self, uint32_t addr, uint8_t data) {
    vxt_cga_t *cga = (vxt_cga_t *)self;
    cga->mem[(addr - CGA_MEMORY_BASE) & CGA_VRAM_MASK] = data;
    cga->is_dirty = true;
}

static uint8_t cga_io_in(vxt_peripheral_t *self, uint16_t port) {
    vxt_cga_t *cga = (vxt_cga_t *)self;

    switch (port) {
    case 0x3D0: case 0x3D2: case 0x3D4: case 0x3D6:
        return cga->crt_addr;
    case 0x3D1: case 0x3D3: case 0x3D5: case 0x3D7:
        return (cga->crt_addr < CGA_CRTC_REGS) ? cga->crt_reg[cga->crt_addr] : 0;
    case 0x3D8:
        return cga->mode_ctrl_reg;
    case 0x3D9:
        return cga->color_ctrl_reg;
    case 0x3DA:
        return cga->status_reg;
    default:
        return 0xFF; // open bus
    }
}

static void cga_io_out(vxt_peripheral_t *self, uint16_t port, uint8_t data) {
    vxt_cga_t *cga = (vxt_cga_t *)self;
    cga->is_dirty = true;

    switch (port) {
    case 0x3D0: case 0x3D2: case 0x3D4: case 0x3D6:
        cga->crt_addr = data;
        break;

    case 0x3D1: case 0x3D3: case 0x3D5: case 0x3D7:
        if (cga->crt_addr < CGA_CRTC_REGS)
            cga->crt_reg[cga->crt_addr] = data;
        crtc_cursor_write(&cga->cursor, cga->crt_addr, data, 8);
        break;

    case 0x3D8:
        cga->mode_ctrl_reg = data;
        if (cga->modeset_callback) {
            if (data & 2)
                cga->modeset_callback((data & 0x10) ? 640 : 320, 200);
            else
                cga->modeset_callback((data & 1) ? 640 : 320, 200);
        }
        break;

    case 0x3D9:
        cga->color_ctrl_reg = data;
        break;
    }
}

static void cga_timer(vxt_peripheral_t *self, vxt_timer_id_t id,
                      unsigned int cycles) {
    (void)cycles;
    vxt_cga_t *cga = (vxt_cga_t *)self;

    if (cga->scanline_timer == id) {
        // Scanline timer: 4-phase retrace counter.
        cga->status_reg = 6;
        cga->status_reg |= (cga->retrace == 3) ? 1 : 0;
        cga->status_reg |= (cga->scanline >= 224) ? 8 : 0;

        cga->retrace++;
        if (cga->retrace == 4) {
            if (cga->frame_buffer)
                render_scanline(cga, cga->scanline);
            cga->retrace = 0;
            cga->scanline++;
        }

        if (cga->scanline == 256) {
            if (cga->frame_buffer)
                render_textmode(cga);
            cga->scanline = 0;
        }
    } else {
        // Cursor blink timer.
        crtc_blink_tick(&cga->cursor, &cga->is_dirty);
    }
}

// ── Public API ──────────────────────────────────────────────────────────

vxt_cga_t *vxt_cga_create(void) {
    vxt_cga_t *cga = (vxt_cga_t *)vxt_allocate_peripheral(sizeof(vxt_cga_t));

    // Fill VRAM with pseudo-random data, matching hardware power-on
    // behaviour (uninitialized VRAM).
    utils_fill_random(cga->mem, CGA_MEMORY_SIZE, 0x12345678);

    cga->base = (vxt_peripheral_t){
        .class   = VXT_CLASS_VIDEO,
        .install = cga_install,
        .reset   = cga_reset,
        .name    = cga_name,
        .read    = cga_read,
        .write   = cga_write,
        .io_in   = cga_io_in,
        .io_out  = cga_io_out,
        .timer   = cga_timer,
    };
    return cga;
}

VXT_MODULE(cga) {
    vxt_cga_t *cga = vxt_cga_create();
    vxt_register_peripheral(&cga->base, inst_name);
    return true;
}

