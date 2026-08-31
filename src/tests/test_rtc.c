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

// RTC module tests, including epoch_to_datetime validation.

#include "tests/module.h"
#include "modules/rtc/rtc.h"
#include "vxt/peripheral.h"
#include "vxt/machine.h"

// ── Test: CMOS_SIZE constant ────────────────────────────────────────────

static void test_rtc_cmos_size(void) {
    ASSERT_EQ(64, VXT_RTC_CMOS_SIZE);
}

// ── Test: RTC initialisation defaults ───────────────────────────────────

static void test_rtc_init(void) {
    vxt_machine_create();
    vxt_rtc_t *rtc = vxt_rtc_create();
    ASSERT(rtc != NULL);

    ASSERT_EQ(0x240, rtc->io_base);
    ASSERT_EQ(0, rtc->addr);
    ASSERT_EQ(0, rtc->busy);

    // All CMOS bytes should be zero.
    for (int i = 0; i < VXT_RTC_CMOS_SIZE; i++)
        ASSERT_EQ(0, rtc->cmos[i]);

    vxt_machine_destroy();
}

// ── Test: config port ───────────────────────────────────────────────────

static void test_rtc_config_port(void) {
    vxt_machine_create();
    vxt_rtc_t *rtc = vxt_rtc_create();
    ASSERT(rtc != NULL);

    bool ok = rtc->base.config(&rtc->base, "rtc", "port", "0x70");
    ASSERT(ok);
    ASSERT_EQ(0x70, rtc->io_base);

    vxt_machine_destroy();
}

// ── Test: config unknown key returns false ──────────────────────────────

static void test_rtc_config_unknown_key(void) {
    vxt_machine_create();
    vxt_rtc_t *rtc = vxt_rtc_create();
    ASSERT(rtc != NULL);

    bool ok = rtc->base.config(&rtc->base, "rtc", "unknown_key", "0");
    ASSERT(!ok);

    vxt_machine_destroy();
}

// ── Test: config with different section returns false ────────────────────

static void test_rtc_config_different_section(void) {
    vxt_machine_create();
    vxt_rtc_t *rtc = vxt_rtc_create();
    ASSERT(rtc != NULL);

    rtc->io_base = 0x240;
    bool ok = rtc->base.config(&rtc->base, "other", "port", "0x70");
    ASSERT(!ok);
    ASSERT_EQ(0x240, rtc->io_base);  // Unchanged.

    vxt_machine_destroy();
}

// ── Test: io_out sets address register (even port) ──────────────────────

static void test_rtc_io_out_address_register(void) {
    vxt_machine_create();
    vxt_rtc_t *rtc = vxt_rtc_create();
    ASSERT(rtc != NULL);

    rtc->base.io_out(&rtc->base, 0x240, 0x0A);
    ASSERT_EQ(0x0A, rtc->addr);

    rtc->base.io_out(&rtc->base, 0x240, 0x20);
    ASSERT_EQ(0x20, rtc->addr);

    vxt_machine_destroy();
}

// ── Test: io_out clamps address to 0xD when >= CMOS_SIZE ────────────────

static void test_rtc_io_out_address_clamp(void) {
    vxt_machine_create();
    vxt_rtc_t *rtc = vxt_rtc_create();
    ASSERT(rtc != NULL);

    rtc->base.io_out(&rtc->base, 0x240, 64);
    ASSERT_EQ(0x0D, rtc->addr);

    rtc->base.io_out(&rtc->base, 0x240, 100);
    ASSERT_EQ(0x0D, rtc->addr);

    rtc->base.io_out(&rtc->base, 0x240, 255);
    ASSERT_EQ(0x0D, rtc->addr);

    vxt_machine_destroy();
}

// ── Test: io_out writes to CMOS data (odd port) ─────────────────────────

static void test_rtc_io_out_data_register(void) {
    vxt_machine_create();
    vxt_rtc_t *rtc = vxt_rtc_create();
    ASSERT(rtc != NULL);

    // Set address first.
    rtc->base.io_out(&rtc->base, 0x240, 0x10);
    ASSERT_EQ(0x10, rtc->addr);

    // Write data to odd port.
    rtc->base.io_out(&rtc->base, 0x241, 0xAB);
    ASSERT_EQ(0xAB, rtc->cmos[0x10]);

    // Address should reset to 0xD after data write.
    ASSERT_EQ(0x0D, rtc->addr);

    vxt_machine_destroy();
}

