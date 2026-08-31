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

#ifndef VXT_MOO_H
#define VXT_MOO_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#include "vxt/peripheral.h"

#define MOO_VERSION 1

// Result of running a MOO test file.
typedef struct moo_result {
    int total;
    int pass;
    int fail;
    int skip;

    // Cycle calibration stats (from CYCL chunks, if present).
    int      cycle_tests;    // Tests that had CYCL data.
    int      cycle_exact;    // Tests where emulated cycles == hardware cycles.
    int64_t  cycle_expected; // Sum of hardware (MOO) T-states.
    int64_t  cycle_actual;   // Sum of emulated T-states.
    int64_t  cycle_delta;    // Sum of abs(expected - actual) per test.
} moo_result_t;

// Run all tests in a MOO binary buffer.
//
// data        -- pointer to raw MOO file contents
// size        -- byte length of data
// flag_mask   -- bitmask of FLAGS bits to validate (ANDed with 0x0FFF)
// verbose     -- if true, print each test name
// cpu_type -- CPU type passed to vxt_machine_init() (e.g. VXT_CPU_V20)
//
// The function creates and destroys a machine internally.
moo_result_t moo_run_tests(const uint8_t *data, size_t size,
                           uint16_t flag_mask, bool verbose,
                           vxt_cpu_type_t cpu_type);

#endif // VXT_MOO_H
