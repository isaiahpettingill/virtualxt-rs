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
#include "modules/rtc/rtc.h"
#include "utils/utils.h"

// ── Epoch-to-datetime conversion ────────────────────────────────────────
//
// Pure arithmetic conversion from Unix epoch seconds to calendar date/time.
// No libc required. Handles leap years correctly for years 1970-2099+.

static bool is_leap_year(int y) {
    return (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0);
}

static int days_in_month(int y, int m) {
    static const int table[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (m == 2 && is_leap_year(y)) return 29;
    return table[m - 1];
}

// Decompose epoch seconds into calendar fields.
// Stores results in the provided output pointers.
static void epoch_to_datetime(int64_t epoch,
                              int *year, int *month, int *day,
                              int *hour, int *minute, int *second,
                              int *weekday) {
    // Handle negative epochs by clamping to zero.
    if (epoch < 0) epoch = 0;

    int64_t rem = epoch;

    *second = (int)(rem % 60); rem /= 60;
    *minute = (int)(rem % 60); rem /= 60;
    *hour   = (int)(rem % 24); rem /= 24;

    // rem is now days since 1970-01-01 (a Thursday).
    // 1970-01-01 is weekday 4 (Thursday), where 0=Sunday.
    *weekday = (int)((rem + 4) % 7);

    int y = 1970;
    for (;;) {
        int days_in_year = is_leap_year(y) ? 366 : 365;
        if (rem < days_in_year) break;
        rem -= days_in_year;
        y++;
    }
    *year = y;

    int m = 1;
    for (;;) {
        int dim = days_in_month(y, m);
        if (rem < dim) break;
        rem -= dim;
        m++;
    }
    *month = m;
    *day   = (int)rem + 1;
}

// ── BCD encoding ────────────────────────────────────────────────────────

static uint8_t to_bcd(const vxt_rtc_t *rtc, uint8_t data) {
    // CMOS register 0x0B bit 2: 0 = BCD mode, 1 = binary mode.
    if (rtc->cmos[0x0B] & 4)
        return data;
    uint8_t hi = (data / 10) % 10;
    uint8_t lo = data % 10;
    return (uint8_t)((hi << 4) | lo);
}

// ── Peripheral callbacks ────────────────────────────────────────────────

static bool rtc_install(vxt_peripheral_t *self) {
    vxt_rtc_t *rtc = (vxt_rtc_t *)self;
    vxt_register_io_range(self, rtc->io_base, rtc->io_base + 1);
    return true;
}

static bool rtc_reset(vxt_peripheral_t *self) {
    vxt_rtc_t *rtc = (vxt_rtc_t *)self;
    uint16_t io_base = rtc->io_base;
    vxt_peripheral_zero_state(self, sizeof(*rtc));
    rtc->io_base = io_base;
    return true;
}

static bool rtc_config(vxt_peripheral_t *self, const char *section,
                       const char *key, const char *value) {
    vxt_rtc_t *rtc = (vxt_rtc_t *)self;

    if (utils_strcmp(section, "rtc") != 0)
        return false;

    if (utils_strcmp(key, "port") == 0) {
        rtc->io_base = (uint16_t)utils_strtoul(value, NULL, 0);
        return true;
    }

    return false;
}

static const char *rtc_name(vxt_peripheral_t *self) {
    (void)self;
    return "RTC (Motorola MC146818)";
}

static uint8_t rtc_io_in(vxt_peripheral_t *self, uint16_t port) {
    vxt_rtc_t *rtc = (vxt_rtc_t *)self;

    // Even port: read back the current address register.
    if ((port & 1) == 0)
        return rtc->addr;

    // Odd port: read the data register selected by addr.
    uint8_t data;
    switch (rtc->addr) {
    case 0x00: // Seconds (0-59).
        data = to_bcd(rtc, (uint8_t)rtc->second);
        break;
    case 0x02: // Minutes (0-59).
        data = to_bcd(rtc, (uint8_t)rtc->minute);
        break;
    case 0x04: // Hours (0-23, 24-hour format only).
        data = to_bcd(rtc, (uint8_t)rtc->hour);
        break;
    case 0x06: // Day of week (0=Sunday).
        data = to_bcd(rtc, (uint8_t)rtc->weekday);
        break;
    case 0x07: // Day of month (1-31).
        data = to_bcd(rtc, (uint8_t)rtc->day);
        break;
    case 0x08: // Month (1-12).
        data = to_bcd(rtc, (uint8_t)rtc->month);
        break;
    case 0x09: // Year (2-digit: year - 2000).
        data = to_bcd(rtc, (uint8_t)(rtc->year - 2000));
        break;
    case 0x0A: // Status Register A.
        // Bit 7: update-in-progress flag (cleared on read).
        data = rtc->busy | (rtc->cmos[rtc->addr] & 0x7F);
        rtc->busy = 0;
        break;
    case 0x0B: // Status Register B.
        // Force 24-hour format (clear bit 1).
        data = rtc->cmos[rtc->addr] & 0xFD;
        break;
    case 0x0D: // Status Register D.
        // Bit 7: CMOS battery power good (always set).
        data = 0x80;
        break;
    case 0x32: // Century byte (always 20).
        data = to_bcd(rtc, 20);
        break;
    default:
        data = rtc->cmos[rtc->addr];
        break;
    }

    // Auto-reset address to 0x0D after every data read.
    rtc->addr = 0x0D;
    return data;
}

static void rtc_io_out(vxt_peripheral_t *self, uint16_t port, uint8_t data) {
    vxt_rtc_t *rtc = (vxt_rtc_t *)self;

    if ((port & 1) != 0) {
        // Odd port: write to CMOS RAM at the selected address.
        rtc->cmos[rtc->addr] = data;
        rtc->addr = 0x0D;
    } else {
        // Even port: set the address register.
        // Clamp out-of-range addresses to 0x0D.
        rtc->addr = (data >= VXT_RTC_CMOS_SIZE) ? 0x0D : data;
    }
}

// ── Public API ──────────────────────────────────────────────────────────

vxt_rtc_t *vxt_rtc_create(void) {
    vxt_rtc_t *rtc = (vxt_rtc_t *)vxt_allocate_peripheral(sizeof(vxt_rtc_t));
    rtc->base = (vxt_peripheral_t){
        .class   = VXT_CLASS_GENERIC,
        .install = rtc_install,
        .reset   = rtc_reset,
        .config  = rtc_config,
        .name    = rtc_name,
        .io_in   = rtc_io_in,
        .io_out  = rtc_io_out,
    };
    rtc->io_base = 0x240;
    return rtc;
}

VXT_MODULE(rtc) {
    vxt_rtc_t *rtc = vxt_rtc_create();
    vxt_register_peripheral(&rtc->base, inst_name);
    return true;
}

void vxt_rtc_set_time(vxt_rtc_t *rtc, int64_t epoch_seconds) {
    epoch_to_datetime(epoch_seconds,
                      &rtc->year, &rtc->month, &rtc->day,
                      &rtc->hour, &rtc->minute, &rtc->second,
                      &rtc->weekday);
    rtc->busy = 0x80;
}
