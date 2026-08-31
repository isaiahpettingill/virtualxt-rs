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

// ── IBM Game Control Adapter (Game Port) ────────────────────────────────
//
// Models the IBM Game Port at I/O port 0x201.
//
// The game port reads two analog joysticks (4 axes) and 4 buttons.
// Axes are read via a one-shot RC timing mechanism:
//
//   1. Software writes to port 0x201 to trigger all four one-shot timers.
//   2. Each timer charges a capacitor through the joystick's potentiometer.
//   3. Software polls port 0x201 repeatedly; axis bits (0-3) read HIGH
//      while the corresponding capacitor is still charging, then go LOW.
//   4. The charge time encodes the stick position:
//        Time(us) = 24.2 + 0.011 * R
//      where R is the resistance in Ohms (0 to 100K for full range).
//
// Buttons (bits 4-7) are active-low: 0 = pressed, 1 = released.
//
// References:
//   - IBM PC Technical Reference, Game Control Adapter section
//   - MartyPC: crates/marty_core/src/devices/game_port.rs

#include "modules/modules.h"
#include "modules/joystick/joystick.h"
#include "vxt/frontend.h"

// ── Helpers ─────────────────────────────────────────────────────────────

// Map a normalized position [-1.0, +1.0] to resistance [0, 100K Ohm].
static double pos_to_ohms(double pos) {
    return ((pos + 1.0) / 2.0) * JOYSTICK_POT_OHMS;
}

// Compute the charge time in microseconds for a given axis position.
static double charge_time_us(double pos) {
    return JOYSTICK_BASE_CHARGE_US + JOYSTICK_CHARGE_FACTOR * pos_to_ohms(pos);
}

// Advance a single axis timer by `us` microseconds.
static void tick_axis(vxt_joystick_axis_t *axis, double us) {
    if (!axis->timing)
        return;

    axis->elapsed += us;
    if (axis->elapsed >= charge_time_us(axis->pos))
        axis->timing = false;  // Capacitor charged -- bit flips.
}

// Reset all four one-shot timers (triggered by a write to port 0x201).
static void reset_oneshots(vxt_joystick_t *js) {
    for (int i = 0; i < 2; i++) {
        js->sticks[i].x.timing  = true;
        js->sticks[i].x.elapsed = 0.0;
        js->sticks[i].y.timing  = true;
        js->sticks[i].y.elapsed = 0.0;
    }
}

// ── Peripheral vtable callbacks ─────────────────────────────────────────

static bool joystick_install(vxt_peripheral_t *self) {
    vxt_joystick_t *js = (vxt_joystick_t *)self;

    vxt_register_io_range(self, JOYSTICK_PORT, JOYSTICK_PORT);

    // Timer with interval 0 fires every CPU update -- used to advance the
    // RC charge timers with sub-instruction accuracy.
    js->tick_timer = vxt_register_timer(self, 0);

    // ~60 Hz timer polls the host input state.
    js->poll_timer = vxt_register_timer(self, JOYSTICK_POLL_INTERVAL_US);

    return true;
}

static bool joystick_reset(vxt_peripheral_t *self) {
    vxt_joystick_t *js = (vxt_joystick_t *)self;

    // Preserve timers across reset.
    vxt_timer_id_t   saved_tick     = js->tick_timer;
    vxt_timer_id_t   saved_poll     = js->poll_timer;

    vxt_peripheral_zero_state(self, sizeof(*js));

    js->tick_timer  = saved_tick;
    js->poll_timer  = saved_poll;

    return true;
}

static const char *joystick_name(vxt_peripheral_t *self) {
    (void)self;
    return "Gameport Joystick(s)";
}

// ── I/O read: port 0x201 ────────────────────────────────────────────────
//
// Bit layout (from IBM Game Control Adapter / NE558 one-shot):
//   Bit 0: Stick 1, X axis  -- 1 while timing (charging), 0 when done
//   Bit 1: Stick 1, Y axis
//   Bit 2: Stick 2, X axis
//   Bit 3: Stick 2, Y axis
//   Bit 4: Button 1 (stick 0)  -- 0 = pressed, 1 = released (pull-up)
//   Bit 5: Button 2 (stick 0)
//   Bit 6: Button 3 (stick 1)
//   Bit 7: Button 4 (stick 1)
//
// Axis bits are active-HIGH (NE558 output HIGH during timing, LOW idle).
// Button bits are active-LOW (pulled HIGH through resistor, grounded when
// pressed).  Idle state with no joystick: 0xF0.  Open bus (no card): 0xFF.
// The BIOS detects the card by checking != 0xFF.