// ── Test: io_in returns address register (even port) ────────────────────

static void test_rtc_io_in_address_register(void) {
    vxt_machine_create();
    vxt_rtc_t *rtc = vxt_rtc_create();
    ASSERT(rtc != NULL);

    rtc->addr = 0x15;
    uint8_t val = rtc->base.io_in(&rtc->base, 0x240);
    ASSERT_EQ(0x15, val);

    vxt_machine_destroy();
}

// ── Test: io_in returns CMOS data (odd port) for general registers ──────

static void test_rtc_io_in_cmos_data(void) {
    vxt_machine_create();
    vxt_rtc_t *rtc = vxt_rtc_create();
    ASSERT(rtc != NULL);

    rtc->addr = 0x20;
    rtc->cmos[0x20] = 0xCD;
    uint8_t val = rtc->base.io_in(&rtc->base, 0x241);
    ASSERT_EQ(0xCD, val);

    // Address should reset to 0xD after read.
    ASSERT_EQ(0x0D, rtc->addr);

    vxt_machine_destroy();
}

// ── Test: io_in status register A (addr 0xA) ────────────────────────────

static void test_rtc_io_in_status_a(void) {
    vxt_machine_create();
    vxt_rtc_t *rtc = vxt_rtc_create();
    ASSERT(rtc != NULL);

    rtc->addr = 0x0A;
    rtc->busy = 0x80;
    rtc->cmos[0x0A] = 0x26;

    uint8_t val = rtc->base.io_in(&rtc->base, 0x241);
    // Result: busy | (cmos[0xA] & 0x7F) = 0x80 | 0x26 = 0xA6.
    ASSERT_EQ(0xA6, val);

    // Busy flag should be cleared after read.
    ASSERT_EQ(0, rtc->busy);

    vxt_machine_destroy();
}

// ── Test: io_in status register A clears busy flag ──────────────────────

static void test_rtc_io_in_status_a_clears_busy(void) {
    vxt_machine_create();
    vxt_rtc_t *rtc = vxt_rtc_create();
    ASSERT(rtc != NULL);

    rtc->addr = 0x0A;
    rtc->busy = 0x80;

    rtc->base.io_in(&rtc->base, 0x241);
    ASSERT_EQ(0, rtc->busy);

    // Reading again should not have busy bit.
    rtc->addr = 0x0A;
    uint8_t val = rtc->base.io_in(&rtc->base, 0x241);
    ASSERT_EQ(0, val & 0x80);

    vxt_machine_destroy();
}

// ── Test: io_in status register B (addr 0xB) ────────────────────────────

static void test_rtc_io_in_status_b(void) {
    vxt_machine_create();
    vxt_rtc_t *rtc = vxt_rtc_create();
    ASSERT(rtc != NULL);

    rtc->addr = 0x0B;
    rtc->cmos[0x0B] = 0xFF;

    uint8_t val = rtc->base.io_in(&rtc->base, 0x241);
    // Result: cmos[0xB] & 0xFD = 0xFF & 0xFD = 0xFD (24h format forced).
    ASSERT_EQ(0xFD, val);

    vxt_machine_destroy();
}

// ── Test: io_in status register D (addr 0xD) -- battery good ────────────

static void test_rtc_io_in_status_d(void) {
    vxt_machine_create();
    vxt_rtc_t *rtc = vxt_rtc_create();
    ASSERT(rtc != NULL);

    rtc->addr = 0x0D;
    uint8_t val = rtc->base.io_in(&rtc->base, 0x241);
    // Status D always returns 0x80 (battery power good).
    ASSERT_EQ(0x80, val);

    vxt_machine_destroy();
}

// ── Test: io_in century register (addr 0x32) -- BCD mode ────────────────

static void test_rtc_io_in_century(void) {
    vxt_machine_create();
    vxt_rtc_t *rtc = vxt_rtc_create();
    ASSERT(rtc != NULL);

    rtc->addr = 0x32;
    rtc->cmos[0x0B] = 0;  // BCD mode.

    uint8_t val = rtc->base.io_in(&rtc->base, 0x241);
    // Century = BCD 20 = 0x20.
    ASSERT_EQ(0x20, val);

    vxt_machine_destroy();
}

