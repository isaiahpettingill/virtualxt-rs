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
#include "modules/ega/ega.h"
#include "utils/utils.h"
#include "vxt/frontend.h"
#include "modules/chipset/ppi.h"

static const uint32_t ega_palette[64] = {
    // 64-color EGA hardware palette.  6-bit index maps rgbRGB
    // (bits 2:0 = primary RGB, bits 5:3 = secondary RGB).
    // Each channel = primary * 0xAA + secondary * 0x55.
    //
    // Index 0x06 is the famous IBM 5154 ECD "brown fix": when the input is
    // exactly R=1,G=1,B=0,r=0,g=0,b=0 (binary 000110b = 0x06) the monitor
    // dims the green channel from 0xAA to 0x55, producing brown
    // (0xAA5500) instead of dark yellow (0xAAAA00).  This remap is what
    // makes EGA-default-palette titles such as Monkey Island display
    // wood/brick walls in brown rather than greenish yellow.  Only the
    // bare value 0x06 is remapped; 0x16/0x26/0x36 keep their normal RGB.
    0x000000, 0x0000AA, 0x00AA00, 0x00AAAA, 0xAA0000, 0xAA00AA, 0xAA5500, 0xAAAAAA,
    0x000055, 0x0000FF, 0x00AA55, 0x00AAFF, 0xAA0055, 0xAA00FF, 0xAAAA55, 0xAAAAFF,
    0x005500, 0x0055AA, 0x00FF00, 0x00FFAA, 0xAA5500, 0xAA55AA, 0xAAFF00, 0xAAFFAA,
    0x005555, 0x0055FF, 0x00FF55, 0x00FFFF, 0xAA5555, 0xAA55FF, 0xAAFF55, 0xAAFFFF,
    0x550000, 0x5500AA, 0x55AA00, 0x55AAAA, 0xFF0000, 0xFF00AA, 0xFFAA00, 0xFFAAAA,
    0x550055, 0x5500FF, 0x55AA55, 0x55AAFF, 0xFF0055, 0xFF00FF, 0xFFAA55, 0xFFAAFF,
    0x555500, 0x5555AA, 0x55FF00, 0x55FFAA, 0xFF5500, 0xFF55AA, 0xFFFF00, 0xFFFFAA,
    0x555555, 0x5555FF, 0x55FF55, 0x55FFFF, 0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF,
};

static const int font_offsets[8] = {
    0x0000, 0x4000, 0x8000, 0xC000,
    0x2000, 0x6000, 0xA000, 0xE000
};

static inline uint32_t sanitize_address(uint32_t ptr) {
    return ptr & (EGA_MEMORY_SIZE - 1);
}

static uint32_t color_lookup(vxt_ega_t *ega, uint8_t index) {
    uint8_t attr_val = ega->regs.attr_reg[index & 0xF];
    uint8_t pal_index = attr_val & 0x3F;
    return ega_palette[pal_index];
}

