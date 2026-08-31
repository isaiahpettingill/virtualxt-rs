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

// Intel 8253 PIT (Programmable Interval Timer) tests.

#include "tests/module.h"
#include "vxt/machine.h"
#include "modules/chipset/pit.h"
#include "modules/chipset/pic.h"

// ── Helpers ─────────────────────────────────────────────────────────────

// Set up a PIT + PIC on the bus (PIC needed for IRQ0 routing).
static void setup_pit_and_pic(vxt_pit_t **pit, vxt_pic_t **pic) {
    vxt_machine_create();

    *pic = vxt_pic_create();
    vxt_register_peripheral(&(*pic)->base, NULL);

    *pit = vxt_pit_create();
    vxt_register_peripheral(&(*pit)->base, NULL);

    vxt_peripheral_install_all();

    pic_init_xt(&(*pic)->base, true);
}

// ── Tests ───────────────────────────────────────────────────────────────

static void test_pit_create(void) {
    vxt_pit_t *pit = vxt_pit_create();

    ASSERT_EQ(VXT_CLASS_PIT, pit->base.class);
    ASSERT(pit->base.io_in != NULL);
    ASSERT(pit->base.io_out != NULL);
    ASSERT(pit->base.timer != NULL);

    // All channels should be zeroed.
    for (int i = 0; i < 3; i++) {
        ASSERT(!pit->channels[i].enabled);
        ASSERT_EQ(0, pit->channels[i].counter);
        ASSERT_EQ(0, pit->channels[i].chdata);
    }
}

static void test_pit_mode_register(void) {
    // Write mode/command register (port 0x43).
    vxt_pit_t *pit;
    vxt_pic_t *pic;
    setup_pit_and_pic(&pit, &pic);

    // Set channel 0, access mode = toggle (low then high), mode 0.
    // Control word: channel=00, access=11, mode=000, BCD=0 → 0x30.
    pit->base.io_out(&pit->base, 0x43, 0x30);
    ASSERT_EQ(PIT_MODE_TOGGLE, pit->channels[0].mode);
    ASSERT_EQ(0, pit->channels[0].op_mode);  // mode 0
    ASSERT(!pit->channels[0].toggle);

    // Set channel 2, access mode = low byte only, mode 2.
    // Control word: channel=10, access=01, mode=010, BCD=0 → 0x94.
    pit->base.io_out(&pit->base, 0x43, 0x94);
    ASSERT_EQ(PIT_MODE_LOW_BYTE, pit->channels[2].mode);
    ASSERT_EQ(2, pit->channels[2].op_mode);  // mode 2

    vxt_machine_destroy();
}

static void test_pit_counter_write_toggle(void) {
    vxt_pit_t *pit;
    vxt_pic_t *pic;
    setup_pit_and_pic(&pit, &pic);

    // Set channel 0 to toggle (lo/hi) mode.
    pit->base.io_out(&pit->base, 0x43, 0x30);

    // Write low byte then high byte.
    pit->base.io_out(&pit->base, 0x40, 0x00);  // low byte
    ASSERT(!pit->channels[0].enabled);         // not enabled until high written

    pit->base.io_out(&pit->base, 0x40, 0x04);  // high byte → 0x0400
    ASSERT(pit->channels[0].enabled);
    ASSERT_EQ(0x0400, pit->channels[0].chdata);

    vxt_machine_destroy();
}

static void test_pit_counter_write_low_only(void) {
    vxt_pit_t *pit;
    vxt_pic_t *pic;
    setup_pit_and_pic(&pit, &pic);

    // Set channel 1 to low-byte-only mode.
    // Control word: channel=01, access=01, mode=000, BCD=0 → 0x50.
    pit->base.io_out(&pit->base, 0x43, 0x50);
    ASSERT_EQ(PIT_MODE_LOW_BYTE, pit->channels[1].mode);

    // Write low byte → channel becomes enabled immediately.
    pit->base.io_out(&pit->base, 0x41, 0xAB);
    ASSERT(pit->channels[1].enabled);
    ASSERT_EQ(0x00AB, pit->channels[1].chdata & 0x00FF);

    vxt_machine_destroy();
}