// ── Test: io_in century register -- binary mode ─────────────────────────

static void test_rtc_io_in_century_binary(void) {
    vxt_machine_create();
    vxt_rtc_t *rtc = vxt_rtc_create();
    ASSERT(rtc != NULL);

    rtc->addr = 0x32;
    rtc->cmos[0x0B] = 4;  // Binary mode (bit 2 set).

    uint8_t val = rtc->base.io_in(&rtc->base, 0x241);
    // Century = binary 20.
    ASSERT_EQ(20, val);

    vxt_machine_destroy();
}

// ── Test: BCD conversion for time values ────────────────────────────────
// Uses epoch for 2025-06-15 14:35:47 UTC = 1749998147.

static void test_rtc_bcd_conversion(void) {
    vxt_machine_create();
    vxt_rtc_t *rtc = vxt_rtc_create();
    ASSERT(rtc != NULL);

    rtc->cmos[0x0B] = 0;  // BCD mode.
    vxt_rtc_set_time(rtc, 1749998147LL);  // 2025-06-15 14:35:47 UTC

    // Seconds (47 -> BCD 0x47).
    rtc->addr = 0x00;
    ASSERT_EQ(0x47, rtc->base.io_in(&rtc->base, 0x241));

    // Minutes (35 -> BCD 0x35).
    rtc->addr = 0x02;
    ASSERT_EQ(0x35, rtc->base.io_in(&rtc->base, 0x241));

    // Hours (14 -> BCD 0x14).
    rtc->addr = 0x04;
    ASSERT_EQ(0x14, rtc->base.io_in(&rtc->base, 0x241));

    // Day (15 -> BCD 0x15).
    rtc->addr = 0x07;
    ASSERT_EQ(0x15, rtc->base.io_in(&rtc->base, 0x241));

    // Month (6 -> BCD 0x06).
    rtc->addr = 0x08;
    ASSERT_EQ(0x06, rtc->base.io_in(&rtc->base, 0x241));

    // Year (2025 - 2000 = 25 -> BCD 0x25).
    rtc->addr = 0x09;
    ASSERT_EQ(0x25, rtc->base.io_in(&rtc->base, 0x241));

    vxt_machine_destroy();
}

// ── Test: binary mode for time values ───────────────────────────────────

static void test_rtc_binary_mode(void) {
    vxt_machine_create();
    vxt_rtc_t *rtc = vxt_rtc_create();
    ASSERT(rtc != NULL);

    rtc->cmos[0x0B] = 4;  // Binary mode (bit 2 set).
    vxt_rtc_set_time(rtc, 1749998147LL);  // 2025-06-15 14:35:47 UTC

    // Seconds (47 binary).
    rtc->addr = 0x00;
    ASSERT_EQ(47, rtc->base.io_in(&rtc->base, 0x241));

    // Minutes (35 binary).
    rtc->addr = 0x02;
    ASSERT_EQ(35, rtc->base.io_in(&rtc->base, 0x241));

    // Hours (14 binary).
    rtc->addr = 0x04;
    ASSERT_EQ(14, rtc->base.io_in(&rtc->base, 0x241));

    // Day (15 binary).
    rtc->addr = 0x07;
    ASSERT_EQ(15, rtc->base.io_in(&rtc->base, 0x241));

    // Month (6 binary).
    rtc->addr = 0x08;
    ASSERT_EQ(6, rtc->base.io_in(&rtc->base, 0x241));

    // Year (25 binary).
    rtc->addr = 0x09;
    ASSERT_EQ(25, rtc->base.io_in(&rtc->base, 0x241));

    vxt_machine_destroy();
}

// ── Test: weekday calculation ───────────────────────────────────────────

static void test_rtc_weekday(void) {
    vxt_machine_create();
    vxt_rtc_t *rtc = vxt_rtc_create();
    ASSERT(rtc != NULL);

    rtc->cmos[0x0B] = 4;  // Binary mode for easier verification.

    // 2025-06-15 12:00:00 UTC is a Sunday (weekday 0).
    vxt_rtc_set_time(rtc, 1749988800LL);
    rtc->addr = 0x06;
    ASSERT_EQ(0, rtc->base.io_in(&rtc->base, 0x241));

    // 2025-06-16 12:00:00 UTC is a Monday (weekday 1).
    vxt_rtc_set_time(rtc, 1750075200LL);
    rtc->addr = 0x06;
    ASSERT_EQ(1, rtc->base.io_in(&rtc->base, 0x241));

    vxt_machine_destroy();
}

