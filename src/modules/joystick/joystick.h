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

#ifndef VXT_JOYSTICK_H
#define VXT_JOYSTICK_H

#include "vxt/peripheral.h"

// ── Constants ───────────────────────────────────────────────────────────

// I/O port for the IBM Game Control Adapter.
#define JOYSTICK_PORT  0x201

// Polling interval: ~60 Hz (reads host input state).
#define JOYSTICK_POLL_INTERVAL_US  16667  // 1000000 / 60

// Potentiometer range: 0-100K Ohm.
#define JOYSTICK_POT_OHMS  100000.0

// IBM Game Port RC charge formula: Time(us) = 24.2 + 0.011 * R(Ohm).
// MartyPC uses 25.2 as the base; the IBM tech reference says 24.2.
// We use 24.2 to match the IBM specification.
#define JOYSTICK_BASE_CHARGE_US  24.2
#define JOYSTICK_CHARGE_FACTOR   0.011

// ── Axis state (one-shot RC timer model) ────────────────────────────────

typedef struct vxt_joystick_axis {
    double pos;       // Normalized position: -1.0 (min) to +1.0 (max).
    double elapsed;   // Microseconds elapsed since last oneshot trigger.
    bool   timing;    // True while the RC capacitor is still charging.
} vxt_joystick_axis_t;

// ── Stick state ─────────────────────────────────────────────────────────

typedef struct vxt_joystick_stick {
    vxt_joystick_axis_t x;
    vxt_joystick_axis_t y;
} vxt_joystick_stick_t;

// ── Joystick peripheral ─────────────────────────────────────────────────

typedef struct vxt_joystick {
    vxt_peripheral_t      base;

    vxt_joystick_stick_t  sticks[2];
    bool                  buttons[4];  // B1, B2 (stick 0), B3, B4 (stick 1).

    vxt_timer_id_t        tick_timer;  // Per-instruction timer (interval 0).
    vxt_timer_id_t        poll_timer;  // ~60 Hz input poll timer.
} vxt_joystick_t;

// ── Public API ──────────────────────────────────────────────────────────

vxt_joystick_t *vxt_joystick_create(void);

#endif // VXT_JOYSTICK_H