static void test_pit_counter_write_high_only(void) {
    vxt_pit_t *pit;
    vxt_pic_t *pic;
    setup_pit_and_pic(&pit, &pic);

    // Set channel 2 to high-byte-only mode.
    // Control word: channel=10, access=10, mode=000, BCD=0 → 0xA0.
    pit->base.io_out(&pit->base, 0x43, 0xA0);
    ASSERT_EQ(PIT_MODE_HIGH_BYTE, pit->channels[2].mode);

    // Write high byte → channel becomes enabled, value = 0x1200.
    pit->base.io_out(&pit->base, 0x42, 0x12);
    ASSERT(pit->channels[2].enabled);
    ASSERT_EQ(0x1200, pit->channels[2].chdata);

    vxt_machine_destroy();
}

static void test_pit_latch_command(void) {
    vxt_pit_t *pit;
    vxt_pic_t *pic;
    setup_pit_and_pic(&pit, &pic);

    // Set channel 0 to toggle mode and write a reload value.
    pit->base.io_out(&pit->base, 0x43, 0x30);
    pit->base.io_out(&pit->base, 0x40, 0x00);
    pit->base.io_out(&pit->base, 0x40, 0x10);  // chdata = 0x1000

    // Set counter to a known value for testing latch.
    pit->channels[0].counter = 0xABCD;

    // Latch command: channel=00, access=00, mode=000, BCD=0 → 0x00.
    pit->base.io_out(&pit->base, 0x43, 0x00);
    ASSERT_EQ(PIT_MODE_LATCH_COUNT, pit->channels[0].mode);
    ASSERT_EQ(0xABCD, pit->channels[0].latch);

    // Read latched value (low then high).
    uint8_t lo = pit->base.io_in(&pit->base, 0x40);
    uint8_t hi = pit->base.io_in(&pit->base, 0x40);
    ASSERT_EQ(0xCD, lo);
    ASSERT_EQ(0xAB, hi);

    vxt_machine_destroy();
}

static void test_pit_read_counter(void) {
    vxt_pit_t *pit;
    vxt_pic_t *pic;
    setup_pit_and_pic(&pit, &pic);

    // Set channel 0 toggle mode.
    pit->base.io_out(&pit->base, 0x43, 0x30);
    pit->base.io_out(&pit->base, 0x40, 0x00);
    pit->base.io_out(&pit->base, 0x40, 0x10);

    // Manually set counter.
    pit->channels[0].counter = 0x1234;

    // Read in toggle mode: first read = low, second = high.
    uint8_t lo = pit->base.io_in(&pit->base, 0x40);
    uint8_t hi = pit->base.io_in(&pit->base, 0x40);
    ASSERT_EQ(0x34, lo);
    ASSERT_EQ(0x12, hi);

    vxt_machine_destroy();
}

static void test_pit_mode_register_write_only(void) {
    vxt_pit_t *pit;
    vxt_pic_t *pic;
    setup_pit_and_pic(&pit, &pic);

    // Port 0x43 is write-only; reading returns 0.
    uint8_t val = pit->base.io_in(&pit->base, 0x43);
    ASSERT_EQ(0, val);

    vxt_machine_destroy();
}

static void test_pit_frequency(void) {
    vxt_pit_t *pit = vxt_pit_create();

    // Set channel 0 reload value to 1000.
    pit->channels[0].chdata = 1000;

    double freq = vxt_pit_get_frequency(pit, 0);
    double expected = (double)VXT_PIT_FREQUENCY / 1000.0;

    // Allow small floating point tolerance.
    ASSERT(freq > expected - 1.0 && freq < expected + 1.0);

    // Reload value 0 means 0x10000.
    pit->channels[1].chdata = 0;
    freq = vxt_pit_get_frequency(pit, 1);
    expected = (double)VXT_PIT_FREQUENCY / 65536.0;
    ASSERT(freq > expected - 1.0 && freq < expected + 1.0);

    // Invalid channel returns 0.
    ASSERT_EQ(0, (int)vxt_pit_get_frequency(pit, 3));
    ASSERT_EQ(0, (int)vxt_pit_get_frequency(pit, -1));
}

static void test_pit_zero_reload_becomes_ffff(void) {
    vxt_pit_t *pit;
    vxt_pic_t *pic;
    setup_pit_and_pic(&pit, &pic);

    // Set channel 0, toggle mode.
    pit->base.io_out(&pit->base, 0x43, 0x30);

    // Write reload value 0x0000 → should become 0xFFFF.
    pit->base.io_out(&pit->base, 0x40, 0x00);
    pit->base.io_out(&pit->base, 0x40, 0x00);
    ASSERT_EQ(0xFFFF, pit->channels[0].chdata);

    vxt_machine_destroy();
}