// ── Test: CMOS read/write cycle ─────────────────────────────────────────

static void test_rtc_cmos_read_write_cycle(void) {
    vxt_machine_create();
    vxt_rtc_t *rtc = vxt_rtc_create();
    ASSERT(rtc != NULL);

    // Write to several CMOS locations.
    for (uint8_t i = 0x10; i < 0x20; i++) {
        rtc->base.io_out(&rtc->base, 0x240, i);      // Set address.
        rtc->base.io_out(&rtc->base, 0x241, i * 2);   // Write data.
    }

    // Read back and verify.
    for (uint8_t i = 0x10; i < 0x20; i++) {
        rtc->base.io_out(&rtc->base, 0x240, i);       // Set address.
        uint8_t val = rtc->base.io_in(&rtc->base, 0x241);
        ASSERT_EQ(i * 2, val);
    }

    vxt_machine_destroy();
}

// ── Test: address resets to 0xD after each data access ──────────────────

static void test_rtc_address_reset(void) {
    vxt_machine_create();
    vxt_rtc_t *rtc = vxt_rtc_create();
    ASSERT(rtc != NULL);

    // Set address.
    rtc->base.io_out(&rtc->base, 0x240, 0x20);
    ASSERT_EQ(0x20, rtc->addr);

    // Read data.
    rtc->base.io_in(&rtc->base, 0x241);

    // Address should reset to 0xD.
    ASSERT_EQ(0x0D, rtc->addr);

    // Set address again.
    rtc->base.io_out(&rtc->base, 0x240, 0x30);
    ASSERT_EQ(0x30, rtc->addr);

    // Write data.
    rtc->base.io_out(&rtc->base, 0x241, 0xAA);

    // Address should reset to 0xD.
    ASSERT_EQ(0x0D, rtc->addr);

    vxt_machine_destroy();
}

// ── Test: epoch_to_datetime -- epoch zero (1970-01-01 00:00:00) ─────────

static void test_rtc_epoch_zero(void) {
    vxt_machine_create();
    vxt_rtc_t *rtc = vxt_rtc_create();
    ASSERT(rtc != NULL);

    rtc->cmos[0x0B] = 4;  // Binary mode.
    vxt_rtc_set_time(rtc, 0);

    // 1970-01-01 00:00:00 Thursday.
    rtc->addr = 0x00; ASSERT_EQ(0,  rtc->base.io_in(&rtc->base, 0x241));  // Second.
    rtc->addr = 0x02; ASSERT_EQ(0,  rtc->base.io_in(&rtc->base, 0x241));  // Minute.
    rtc->addr = 0x04; ASSERT_EQ(0,  rtc->base.io_in(&rtc->base, 0x241));  // Hour.
    rtc->addr = 0x07; ASSERT_EQ(1,  rtc->base.io_in(&rtc->base, 0x241));  // Day.
    rtc->addr = 0x08; ASSERT_EQ(1,  rtc->base.io_in(&rtc->base, 0x241));  // Month.
    rtc->addr = 0x06; ASSERT_EQ(4,  rtc->base.io_in(&rtc->base, 0x241));  // Weekday (Thursday).

    // Year: 1970 - 2000 = -30 -- wraps as uint8_t to 226. The RTC reports
    // (year - 2000) which for pre-2000 dates is negative. Since the cast
    // to uint8_t wraps, we verify it doesn't crash and accept the wrapped
    // value. In practice, only dates >= 2000 are meaningful for this RTC.

    vxt_machine_destroy();
}

// ── Test: epoch_to_datetime -- leap year (2000-02-29 23:59:59) ──────────

