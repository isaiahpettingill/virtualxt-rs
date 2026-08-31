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

#ifndef VXT_PIT_H
#define VXT_PIT_H

#include "vxt/peripheral.h"

// PIT frequency: main oscillator / 12 (~1.193182 MHz).
#define VXT_PIT_FREQUENCY (VXT_MAIN_OSCILLATOR / 12)

// Channel access mode.
enum {
    PIT_MODE_LATCH_COUNT = 0,
    PIT_MODE_LOW_BYTE    = 1,
    PIT_MODE_HIGH_BYTE   = 2,
    PIT_MODE_TOGGLE      = 3,
};

typedef struct {
    bool     enabled;
    bool     toggle;
    uint16_t counter;
    uint16_t latch;
    uint16_t chdata;
    uint8_t  mode;     // PIT_MODE_* (RW access mode)
    uint8_t  op_mode;  // 8253 operating mode (0-5)
} vxt_pit_channel_t;

// PIT peripheral: Intel 8253 Programmable Interval Timer.
// Three counter channels, I/O ports 0x40-0x43.
// Channel 0 generates IRQ0 on terminal count.

typedef struct {
    vxt_peripheral_t  base;        // must be at offset 0
    vxt_pit_channel_t channels[3]; // channels 0-2 (8253 has no channel 3)
    double            ticker;      // sub-tick accumulator (microseconds)
} vxt_pit_t;

// Allocate and initialize a PIT peripheral.
vxt_pit_t *vxt_pit_create(void);

// Return the output frequency (Hz) of a PIT channel (0-2).
// Returns 0 for invalid channels.
double vxt_pit_get_frequency(const vxt_pit_t *pit, int channel);

#endif // VXT_PIT_H
