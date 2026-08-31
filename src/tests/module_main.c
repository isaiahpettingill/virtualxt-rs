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

// Module test runner -- entry point.

#include "tests/module.h"

// ── Global test state ───────────────────────────────────────────────────

test_entry_t g_tests[MODULE_TEST_MAX];
int          g_test_count      = 0;
int          g_test_fail_count = 0;
const char  *g_test_current    = NULL;

// ── Runner ──────────────────────────────────────────────────────────────

static int run_all_tests(void) {
    int passed = 0;
    int failed = 0;

    for (int i = 0; i < g_test_count; i++) {
        g_test_current    = g_tests[i].name;
        g_test_fail_count = 0;

        g_tests[i].func();

        if (g_test_fail_count > 0) {
            fprintf(stderr, "FAIL  %s\n", g_test_current);
            failed++;
        } else {
            printf("PASS  %s\n", g_test_current);
            passed++;
        }
    }

    printf("\n=== Module tests: %d passed, %d failed (%d total) ===\n",
           passed, failed, g_test_count);

    return (failed > 0) ? 1 : 0;
}

// ── Main ────────────────────────────────────────────────────────────────

int main(void) {
    // Register all test suites.
    register_bus_tests();
    register_pic_tests();
    register_pit_tests();
    register_dma_tests();
    register_rom_tests();
    register_ppi_tests();
    register_ems_tests();
    register_rtc_tests();
#ifdef DEBUG_SERVER
    register_debug_tests();
#endif

    return run_all_tests();
}
