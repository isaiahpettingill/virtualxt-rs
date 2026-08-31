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

#include "modules/chipset/pic.h"

// ── PIC callbacks ───────────────────────────────────────────────────────

static bool pic_install(vxt_peripheral_t *self) {
    vxt_register_io_range(self, 0x20, 0x21);
    return true;
}

static const char *pic_name(vxt_peripheral_t *self) {
    (void)self;
    return "PIC (Intel 8259)";
}

static bool pic_reset(vxt_peripheral_t *self) {
    vxt_pic_t *pic = (vxt_pic_t *)self;
    vxt_peripheral_zero_state(self, sizeof(*pic));
    return true;
}

static uint8_t pic_io_in(vxt_peripheral_t *self, uint16_t port) {
    vxt_pic_t *pic = (vxt_pic_t *)self;
    switch (port) {
    case 0x20:
        return (pic->read_mode != 0) ? pic->service_reg : pic->request_reg;
    case 0x21:
        return pic->mask_reg;
    }
    return 0xFF; // open bus
}

static void pic_io_out(vxt_peripheral_t *self, uint16_t port, uint8_t data) {
    vxt_pic_t *pic = (vxt_pic_t *)self;
    switch (port) {
    case 0x20:
        if (data & 0x10) {
            // ICW1: start initialization sequence.
            pic->icw_step = 1;
            pic->mask_reg = 0;
            pic->icw[pic->icw_step] = data;
            pic->icw_step++;
            return;
        }

        // OCW3: read mode select.
        if (((data & 0x98) == 0x08) && (data & 0x02))
            pic->read_mode = data & 0x02;

        // OCW2: non-specific EOI.
        if (data & 0x20) {
            for (uint8_t i = 0; i < 8; i++) {
                if ((pic->service_reg >> i) & 1) {
                    pic->service_reg ^= (uint8_t)(1u << i);
                    return;
                }
            }
        }
        break;

    case 0x21:
        // Skip ICW3 in single-chip mode (bit 1 of ICW1).
        if ((pic->icw_step == 3) && (pic->icw[1] & 0x02))
            pic->icw_step = 4;

        if (pic->icw_step < 5) {
            pic->icw[pic->icw_step] = data;
            pic->icw_step++;
            return;
        }
        pic->mask_reg = data;
        break;
    }
}

// Return the next pending interrupt vector, or -1 if none.
static int pic_next(vxt_peripheral_t *self) {
    vxt_pic_t *pic = (vxt_pic_t *)self;
    uint8_t has = pic->request_reg & (uint8_t)(~pic->mask_reg);

    for (uint8_t i = 0; i < 8; i++) {
        uint8_t mask = (uint8_t)(1u << i);
        if (!(has & mask))
            continue;
        if ((pic->request_reg & mask) && !(pic->service_reg & mask)) {
            pic->request_reg ^= mask;
            // In auto-EOI mode (ICW4 bit 1) the ISR bit is left clear.
            if (!(pic->icw[4] & 0x02))
                pic->service_reg |= mask;
            return (int)(pic->icw[2] + i);
        }
    }
    return -1;
}

// Assert an IRQ line.
static void pic_irq(vxt_peripheral_t *self, unsigned int line) {
    vxt_pic_t *pic = (vxt_pic_t *)self;
    pic->request_reg |= (uint8_t)(1u << line);
}

// ── Public API ──────────────────────────────────────────────────────────

vxt_pic_t *vxt_pic_create(void) {
    vxt_pic_t *pic = (vxt_pic_t *)vxt_allocate_peripheral(sizeof(vxt_pic_t));
    pic->base = (vxt_peripheral_t){
        .class    = VXT_CLASS_PIC,
        .install  = pic_install,
        .reset    = pic_reset,
        .name     = pic_name,
        .io_in    = pic_io_in,
        .io_out   = pic_io_out,
        .pic_next = pic_next,
        .pic_irq  = pic_irq,
    };
    return pic;
}