static void update_video_mode(vxt_ega_t *ega) {
    unsigned int dots = (ega->regs.seq_reg[1] & 1) ? 8 : 9;
    // Width = (Horizontal Display End + 1) * dots_per_char.
    // The Horizontal Retrace Skew field (crt_reg[5] bits 6:5) is a timing
    // delay for the retrace pulse and does NOT reduce the number of
    // displayed characters, so it is not subtracted here.  The IBM EGA
    // BIOS programs a non-zero skew (e.g. 0x5B for mode 3 enhanced →
    // skew=2); subtracting it would yield 624 pixels instead of 640.
    ega->width = (unsigned int)(ega->regs.crt_reg[1] + 1) * dots;
    ega->height = (unsigned int)(
        ega->regs.crt_reg[0x12]
        | ((ega->regs.crt_reg[7] & 2) ? 0x100 : 0)
        | ((ega->regs.crt_reg[7] & 0x40) ? 0x200 : 0)
    ) + 1;

    unsigned int htotal = (unsigned int)ega->regs.crt_reg[0] + 5;
    unsigned int vtotal = (unsigned int)ega->regs.crt_reg[6]
        | ((ega->regs.crt_reg[7] & 1) ? 0x100 : 0)
        | ((ega->regs.crt_reg[7] & 0x20) ? 0x200 : 0);
    // IBM EGA timing is not VGA-style 2-bit clock select. The BIOS tables use:
    //   - misc_output bit 2 to select the master clock family
    //       0 = 14.318 MHz (CGA-compatible)
    //       1 = 16.257 MHz (enhanced 350-line)
    //   - sequencer clocking mode bit 3 (DCR) to divide that clock by 2 for
    //     40-column / low-resolution timing.
    double pixel_clock = (ega->regs.misc_output & 0x04) ? 16257000.0 : 14318180.0;
    if (ega->regs.seq_reg[1] & 0x08)
        pixel_clock /= 2.0;

    if (ega->regs.crt_reg[9] & 0x80)
        ega->height >>= 1;

    ega->bpp = 4;
    ega->textmode = true;

    if (ega->regs.attr_reg[0x10] & 1) {
        ega->textmode = false;
        switch ((ega->regs.gfx_reg[5] >> 5) & 3) {
        case 0:
            ega->bpp = ((ega->regs.attr_reg[0x12] & 0xF) == 1) ? 1 : 4;
            break;
        case 1:
            ega->bpp = 2;
            break;
        case 2: case 3:
            ega->bpp = 8;
            ega->width = 320;
            ega->height = 200;
            break;
        }
    }

    if (ega->width < 160) ega->width = 160;
    if (ega->width > 640) ega->width = 640;
    if (ega->height < 100) ega->height = 100;
    if (ega->height > 350) ega->height = 350;

    ega->vtotal = vtotal;
    if (ega->vtotal < ega->height) ega->vtotal = ega->height;
    if (ega->vtotal < 200) ega->vtotal = 200;

    double freq_div = (double)(htotal * dots);
    unsigned int interval_us = (freq_div > 0)
        ? (unsigned int)(500000.0 / (pixel_clock / freq_div)) : 0;
    vxt_set_timer_interval(&ega->base, ega->scanline_timer, interval_us);

    if (ega->modeset_callback)
        ega->modeset_callback(ega->width, ega->height);
}

static void blit_char(vxt_ega_t *ega, int ch, uint8_t attr, int x, int y) {
    uint8_t bg_color_index = (attr & 0x70) >> 4;
    uint8_t fg_color_index = attr & 0xF;

    if (attr & 0x80) {
        uint8_t mode_ctrl = ega->regs.attr_reg[0x10];
        if (mode_ctrl & 8)
            fg_color_index = ega->cursor.blink ? bg_color_index : fg_color_index;
        else
            bg_color_index += 8;
    }

    uint32_t bg_color = color_lookup(ega, bg_color_index);
    uint32_t fg_color = color_lookup(ega, fg_color_index);

    uint8_t char_map_reg = ega->regs.seq_reg[0x3];
    int font_a = ((char_map_reg >> 3) & 4) | ((char_map_reg >> 2) & 3);
    int font_b = ((char_map_reg >> 2) & 4) | (char_map_reg & 3);
    int font = (attr & 8) ? font_offsets[font_b] : font_offsets[font_a];

    int ch_idx = ch;
    int start = 0;
    int end = 13;

    if (ch < 0) {
        ch_idx = 0xDB;
        start = (int)ega->cursor.start;
        end = (int)ega->cursor.end;
    }

    for (;;) {
        int n = start % 14;
        uint8_t glyph_line = ega->mem[sanitize_address(
            (uint32_t)(font + ch_idx * 32 + n))];

        for (int j = 0; j < 8; j++) {
            uint8_t mask = (uint8_t)(0x80 >> j);
            uint32_t color = (glyph_line & mask) ? fg_color : bg_color;
            int offset = (int)ega->width * (y + n) + x + j;
            ega->frame_buffer[offset] = color;
        }

        if (n == end)
            break;
        start++;
    }
}

