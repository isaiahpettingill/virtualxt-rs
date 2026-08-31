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

#include "modules/chipset/dma.h"

// ── Internal helpers ────────────────────────────────────────────────────

static void dma_do_reset(vxt_dma_t *dma) {
    vxt_peripheral_zero_state(&dma->base, sizeof(*dma));
    for (int i = 0; i < 4; i++)
        dma->channels[i].masked = true;
}

static void dma_update_count(vxt_dma_t *dma, unsigned int channel) {
    vxt_dma_channel_t *ch = &dma->channels[channel & 3];
    ch->addr   = (ch->addr + ch->addr_step) & 0xFFFF;  // 16-bit wrap
    ch->count  = (ch->count - 1) & 0xFFFF;              // 16-bit wrap
    if ((ch->count == 0xFFFF) && ch->auto_init) {
        ch->count = ch->reload_count;
        ch->addr  = ch->reload_addr;
    }
}

// Map page register port to channel index. Returns -1 for unmapped ports.
static int page_port_to_channel(uint16_t port) {
    switch (port & 0x0F) {
    case 0x1: return 2;
    case 0x2: return 3;
    case 0x3: return 1;
    case 0x7: return 0;
    default:  return -1;
    }
}

// ── DMA callbacks ───────────────────────────────────────────────────────

static bool dma_install(vxt_peripheral_t *self) {
    vxt_register_io_range(self, 0x00, 0x0F);
    vxt_register_io_range(self, 0x80, 0x8F);
    return true;
}

static const char *dma_name(vxt_peripheral_t *self) {
    (void)self;
    return "DMA (Intel 8237)";
}

static bool dma_reset(vxt_peripheral_t *self) {
    dma_do_reset((vxt_dma_t *)self);
    return true;
}

static uint8_t dma_io_in(vxt_peripheral_t *self, uint16_t port) {
    vxt_dma_t *dma = (vxt_dma_t *)self;

    if (port >= 0x80) {
        // Page register read.
        int ch = page_port_to_channel(port);
        if (ch < 0)
            return 0xFF;
        return (uint8_t)(dma->channels[ch].page >> 16);
    }

    uint16_t mp = port & 0x0F;
    if (mp < 8) {
        // Address or count register read (flip-flop selects byte).
        vxt_dma_channel_t *ch = &dma->channels[(mp >> 1) & 3];
        uint32_t val = (mp & 1) ? ch->count : ch->addr;
        uint8_t data = (uint8_t)(val >> (dma->flip ? 8 : 0));
        dma->flip = !dma->flip;
        return data;
    }
    if (mp == 0x08)
        return 0x0F;  // Status register stub.

    return 0xFF;
}

static void dma_io_out(vxt_peripheral_t *self, uint16_t port, uint8_t data) {
    vxt_dma_t *dma = (vxt_dma_t *)self;

    if (port >= 0x80) {
        // Page register write.
        int ch = page_port_to_channel(port);
        if (ch >= 0)
            dma->channels[ch].page = (uint32_t)data << 16;
        return;
    }

    uint16_t mp = port & 0x0F;
    switch (mp) {
    case 0x0: case 0x1: case 0x2: case 0x3:
    case 0x4: case 0x5: case 0x6: case 0x7: {
        // Address or count register write (flip-flop selects byte).
        vxt_dma_channel_t *ch = &dma->channels[(mp >> 1) & 3];
        uint32_t *target = (mp & 1) ? &ch->count : &ch->addr;
        if (dma->flip)
            *target = (*target & 0x00FF) | ((uint32_t)data << 8);
        else
            *target = (*target & 0xFF00) | (uint32_t)data;

        if (mp & 1)
            ch->reload_count = *target;
        else
            ch->reload_addr = *target;
        dma->flip = !dma->flip;
        break;
    }
    case 0x08:
        // Command register.
        dma->m2m = (data & 1) != 0;
        break;
    case 0x09:
        // Request register.
        dma->channels[data & 3].request = ((data >> 2) & 1) != 0;
        break;
    case 0x0A:
        // Single channel mask.
        dma->channels[data & 3].masked = ((data >> 2) & 1) != 0;
        break;
    case 0x0B: {
        // Mode register.
        vxt_dma_channel_t *ch = &dma->channels[data & 3];
        ch->operation = (data >> 2) & 3;
        ch->mode      = (data >> 6) & 3;
        ch->auto_init = ((data >> 4) & 1) != 0;
        ch->addr_step = (data & 0x20) ? 0xFFFFFFFF : 1;
        break;
    }
    case 0x0C:
        // Clear flip-flop.
        dma->flip = false;
        break;
    case 0x0D:
        // Master reset.
        dma_do_reset(dma);
        break;
    case 0x0F:
        // Write all channel masks.
        for (int i = 0; i < 4; i++)
            dma->channels[i].masked = ((data >> i) & 1) != 0;
        break;
    }
}

// DMA transfer: read a byte from memory at channel's current address.
static uint8_t dma_transfer_read(vxt_peripheral_t *self, unsigned int channel) {
    vxt_dma_t *dma = (vxt_dma_t *)self;
    vxt_dma_channel_t *ch = &dma->channels[channel & 3];
    uint8_t data = vxt_bus_read(ch->page + ch->addr);
    dma_update_count(dma, channel);
    return data;
}

// DMA transfer: write a byte to memory at channel's current address.
static void dma_transfer_write(vxt_peripheral_t *self, unsigned int channel,
                               uint8_t data) {
    vxt_dma_t *dma = (vxt_dma_t *)self;
    vxt_dma_channel_t *ch = &dma->channels[channel & 3];
    vxt_bus_write(ch->page + ch->addr, data);
    dma_update_count(dma, channel);
}

// ── Public API ──────────────────────────────────────────────────────────

vxt_dma_t *vxt_dma_create(void) {
    vxt_dma_t *dma = (vxt_dma_t *)vxt_allocate_peripheral(sizeof(vxt_dma_t));
    for (int i = 0; i < 4; i++)
        dma->channels[i].masked = true;
    dma->base = (vxt_peripheral_t){
        .class     = VXT_CLASS_DMA,
        .install   = dma_install,
        .reset     = dma_reset,
        .name      = dma_name,
        .io_in     = dma_io_in,
        .io_out    = dma_io_out,
        .dma_read  = dma_transfer_read,
        .dma_write = dma_transfer_write,
    };
    return dma;
}