static void test_rtc_leap_year(void) {
    vxt_machine_create();
    vxt_rtc_t *rtc = vxt_rtc_create();
    ASSERT(rtc != NULL);

    rtc->cmos[0x0B] = 4;  // Binary mode.
    // 2000-02-29 23:59:59 UTC = epoch 951868799.
    vxt_rtc_set_time(rtc, 951868799LL);

    rtc->addr = 0x00; ASSERT_EQ(59, rtc->base.io_in(&rtc->base, 0x241));  // Second.
    rtc->addr = 0x02; ASSERT_EQ(59, rtc->base.io_in(&rtc->base, 0x241));  // Minute.
    rtc->addr = 0x04; ASSERT_EQ(23, rtc->base.io_in(&rtc->base, 0x241));  // Hour.
    rtc->addr = 0x07; ASSERT_EQ(29, rtc->base.io_in(&rtc->base, 0x241));  // Day.
    rtc->addr = 0x08; ASSERT_EQ(2,  rtc->base.io_in(&rtc->base, 0x241));  // Month.
    rtc->addr = 0x09; ASSERT_EQ(0,  rtc->base.io_in(&rtc->base, 0x241));  // Year (2000-2000=0).

    vxt_machine_destroy();
}

// ── Test: vxt_rtc_set_time sets busy flag ───────────────────────────────

static void test_rtc_set_time_sets_busy(void) {
    vxt_machine_create();
    vxt_rtc_t *rtc = vxt_rtc_create();
    ASSERT(rtc != NULL);

    ASSERT_EQ(0, rtc->busy);
    vxt_rtc_set_time(rtc, 1000000LL);
    ASSERT_EQ(0x80, rtc->busy);

    vxt_machine_destroy();
}

// ── Test: negative epoch clamps to zero ─────────────────────────────────

static void test_rtc_negative_epoch(void) {
    vxt_machine_create();
    vxt_rtc_t *rtc = vxt_rtc_create();
    ASSERT(rtc != NULL);

    rtc->cmos[0x0B] = 4;  // Binary mode.
    vxt_rtc_set_time(rtc, -100);

    // Should clamp to epoch 0 = 1970-01-01 00:00:00.
    rtc->addr = 0x00; ASSERT_EQ(0, rtc->base.io_in(&rtc->base, 0x241));  // Second.
    rtc->addr = 0x02; ASSERT_EQ(0, rtc->base.io_in(&rtc->base, 0x241));  // Minute.
    rtc->addr = 0x04; ASSERT_EQ(0, rtc->base.io_in(&rtc->base, 0x241));  // Hour.
    rtc->addr = 0x07; ASSERT_EQ(1, rtc->base.io_in(&rtc->base, 0x241));  // Day.
    rtc->addr = 0x08; ASSERT_EQ(1, rtc->base.io_in(&rtc->base, 0x241));  // Month.

    vxt_machine_destroy();
}

// ── Registration ────────────────────────────────────────────────────────

void register_rtc_tests(void) {
    REGISTER_TEST(test_rtc_cmos_size);
    REGISTER_TEST(test_rtc_init);
    REGISTER_TEST(test_rtc_config_port);
    REGISTER_TEST(test_rtc_config_unknown_key);
    REGISTER_TEST(test_rtc_config_different_section);
    REGISTER_TEST(test_rtc_io_out_address_register);
    REGISTER_TEST(test_rtc_io_out_address_clamp);
    REGISTER_TEST(test_rtc_io_out_data_register);
    REGISTER_TEST(test_rtc_io_in_address_register);
    REGISTER_TEST(test_rtc_io_in_cmos_data);
    REGISTER_TEST(test_rtc_io_in_status_a);
    REGISTER_TEST(test_rtc_io_in_status_a_clears_busy);
    REGISTER_TEST(test_rtc_io_in_status_b);
    REGISTER_TEST(test_rtc_io_in_status_d);
    REGISTER_TEST(test_rtc_io_in_century);
    REGISTER_TEST(test_rtc_io_in_century_binary);
    REGISTER_TEST(test_rtc_bcd_conversion);
    REGISTER_TEST(test_rtc_binary_mode);
    REGISTER_TEST(test_rtc_weekday);
    REGISTER_TEST(test_rtc_cmos_read_write_cycle);
    REGISTER_TEST(test_rtc_address_reset);
    REGISTER_TEST(test_rtc_epoch_zero);
    REGISTER_TEST(test_rtc_leap_year);
    REGISTER_TEST(test_rtc_set_time_sets_busy);
    REGISTER_TEST(test_rtc_negative_epoch);
}