static void render_textmode(vxt_ega_t *ega) {
    if (!ega->is_dirty || !ega->textmode || !ega->frame_buffer)
        return;

    ega->is_dirty = false;

    // Attribute Controller Palette Address Source bit (AR, bit 5).
    // When clear the EGA hardware blanks the display.
    if (!(ega->regs.attr_addr & 0x20)) {
        for (unsigned int i = 0; i < ega->width * ega->height; i++)
            ega->frame_buffer[i] = 0;
        return;
    }
    int video_page = ((int)ega->regs.crt_reg[0xC] << 8) + (int)ega->regs.crt_reg[0xD];
    int num_col = (ega->width > 320) ? 80 : 40;
    int num_char = num_col * 25;

    for (int i = 0; i < num_char; i++) {
        int cell_offset = (int)EGA_CGA_BASE + video_page + i * 2;
        uint8_t ch = ega->mem[sanitize_address((uint32_t)cell_offset)];
        uint8_t attr = ega->mem[sanitize_address((uint32_t)(cell_offset + 1))];
        blit_char(ega, (int)ch, attr, (i % num_col) * 8, (i / num_col) * 14);
    }

    if (ega->cursor.blink && ega->cursor.visible) {
        int cx = (int)ega->cursor.offset % num_col;
        int cy = (int)ega->cursor.offset / num_col;

        if (cx < num_col && cy < 25) {
            uint32_t offset = sanitize_address(
                (uint32_t)(EGA_CGA_BASE + video_page + (num_col * 2 * cy + cx * 2 + 1)));
            uint8_t attr = (ega->mem[offset] & 0x70) | 0xF;
            blit_char(ega, -1, attr, cx * 8, cy * 14);
        }
    }
}

static void render_scanline(vxt_ega_t *ega, unsigned int y) {
    if (y >= ega->height || ega->textmode || !ega->frame_buffer)
        return;

    // Attribute Controller Palette Address Source bit (AR, bit 5).
    // When clear the EGA hardware blanks the display.
    if (!(ega->regs.attr_addr & 0x20)) {
        for (unsigned int x = 0; x < ega->width; x++)
            ega->frame_buffer[y * ega->width + x] = 0;
        return;
    }

    ega->is_dirty = true;
    unsigned int video_page = ((unsigned int)ega->regs.crt_reg[0xC] << 8)
        | (unsigned int)ega->regs.crt_reg[0xD];
    unsigned int line_compare = (unsigned int)ega->regs.crt_reg[0x18]
        | ((ega->regs.crt_reg[7] & 0x10) ? 0x100u : 0u)
        | ((ega->regs.crt_reg[9] & 0x40) ? 0x200u : 0u);
    bool wrapped = y > line_compare;
    unsigned int scan_y = wrapped ? (y - (line_compare + 1)) : y;

    for (unsigned int x = 0; x < ega->width; x++) {
        uint32_t color = 0;

        switch (ega->bpp) {
        case 1: {
            uint32_t addr = (scan_y >> 1) * 80 + (scan_y & 1) * 8192 + (x >> 3);
            uint8_t index = (ega->mem[sanitize_address(EGA_CGA_BASE + addr)] >> (7 - (x & 7))) & 1;
            color = color_lookup(ega, index);
            break;
        }
        case 2: {
            uint32_t addr = (scan_y >> 1) * 80 + (scan_y & 1) * 8192 + (x >> 2);
            uint8_t index = (ega->mem[sanitize_address(EGA_CGA_BASE + addr)] >> (6 - (x & 3) * 2)) & 3;
            color = color_lookup(ega, index);
            break;
        }
        case 4: {
            unsigned int row_stride = (unsigned int)ega->regs.crt_reg[0x13] << 1;
            if (!row_stride)
                row_stride = ega->width >> 3;

            uint32_t addr = scan_y * row_stride + (x >> 3) + (wrapped ? 0u : video_page);
            unsigned int shift = 7 - (x & 7);

            uint8_t index = (ega->mem[sanitize_address(addr)] >> shift) & 1;
            index |= ((ega->mem[sanitize_address(addr + EGA_PLANE_SIZE)] >> shift) & 1) << 1;
            index |= ((ega->mem[sanitize_address(addr + EGA_PLANE_SIZE * 2)] >> shift) & 1) << 2;
            index |= ((ega->mem[sanitize_address(addr + EGA_PLANE_SIZE * 3)] >> shift) & 1) << 3;

            color = color_lookup(ega, index);
            break;
        }
        case 8: {
            uint32_t addr = scan_y * ega->width + x + (wrapped ? 0u : video_page);
            color = ega_palette[ega->mem[sanitize_address(addr)] & 0x3F];
            break;
        }
        }

        ega->frame_buffer[y * ega->width + x] = color;
    }
}

static uint8_t rotate_op(const uint8_t *gc, uint8_t data) {
    uint8_t v = data;
    for (uint8_t i = 0; i < (gc[3] & 7); i++)
        v = (uint8_t)((v >> 1) | ((v & 1) << 7));
    return v;
}

