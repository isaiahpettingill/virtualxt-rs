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

#ifndef VXT_RTC_H
#define VXT_RTC_H

#include "vxt/peripheral.h"

// ── Motorola MC146818 Real-Time Clock ───────────────────────────────────
//
// Emulates a Motorola MC146818 RTC with 64 bytes of CMOS RAM. The chip
// provides date/time registers and general-purpose battery-backed storage.
//
// The peripheral is a passive time consumer -- it does not fetch the
// current time on its own. The caller (frontend) must push the current
// time into the module by calling vxt_rtc_set_time() periodically.
//
// The default I/O base is 0x240 (standard GLaTICK ISA add-in card
// address). The even port is the address/index register, the odd port
// is the data register.

#define VXT_RTC_CMOS_SIZE 64

typedef struct {
    vxt_peripheral_t  base;                   // Must be at offset 0.
    uint16_t          io_base;                // I/O port base (default 0x240).
    uint8_t           addr;                   // Current CMOS register address.
    uint8_t           busy;                   // Update-in-progress flag (bit 7).
    uint8_t           cmos[VXT_RTC_CMOS_SIZE]; // 64-byte CMOS RAM.

    // Decomposed wall-clock time (set by vxt_rtc_set_time).
    int               year;                   // Full year (e.g. 2026).
    int               month;                  // 1-12.
    int               day;                    // 1-31.
    int               hour;                   // 0-23.
    int               minute;                 // 0-59.
    int               second;                 // 0-59.
    int               weekday;                // 0=Sunday, 1=Monday, ..., 6=Saturday.
} vxt_rtc_t;

// Create an RTC peripheral with default settings (io_base = 0x240).
vxt_rtc_t *vxt_rtc_create(void);

// Push the current wall-clock time into the RTC.
//
// The caller must provide the number of seconds since the Unix epoch
// (1970-01-01 00:00:00 UTC). This function decomposes the timestamp
// into year, month, day, hour, minute, second, and weekday, and stores
// the result in the RTC's internal fields.
//
// The caller is responsible for calling this function periodically
// (e.g. once per frame or once per second). The RTC module does not
// fetch time on its own -- it is a passive consumer of time data.
//
// After this call, the update-in-progress flag (Status Register A,
// bit 7) is set. The flag is cleared on the next guest read of
// register 0x0A, matching real MC146818 behavior.
//
// If this function is never called, the RTC reports 1970-01-01
// 00:00:00 (epoch zero), which is the power-on state.
void vxt_rtc_set_time(vxt_rtc_t *rtc, int64_t epoch_seconds);

#endif // VXT_RTC_H