static void test_pit_mode0_oneshot(void) {
    vxt_pit_t *pit;
    vxt_pic_t *pic;
    setup_pit_and_pic(&pit, &pic);

    // Set channel 0 to mode 0 (interrupt on terminal count), LSBMSB.
    pit->base.io_out(&pit->base, 0x43, 0x30);
    pit->base.io_out(&pit->base, 0x40, 0x05);  // LSB = 5
    pit->base.io_out(&pit->base, 0x40, 0x00);  // MSB = 0 → count = 5

    // Manually set counter to a small value and tick until terminal count.
    pit->channels[0].counter = 2;
    pit->base.timer(&pit->base, 0, 100000);  // enough cycles to decrement

    ASSERT(!pit->channels[0].enabled);  // mode 0 stops after TC

    vxt_machine_destroy();
}

static void test_pit_programming_loads_counter(void) {
    vxt_pit_t *pit;
    vxt_pic_t *pic;
    setup_pit_and_pic(&pit, &pic);

    pit->base.io_out(&pit->base, 0x43, 0x30);
    pit->channels[0].counter = 0x1234;

    pit->base.io_out(&pit->base, 0x40, 0x78);
    ASSERT_EQ(0x1234, pit->channels[0].counter);
    ASSERT(!pit->channels[0].enabled);

    pit->base.io_out(&pit->base, 0x40, 0x56);
    ASSERT(pit->channels[0].enabled);
    ASSERT_EQ(0x5678, pit->channels[0].chdata);
    ASSERT_EQ(0x5678, pit->channels[0].counter);

    vxt_machine_destroy();
}

static void test_pit_mode3_autoreload(void) {
    vxt_pit_t *pit;
    vxt_pic_t *pic;
    setup_pit_and_pic(&pit, &pic);

    // Set channel 0 to mode 3 (square wave), LSBMSB.
    // Control word: channel=00, access=11, mode=011, BCD=0 → 0x36.
    pit->base.io_out(&pit->base, 0x43, 0x36);
    pit->base.io_out(&pit->base, 0x40, 0x05);  // LSB = 5
    pit->base.io_out(&pit->base, 0x40, 0x00);  // MSB = 0 → count = 5

    // Manually set counter to a small value and tick until terminal count.
    pit->channels[0].counter = 2;
    pit->base.timer(&pit->base, 0, 100000);  // enough cycles to decrement

    ASSERT(pit->channels[0].enabled);   // mode 3 stays enabled
    ASSERT_EQ(0x05, pit->channels[0].counter);  // reloaded from chdata

    vxt_machine_destroy();
}

static void test_pit_reset(void) {
    vxt_pit_t *pit;
    vxt_pic_t *pic;
    setup_pit_and_pic(&pit, &pic);

    // Configure channel and set some state.
    pit->base.io_out(&pit->base, 0x43, 0x30);
    pit->base.io_out(&pit->base, 0x40, 0xFF);
    pit->base.io_out(&pit->base, 0x40, 0x01);

    pit->base.reset(&pit->base);

    // After reset, all channels should be zeroed.
    for (int i = 0; i < 3; i++) {
        ASSERT(!pit->channels[i].enabled);
        ASSERT_EQ(0, pit->channels[i].counter);
        ASSERT_EQ(0, pit->channels[i].chdata);
    }

    vxt_machine_destroy();
}

// ── Registration ────────────────────────────────────────────────────────

void register_pit_tests(void) {
    REGISTER_TEST(test_pit_create);
    REGISTER_TEST(test_pit_mode_register);
    REGISTER_TEST(test_pit_counter_write_toggle);
    REGISTER_TEST(test_pit_counter_write_low_only);
    REGISTER_TEST(test_pit_counter_write_high_only);
    REGISTER_TEST(test_pit_latch_command);
    REGISTER_TEST(test_pit_read_counter);
    REGISTER_TEST(test_pit_mode_register_write_only);
    REGISTER_TEST(test_pit_frequency);
    REGISTER_TEST(test_pit_zero_reload_becomes_ffff);
    REGISTER_TEST(test_pit_mode0_oneshot);
    REGISTER_TEST(test_pit_programming_loads_counter);
    REGISTER_TEST(test_pit_mode3_autoreload);
    REGISTER_TEST(test_pit_reset);
}