static uint8_t logic_op(const uint8_t *gc, uint8_t data, uint8_t latch) {
    switch ((gc[3] >> 3) & 3) {
    case 1: return data & latch;
    case 2: return data | latch;
    case 3: return data ^ latch;
    default: return data;
    }
}

static bool ega_install(vxt_peripheral_t *self) {
    vxt_ega_t *ega = (vxt_ega_t *)self;

    video_attach_frontend(&ega->frame_buffer, &ega->modeset_callback, 640, 350);

    vxt_register_memory_range(self, EGA_MEMORY_BASE,
                              EGA_MEMORY_BASE + 0x20000 - 1);

    vxt_register_timer(self, EGA_CURSOR_US);
    ega->scanline_timer = vxt_register_timer(self, 0);
    ega->refresh_timer = vxt_register_timer(self, 1000000 / 60);

    vxt_register_io_range(self, 0x3C0, 0x3C2);
    vxt_register_io_range(self, 0x3C4, 0x3C5);
    vxt_register_io_range(self, 0x3CA, 0x3CA);
    vxt_register_io_range(self, 0x3CC, 0x3CC);
    vxt_register_io_range(self, 0x3CE, 0x3CF);
    vxt_register_io_range(self, 0x3D4, 0x3D5);
    vxt_register_io_range(self, 0x3DA, 0x3DA);

    vxt_peripheral_t *ppi_base = vxt_peripheral_find_class(VXT_CLASS_PPI);
    if (ppi_base)
        vxt_ppi_set_video_switches((vxt_ppi_t *)ppi_base, false);

    return true;
}

static const char *ega_name(vxt_peripheral_t *self) {
    (void)self;
    return "EGA Compatible Video Adapter";
}

static bool ega_reset(vxt_peripheral_t *self) {
    vxt_ega_t *ega = (vxt_ega_t *)self;
    ega->is_dirty = true;
    ega->regs.status_reg = 0;
    ega->retrace_phase = false;
    ega->scanline = 0;
    return true;
}

static uint8_t ega_read(vxt_peripheral_t *self, uint32_t addr) {
    vxt_ega_t *ega = (vxt_ega_t *)self;
    uint32_t mstart = addr - EGA_MEMORY_BASE;

    if (ega->textmode)
        return ega->mem[sanitize_address(mstart)];

    ega->mem_latch[0] = ega->mem[sanitize_address(mstart)];
    ega->mem_latch[1] = ega->mem[sanitize_address(mstart + EGA_PLANE_SIZE)];
    ega->mem_latch[2] = ega->mem[sanitize_address(mstart + EGA_PLANE_SIZE * 2)];
    ega->mem_latch[3] = ega->mem[sanitize_address(mstart + EGA_PLANE_SIZE * 3)];

    // Read Mode 1: per-pixel color comparison across planes.
    // Result byte has bit N set if the pixel at position N matches
    // the Color Compare register (gfx_reg[2]) on all planes where
    // Color Don't Care (gfx_reg[7]) has the corresponding bit set.
    if (ega->regs.gfx_reg[5] & 8) {
        uint8_t data = 0xFF;
        for (uint32_t i = 0; i < 4; i++) {
            uint8_t m = (uint8_t)(1 << i);
            if (ega->regs.gfx_reg[7] & m) {
                uint8_t compare = (ega->regs.gfx_reg[2] & m) ? 0xFF : 0x00;
                data &= ~(ega->mem_latch[i] ^ compare);
            }
        }
        return data;
    }

    return ega->mem_latch[ega->regs.gfx_reg[4] & 3];
}

// Apply a computed byte to one plane through the bit mask.
static inline void ega_write_plane(vxt_ega_t *ega, uint32_t mstart,
                                   uint32_t plane, uint8_t bit_mask, uint8_t value) {
    ega->mem[sanitize_address(mstart + EGA_PLANE_SIZE * plane)] =
        (bit_mask & value) | ((uint8_t)~bit_mask & ega->mem_latch[plane]);
}

