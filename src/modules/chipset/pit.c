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

#include "modules/chipset/pit.h"

// ── PIT callbacks ───────────────────────────────────────────────────────

static bool pit_install(vxt_peripheral_t *self) {
    vxt_register_io_range(self, 0x40, 0x43);
    vxt_register_timer(self, 0);  // interval 0 = fires every update
    return true;
}

static const char *pit_name(vxt_peripheral_t *self) {
    (void)self;
    return "PIT (Intel 8253)";
}

static bool pit_reset(vxt_peripheral_t *self) {
    vxt_pit_t *pit = (vxt_pit_t *)self;
    vxt_peripheral_zero_state(self, sizeof(*pit));
    return true;
}

static uint8_t pit_io_in(vxt_peripheral_t *self, uint16_t port) {
    vxt_pit_t *pit = (vxt_pit_t *)self;

    if (port == 0x43)
        return 0;  // mode register is write-only

    vxt_pit_channel_t *ch = &pit->channels[port & 3];
    bool flip = (ch->mode == PIT_MODE_LATCH_COUNT) ||
                (ch->mode == PIT_MODE_TOGGLE);

    if (ch->mode != PIT_MODE_LATCH_COUNT)
        ch->latch = ch->counter;

    uint8_t ret = 0;
    if ((ch->mode == PIT_MODE_LOW_BYTE) || (flip && !ch->toggle))
        ret = (uint8_t)(ch->latch & 0xFF);
    else if ((ch->mode == PIT_MODE_HIGH_BYTE) || (flip && ch->toggle))
        ret = (uint8_t)(ch->latch >> 8);

    if (flip)
        ch->toggle = !ch->toggle;

    return ret;
}

static void pit_io_out(vxt_peripheral_t *self, uint16_t port, uint8_t data) {
    vxt_pit_t *pit = (vxt_pit_t *)self;

    // Mode/Command register (port 0x43).
    if (port == 0x43) {
        int sel = (data >> 6) & 3;
        if (sel > 2) return;  // channel 3 doesn't exist on the 8253
        vxt_pit_channel_t *ch = &pit->channels[sel];
        ch->toggle = false;
        ch->mode = (data >> 4) & 3;
        // Extract operating mode from bits 3:1.  Modes 6 and 7 are aliases
        // for modes 2 and 3 respectively.
        ch->op_mode = (data >> 1) & 7;
        if (ch->op_mode == 6) ch->op_mode = 2;
        if (ch->op_mode == 7) ch->op_mode = 3;
        if (ch->mode == PIT_MODE_LATCH_COUNT)
            ch->latch = ch->counter;
        return;
    }

    // Data port: write counter reload value.
    vxt_pit_channel_t *ch = &pit->channels[port & 3];

    uint16_t value;

    if (ch->mode == PIT_MODE_LOW_BYTE) {
        value = (ch->chdata & 0xFF00) | (uint16_t)data;
        if (value == 0)
            value = 0xFFFF;
        ch->chdata = value;
        ch->counter = value;
        ch->enabled = true;
    } else if (ch->mode == PIT_MODE_HIGH_BYTE) {
        value = (ch->chdata & 0x00FF) | ((uint16_t)data << 8);
        if (value == 0)
            value = 0xFFFF;
        ch->chdata = value;
        ch->counter = value;
        ch->enabled = true;
    } else if (ch->mode == PIT_MODE_TOGGLE) {
        if (!ch->toggle) {
            ch->chdata = (ch->chdata & 0xFF00) | (uint16_t)data;
            ch->enabled = false;
        } else {
            value = (ch->chdata & 0x00FF) | ((uint16_t)data << 8);
            if (value == 0)
                value = 0xFFFF;
            ch->chdata = value;
            ch->counter = value;
            ch->enabled = true;
        }
        ch->toggle = !ch->toggle;
    }
}

static void pit_timer(vxt_peripheral_t *self, vxt_timer_id_t id,
                      unsigned int cycles) {
    (void)id;
    vxt_pit_t *pit = (vxt_pit_t *)self;

    // PIT tick interval in microseconds (compile-time constant).
    static const double interval = 1000000.0 / (double)VXT_PIT_FREQUENCY;

    // Convert CPU cycles to elapsed microseconds.
    unsigned int freq = vxt_bus_frequency();
    if (freq == 0)
        return;
    pit->ticker += (double)cycles * (1000000.0 / (double)freq);

    while (pit->ticker >= interval) {
        for (int i = 0; i < 3; i++) {
            vxt_pit_channel_t *ch = &pit->channels[i];
            if (!ch->enabled)
                continue;
            if (ch->counter == 0) {
                // Modes 2 (rate generator) and 3 (square wave) auto-reload
                // and continue counting.  All other modes are one-shot:
                // stop counting after terminal count.
                if (ch->op_mode == 2 || ch->op_mode == 3) {
                    ch->counter = ch->chdata;
                } else {
                    ch->enabled = false;
                }
                if (i == 0)
                    vxt_bus_interrupt(0);  // Channel 0 → IRQ0
            } else {
                ch->counter--;
            }
        }
        pit->ticker -= interval;
    }
}

// ── Public API ──────────────────────────────────────────────────────────

vxt_pit_t *vxt_pit_create(void) {
    vxt_pit_t *pit = (vxt_pit_t *)vxt_allocate_peripheral(sizeof(vxt_pit_t));
    pit->base = (vxt_peripheral_t){
        .class   = VXT_CLASS_PIT,
        .install = pit_install,
        .reset   = pit_reset,
        .name    = pit_name,
        .io_in   = pit_io_in,
        .io_out  = pit_io_out,
        .timer   = pit_timer,
    };
    return pit;
}

double vxt_pit_get_frequency(const vxt_pit_t *pit, int channel) {
    if (channel < 0 || channel > 2)
        return 0.0;
    double fd = (double)pit->channels[channel].chdata;
    if (fd == 0.0)
        fd = (double)0x10000;
    return (double)VXT_PIT_FREQUENCY / fd;
}
