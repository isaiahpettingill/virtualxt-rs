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

#include "modules/modules.h"
#include "modules/hgc/hgc.h"
#include "modules/hgc/hgc_font.h"
#include "modules/chipset/ppi.h"
#include "utils/utils.h"
#include "vxt/frontend.h"

// ── MDA monochrome palette ──────────────────────────────────────────────
//
// Linear grayscale: 16 foreground levels × 16 background levels.
// MDA/HGC is monochrome, so we map the 4-bit intensity to a grayscale value.

static inline uint32_t mda_gray(uint8_t level) {
    uint32_t v = ((uint32_t)level * 255u) / 15u;
    return (v << 16) | (v << 8) | v;
}

// ── Helpers ─────────────────────────────────────────────────────────────

static inline uint32_t sanitize_address(uint32_t ptr) {
    return ptr & (HGC_MEMORY_SIZE - 1);
}

// ── Rendering ───────────────────────────────────────────────────────────

// Render a single graphics scanline.
static void render_scanline(vxt_hgc_t *hgc, unsigned int y) {
    if (y >= 348 || !(hgc->mode_ctrl_reg & 0x02))
        return;

    hgc->is_dirty = true;

    unsigned int page_offset = (hgc->mode_ctrl_reg & 0x80) ? 0x4000 : 0x0000;
    unsigned int bank_offset = (y & 1) ? 0x2000 : 0x0000;
    unsigned int line_in_bank = y / 2;
    unsigned int base_offset = page_offset + bank_offset + line_in_bank * 90;

    for (unsigned int x = 0; x < 720; x++) {
        unsigned int byte_offset = base_offset + (x / 8);
        unsigned int bit_offset = 7 - (x & 7);
        uint8_t pixel = (hgc->mem[sanitize_address(byte_offset)] >> bit_offset) & 1;
        uint32_t color = pixel ? 0xFFFFFF : 0x000000;
        hgc->frame_buffer[y * 720 + x] = color;
    }
}

// Render the full text-mode screen (called once per 348-scanline frame).
static void render_textmode(vxt_hgc_t *hgc) {
    if (!hgc->is_dirty || (hgc->mode_ctrl_reg & 0x02))
        return;

    hgc->is_dirty = false;
    int video_page = ((int)hgc->crt_reg[0xC] << 8) + (int)hgc->crt_reg[0xD];
    int num_col = 80;
    int num_char = num_col * 25;

    for (int i = 0; i < num_char; i++) {
        int cell_offset = video_page + i * 2;
        uint8_t ch   = hgc->mem[sanitize_address((uint32_t)cell_offset)];
        uint8_t attr = hgc->mem[sanitize_address((uint32_t)(cell_offset + 1))];

        int x = (i % num_col) * 9;
        int y = (i / num_col) * 14;

        uint8_t fg = attr & 0x0F;
        uint8_t bg = (attr >> 4) & 0x0F;

        if (attr & 0x80) {
            if (hgc->mode_ctrl_reg & 0x20) {
                fg = hgc->cursor.blink ? bg : fg;
            } else {
                bg += 8;
            }
        }

        uint32_t fg_color = mda_gray(fg);
        uint32_t bg_color = mda_gray(bg);

        for (int row = 0; row < 14; row++) {
            uint8_t glyph_line = mda_font[ch * 14 + row];
            for (int col = 0; col < 8; col++) {
                uint8_t mask = (uint8_t)(0x80 >> col);
                uint32_t color = (glyph_line & mask) ? fg_color : bg_color;
                hgc->frame_buffer[720 * (y + row) + x + col] = color;
            }
            // 9th column: duplicate 8th for box-drawing chars (0xC0-0xDF).
            if (ch >= 0xC0 && ch <= 0xDF) {
                uint8_t mask = 0x01;
                uint32_t color = (glyph_line & mask) ? fg_color : bg_color;
                hgc->frame_buffer[720 * (y + row) + x + 8] = color;
            } else {
                hgc->frame_buffer[720 * (y + row) + x + 8] = bg_color;
            }
        }
    }

    if (hgc->cursor.blink && hgc->cursor.visible) {
        int cx = (int)hgc->cursor.offset % num_col;
        int cy = (int)hgc->cursor.offset / num_col;

        if (cx < num_col && cy < 25) {
            int x = cx * 9;
            int y = cy * 14;
            uint32_t offset = sanitize_address(
                (uint32_t)(video_page + (num_col * 2 * cy + cx * 2 + 1)));
            uint8_t attr = hgc->mem[offset];
            uint8_t bg = (attr >> 4) & 0x0F;
            uint32_t cursor_color = mda_gray(bg);

            int start = (int)hgc->cursor.start;
            int end   = (int)hgc->cursor.end;
            if (end > 13) end = 13;

            for (int row = start; row <= end; row++) {
                for (int col = 0; col < 9; col++) {
                    hgc->frame_buffer[720 * (y + row) + x + col] = cursor_color;
                }
            }
        }
    }
}

// ── Vtable callbacks ────────────────────────────────────────────────────

static bool hgc_install(vxt_peripheral_t *self) {
    vxt_hgc_t *hgc = (vxt_hgc_t *)self;

    video_attach_frontend(&hgc->frame_buffer, &hgc->modeset_callback, 720, 350);

    vxt_register_memory_range(self, HGC_MEMORY_BASE,
                              HGC_MEMORY_BASE + HGC_MEMORY_SIZE - 1);
    vxt_register_io_range(self, 0x3B0, 0x3BF);

    vxt_register_timer(self, HGC_CURSOR_US);
    hgc->scanline_timer = vxt_register_timer(self, HGC_SCANLINE_US);

    // Notify PPI that a monochrome adapter is present.
    vxt_peripheral_t *ppi_base = vxt_peripheral_find_class(VXT_CLASS_PPI);
    if (ppi_base)
        vxt_ppi_set_video_switches((vxt_ppi_t *)ppi_base, true);

    return true;
}