static void ega_write(vxt_peripheral_t *self, uint32_t addr, uint8_t data) {
    vxt_ega_t *ega = (vxt_ega_t *)self;
    uint32_t mstart = addr - EGA_MEMORY_BASE;
    ega->is_dirty = true;

    if (ega->textmode) {
        ega->mem[sanitize_address(mstart)] = data;
        return;
    }

    const uint8_t *gr = ega->regs.gfx_reg;
    uint8_t bit_mask = gr[8];
    uint8_t map_mask = ega->regs.seq_reg[2] & 0xF;

    switch (gr[5] & 3) {
    case 0: {
        uint8_t rdata = rotate_op(gr, data);
        for (uint32_t i = 0; i < 4; i++) {
            uint8_t m = (uint8_t)(1 << i);
            if (!(map_mask & m))
                continue;
            uint8_t value = (gr[1] & m) ? ((gr[0] & m) ? 0xFF : 0) : rdata;
            ega_write_plane(ega, mstart, i, bit_mask,
                            logic_op(gr, value, ega->mem_latch[i]));
        }
        break;
    }
    case 1:
        for (uint32_t i = 0; i < 4; i++) {
            if (map_mask & (1u << i))
                ega_write_plane(ega, mstart, i, 0xFF, ega->mem_latch[i]);
        }
        break;
    case 2:
        for (uint32_t i = 0; i < 4; i++) {
            uint8_t m = (uint8_t)(1 << i);
            if (!(map_mask & m))
                continue;
            uint8_t value = (data & m) ? 0xFF : 0;
            ega_write_plane(ega, mstart, i, bit_mask,
                            logic_op(gr, value, ega->mem_latch[i]));
        }
        break;
    case 3: {
        // Mode 3 merges with the ANDed set/reset value, not the bit mask.
        uint8_t value = rotate_op(gr, data) & bit_mask;
        for (uint32_t i = 0; i < 4; i++) {
            uint8_t m = (uint8_t)(1 << i);
            if (map_mask & m) {
                uint8_t sr = (gr[0] & m) ? 0xFF : 0;
                ega->mem[sanitize_address(mstart + EGA_PLANE_SIZE * i)] =
                    (value & sr) | ((uint8_t)~value & ega->mem_latch[i]);
            }
        }
        break;
    }
    }
}

static uint8_t ega_io_in(vxt_peripheral_t *self, uint16_t port) {
    vxt_ega_t *ega = (vxt_ega_t *)self;

    switch (port) {
    case 0x3C0: return ega->regs.attr_addr;
    case 0x3C1: return ega->regs.attr_reg[ega->regs.attr_addr & 0x1F];
    case 0x3C2: {
        // Input Status Register 0 — includes switch sense at bit 4.
        ega->regs.flip_3C0 = false;
        uint8_t sw_sel = (ega->regs.misc_output >> 2) & 3;
        uint8_t sw_bit = (ega->dip_switches >> (3 - sw_sel)) & 1;
        return (ega->regs.status_reg_0 & 0xEF) | (sw_bit << 4);
    }
    case 0x3DA:
        ega->regs.flip_3C0 = false;
        return ega->regs.status_reg;
    case 0x3C4: return ega->regs.seq_addr;
    case 0x3C5: return ega->regs.seq_reg[ega->regs.seq_addr];
    case 0x3CA: return ega->regs.feature_ctrl_reg;
    case 0x3CC: return ega->regs.misc_output;
    case 0x3CE: return ega->regs.gfx_addr;
    case 0x3CF: return ega->regs.gfx_reg[ega->regs.gfx_addr];
    case 0x3D4: return ega->regs.crt_addr;
    case 0x3D5: return ega->regs.crt_reg[ega->regs.crt_addr];
    default: return 0xFF; // open bus
    }
}