static uint8_t joystick_io_in(vxt_peripheral_t *self, uint16_t port) {
    (void)port;
    vxt_joystick_t *js = (vxt_joystick_t *)self;

    uint8_t data = 0;

    // Axis bits: active-HIGH (1 while one-shot is timing, 0 when idle).
    if (js->sticks[0].x.timing) data |= 0x01;
    if (js->sticks[0].y.timing) data |= 0x02;
    if (js->sticks[1].x.timing) data |= 0x04;
    if (js->sticks[1].y.timing) data |= 0x08;

    // Button bits: active-LOW (1 when released, 0 when pressed).
    if (!js->buttons[0]) data |= 0x10;
    if (!js->buttons[1]) data |= 0x20;
    if (!js->buttons[2]) data |= 0x40;
    if (!js->buttons[3]) data |= 0x80;

    return data;
}

// ── I/O write: port 0x201 ───────────────────────────────────────────────
//
// Any write to the game port resets all four one-shot timers.

static void joystick_io_out(vxt_peripheral_t *self, uint16_t port,
                             uint8_t data) {
    (void)port;
    (void)data;
    reset_oneshots((vxt_joystick_t *)self);
}

// ── Timer callback ──────────────────────────────────────────────────────

static void joystick_timer(vxt_peripheral_t *self, vxt_timer_id_t id,
                            unsigned int cycles) {
    vxt_joystick_t *js = (vxt_joystick_t *)self;

    if (id == js->tick_timer) {
        // Advance RC timers.
        // Convert CPU cycles to microseconds.
        unsigned int freq = vxt_bus_frequency();
        if (freq == 0)
            return;
        double us = (double)cycles / ((double)freq / 1000000.0);

        tick_axis(&js->sticks[0].x, us);
        tick_axis(&js->sticks[0].y, us);
        tick_axis(&js->sticks[1].x, us);
        tick_axis(&js->sticks[1].y, us);
    }
    else if (id == js->poll_timer) {
        // Poll host input state via the configured callback.
        vxt_input_state_fn input_cb = vxt_get_input_state_callback();
        if (!input_cb)
            return;

        // Libretro analog device constants.
        // RETRO_DEVICE_ANALOG = 5
        // RETRO_DEVICE_INDEX_ANALOG_LEFT = 0
        // RETRO_DEVICE_ID_ANALOG_X = 0, Y = 1
        // RETRO_DEVICE_JOYPAD = 1
        // RETRO_DEVICE_ID_JOYPAD_A = 8, B = 0

        for (unsigned i = 0; i < 2; i++) {
            // Read analog stick axes.
            // The host callback returns a signed 16-bit axis value; normalize
            // it to [-1.0, +1.0].
            int16_t raw_x = input_cb(i, 5, 0, 0);
            int16_t raw_y = input_cb(i, 5, 0, 1);

            js->sticks[i].x.pos = (double)raw_x / 32767.0;
            js->sticks[i].y.pos = (double)raw_y / 32767.0;

            // Clamp to [-1.0, +1.0].
            if (js->sticks[i].x.pos < -1.0) js->sticks[i].x.pos = -1.0;
            if (js->sticks[i].x.pos >  1.0) js->sticks[i].x.pos =  1.0;
            if (js->sticks[i].y.pos < -1.0) js->sticks[i].y.pos = -1.0;
            if (js->sticks[i].y.pos >  1.0) js->sticks[i].y.pos =  1.0;

            // Read buttons.
            // Two-joystick / two-button layout:
            //   Stick 0: buttons 0 (A) and 1 (B)
            //   Stick 1: buttons 2 (A) and 3 (B)
            js->buttons[i * 2]     = input_cb(i, 1, 0, 8) != 0; // A
            js->buttons[i * 2 + 1] = input_cb(i, 1, 0, 0) != 0; // B
        }
    }
}

// ── Constructor ─────────────────────────────────────────────────────────

vxt_joystick_t *vxt_joystick_create(void) {
    vxt_joystick_t *js =
        (vxt_joystick_t *)vxt_allocate_peripheral(sizeof(vxt_joystick_t));

    js->base = (vxt_peripheral_t){
        .class   = VXT_CLASS_GENERIC,
        .install = joystick_install,
        .reset   = joystick_reset,
        .name    = joystick_name,
        .io_in   = joystick_io_in,
        .io_out  = joystick_io_out,
        .timer   = joystick_timer,
    };

    return js;
}

VXT_MODULE(joystick) {
    vxt_joystick_t *js = vxt_joystick_create();
    vxt_register_peripheral(&js->base, inst_name);
    return true;
}