static const char *hgc_name(vxt_peripheral_t *self) {
    (void)self;
    return "HGC (Hercules Graphics Card)";
}

static bool hgc_reset(vxt_peripheral_t *self) {
    vxt_hgc_t *hgc = (vxt_hgc_t *)self;

    hgc->cursor.visible = true;
    hgc->cursor.start   = 11;
    hgc->cursor.end     = 12;
    hgc->cursor.offset  = 0;
    hgc->is_dirty       = true;

    hgc->mode_ctrl_reg  = 0x28;  // high-res, video enabled
    hgc->config_reg     = 0x00;
    hgc->status_reg     = 0;

    return true;
}

static uint8_t hgc_read(vxt_peripheral_t *self, uint32_t addr) {
    vxt_hgc_t *hgc = (vxt_hgc_t *)self;
    return hgc->mem[(addr - HGC_MEMORY_BASE) & HGC_VRAM_MASK];
}

static void hgc_write(vxt_peripheral_t *self, uint32_t addr, uint8_t data) {
    vxt_hgc_t *hgc = (vxt_hgc_t *)self;
    hgc->mem[(addr - HGC_MEMORY_BASE) & HGC_VRAM_MASK] = data;
    hgc->is_dirty = true;
}

static uint8_t hgc_io_in(vxt_peripheral_t *self, uint16_t port) {
    vxt_hgc_t *hgc = (vxt_hgc_t *)self;

    switch (port) {
    case 0x3B0: case 0x3B2: case 0x3B4: case 0x3B6:
        return hgc->crt_addr;
    case 0x3B1: case 0x3B3: case 0x3B5: case 0x3B7:
        return (hgc->crt_addr < HGC_CRTC_REGS) ? hgc->crt_reg[hgc->crt_addr] : 0;
    case 0x3B8:
        return hgc->mode_ctrl_reg;
    case 0x3BA:
        return hgc->status_reg;
    case 0x3BF:
        return hgc->config_reg;
    default:
        return 0xFF; // open bus
    }
}

static void hgc_io_out(vxt_peripheral_t *self, uint16_t port, uint8_t data) {
    vxt_hgc_t *hgc = (vxt_hgc_t *)self;
    hgc->is_dirty = true;

    switch (port) {
    case 0x3B0: case 0x3B2: case 0x3B4: case 0x3B6:
        hgc->crt_addr = data;
        break;

    case 0x3B1: case 0x3B3: case 0x3B5: case 0x3B7:
        if (hgc->crt_addr < HGC_CRTC_REGS)
            hgc->crt_reg[hgc->crt_addr] = data;
        crtc_cursor_write(&hgc->cursor, hgc->crt_addr, data, 14);
        break;

    case 0x3B8:
        hgc->mode_ctrl_reg = data;
        if (hgc->modeset_callback) {
            bool graphics = (data & 0x02) && (hgc->config_reg & 0x01);
            if (graphics)
                hgc->modeset_callback(720, 348);
            else
                hgc->modeset_callback(720, 350);
        }
        break;

    case 0x3BF:
        hgc->config_reg = data;
        break;
    }
}

static void hgc_timer(vxt_peripheral_t *self, vxt_timer_id_t id,
                      unsigned int cycles) {
    (void)cycles;
    vxt_hgc_t *hgc = (vxt_hgc_t *)self;

    if (hgc->scanline_timer == id) {
        // Scanline timer: 4-phase retrace counter.
        hgc->status_reg = 0;
        hgc->status_reg |= (hgc->retrace == 3) ? 0x01 : 0;
        hgc->status_reg |= (hgc->scanline >= 348) ? 0x80 : 0;

        hgc->retrace++;
        if (hgc->retrace == 4) {
            if (hgc->frame_buffer)
                render_scanline(hgc, hgc->scanline);
            hgc->retrace = 0;
            hgc->scanline++;
        }

        if (hgc->scanline == 448) {
            if (hgc->frame_buffer)
                render_textmode(hgc);
            hgc->scanline = 0;
        }
    } else {
        // Cursor blink timer.
        crtc_blink_tick(&hgc->cursor, &hgc->is_dirty);
    }
}

// ── Public API ──────────────────────────────────────────────────────────

vxt_hgc_t *vxt_hgc_create(void) {
    vxt_hgc_t *hgc = (vxt_hgc_t *)vxt_allocate_peripheral(sizeof(vxt_hgc_t));

    // Fill VRAM with pseudo-random data, matching hardware power-on
    // behaviour (uninitialized VRAM).
    utils_fill_random(hgc->mem, HGC_MEMORY_SIZE, 0x12345678);

    hgc->base = (vxt_peripheral_t){
        .class   = VXT_CLASS_VIDEO,
        .install = hgc_install,
        .reset   = hgc_reset,
        .name    = hgc_name,
        .read    = hgc_read,
        .write   = hgc_write,
        .io_in   = hgc_io_in,
        .io_out  = hgc_io_out,
        .timer   = hgc_timer,
    };
    return hgc;
}

VXT_MODULE(hgc) {
    vxt_hgc_t *hgc = vxt_hgc_create();
    vxt_register_peripheral(&hgc->base, inst_name);
    return true;
}