static void ega_io_out(vxt_peripheral_t *self, uint16_t port, uint8_t data) {
    vxt_ega_t *ega = (vxt_ega_t *)self;
    ega->is_dirty = true;

    switch (port) {
    case 0x3C0: case 0x3C1:
        if (ega->regs.flip_3C0) {
            uint8_t ai = ega->regs.attr_addr & 0x1F;
            ega->regs.attr_reg[ai] = data;
            if (ai == 0x10 || ai == 0x12)
                update_video_mode(ega);
        } else {
            ega->regs.attr_addr = data;
        }
        ega->regs.flip_3C0 = !ega->regs.flip_3C0;
        break;
    case 0x3C2:
        ega->regs.misc_output = data;
        break;
    case 0x3C4:
        ega->regs.seq_addr = data;
        break;
    case 0x3C5:
        ega->regs.seq_reg[ega->regs.seq_addr] = data;
        // Only Clocking Mode (reg 1) affects display mode (dots per char).
        // Map Mask (reg 2) and others are operational registers that must
        // not trigger update_video_mode, which would reset the textmode
        // flag during every INT 10h write-pixel call.
        if (ega->regs.seq_addr == 1)
            update_video_mode(ega);
        break;
    case 0x3CE:
        ega->regs.gfx_addr = data;
        break;
    case 0x3CF:
        ega->regs.gfx_reg[ega->regs.gfx_addr] = data;
        // Only Mode Register (reg 5) and Miscellaneous (reg 6) affect
        // display mode.  Operational registers like Set/Reset (0),
        // Enable Set/Reset (1), Color Compare (2), Data Rotate (3),
        // Read Map Select (4), Bit Mask (8) etc. must not trigger
        // update_video_mode during normal drawing.
        if (ega->regs.gfx_addr == 5 || ega->regs.gfx_addr == 6)
            update_video_mode(ega);
        break;
    case 0x3D4:
        ega->regs.crt_addr = data;
        break;
    case 0x3D5:
        ega->regs.crt_reg[ega->regs.crt_addr] = data;
        if (!crtc_cursor_write(&ega->cursor, ega->regs.crt_addr, data, 14))
            update_video_mode(ega);
        break;
    case 0x3DA:
        ega->regs.feature_ctrl_reg = data;
        break;
    }
}

static void ega_timer(vxt_peripheral_t *self, vxt_timer_id_t id,
                      unsigned int cycles) {
    (void)cycles;
    vxt_ega_t *ega = (vxt_ega_t *)self;

    if (ega->scanline_timer == id) {
        // 2-phase scanline state machine.
        // Real EGA ISR1 bit 0 = 1 during horizontal/vertical retrace,
        // 0 during active display.  Bit 3 = 1 during vertical retrace.
        // The BIOS POST counts bit-0 low->high transitions between
        // vertical sync pulses; during vblank bit 0 must stay high so
        // no extra transitions are counted.
        ega->regs.status_reg = 6;  // bits 1-2 always set

        ega->retrace_phase = !ega->retrace_phase;

        if (ega->scanline >= ega->height) {
            // Vertical retrace: force bit 0 = 1, bit 3 = 1.
            ega->regs.status_reg |= 0x09;
        } else if (ega->retrace_phase) {
            // Horizontal retrace during active display.
            ega->regs.status_reg |= 0x01;
        }
        // else: active display, bit 0 = 0.

        // Bits 4-5 follow display enable (bit 0) for BIOS POST timing test.
        if (ega->regs.status_reg & 1)
            ega->regs.status_reg |= 0x30;

        if (!ega->retrace_phase) {
            // End of scanline: advance to next scanline and render.
            if (ega->frame_buffer && !ega->textmode)
                render_scanline(ega, ega->scanline);
            ega->scanline++;
            if (ega->scanline >= ega->vtotal) {
                ega->scanline = 0;
                if (ega->frame_buffer && ega->textmode)
                    render_textmode(ega);
            }
        }
    } else if (ega->refresh_timer == id) {
        if (ega->frame_buffer)
            render_textmode(ega);
    } else {
        // Cursor blink timer.
        crtc_blink_tick(&ega->cursor, &ega->is_dirty);
    }
}

vxt_ega_t *vxt_ega_create(void) {
    vxt_ega_t *ega = (vxt_ega_t *)vxt_allocate_peripheral(sizeof(vxt_ega_t));

    // Fill VRAM with pseudo-random data, matching hardware power-on
    // behaviour (uninitialized VRAM).
    utils_fill_random(ega->mem, EGA_MEMORY_SIZE, 0x12345678);

    // EGA DIP switches: default 0x09 = primary adapter, Enhanced Color
    // Display.  The EGA BIOS reads these via the switch-sense mechanism
    // (misc_output bits 3:2 select which switch, bit 4 of ISR0 returns
    // the value).  Values 3 and 9 indicate a 350-line capable monitor.
    ega->vtotal = 350;
    ega->dip_switches = 0x09;

    ega->base = (vxt_peripheral_t){
        .class   = VXT_CLASS_VIDEO,
        .install = ega_install,
        .reset   = ega_reset,
        .name    = ega_name,
        .read    = ega_read,
        .write   = ega_write,
        .io_in   = ega_io_in,
        .io_out  = ega_io_out,
        .timer   = ega_timer,
    };
    return ega;
}

VXT_MODULE(ega) {
    vxt_ega_t *ega = vxt_ega_create();
    vxt_register_peripheral(&ega->base, inst_name);
    return true;
}
