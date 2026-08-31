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

#ifndef VXT_MODULE_TEST_H
#define VXT_MODULE_TEST_H

#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "vxt/machine.h"
#include "vxt/peripheral.h"
#include "modules/chipset/pic.h"

// ── Test helpers ────────────────────────────────────────────────────────

// Standard XT BIOS ICW initialization sequence for the 8259 PIC:
//   ICW1=0x13 (edge, single, ICW4 needed), ICW2=0x08 (vector base),
//   ICW4=0x01 (8086 mode, no auto-EOI).
// If unmask_all is true, also writes OCW1=0x00 to unmask all IRQ lines.
static inline void pic_init_xt(vxt_peripheral_t *pic, bool unmask_all) {
    pic->io_out(pic, 0x20, 0x13);  // ICW1
    pic->io_out(pic, 0x21, 0x08);  // ICW2
    pic->io_out(pic, 0x21, 0x01);  // ICW4
    if (unmask_all)
        pic->io_out(pic, 0x21, 0x00);  // OCW1: unmask all
}

// Bring up a fresh machine with only a PIC installed, initialized via
// pic_init_xt(unmask_all). Call vxt_machine_destroy() after the test.
static inline vxt_pic_t *setup_pic_machine(bool unmask_all) {
    vxt_machine_create();
    vxt_pic_t *pic = vxt_pic_create();
    vxt_register_peripheral(&pic->base, NULL);
    vxt_peripheral_install_all();
    pic_init_xt(&pic->base, unmask_all);
    return pic;
}

// ── Test framework types ────────────────────────────────────────────────

typedef void (*test_func_t)(void);

typedef struct {
    const char  *name;
    test_func_t  func;
} test_entry_t;

#define MODULE_TEST_MAX 512

// ── Global test state (defined in module_main.c) ────────────────────────

extern test_entry_t g_tests[];
extern int          g_test_count;
extern int          g_test_fail_count;  // failures within current test
extern const char  *g_test_current;     // name of the currently running test

// ── Registration ────────────────────────────────────────────────────────

static inline void register_test(const char *name, test_func_t func) {
    if (g_test_count < MODULE_TEST_MAX) {
        g_tests[g_test_count].name = name;
        g_tests[g_test_count].func = func;
        g_test_count++;
    }
}

#define REGISTER_TEST(func) register_test(#func, func)

// ── Assertions ──────────────────────────────────────────────────────────

#define ASSERT(cond)                                                       \
    do {                                                                   \
        if (!(cond)) {                                                     \
            fprintf(stderr, "  ASSERT FAILED: %s\n    at %s:%d\n",        \
                    #cond, __FILE__, __LINE__);                            \
            g_test_fail_count++;                                           \
            return;                                                        \
        }                                                                  \
    } while (0)

#define ASSERT_EQ(expected, actual)                                        \
    do {                                                                   \
        long long _e = (long long)(expected);                              \
        long long _a = (long long)(actual);                                \
        if (_e != _a) {                                                    \
            fprintf(stderr,                                                \
                    "  ASSERT_EQ FAILED: expected %lld (0x%llx), "        \
                    "got %lld (0x%llx)\n    at %s:%d\n",                  \
                    _e, _e, _a, _a, __FILE__, __LINE__);                  \
            g_test_fail_count++;                                           \
            return;                                                        \
        }                                                                  \
    } while (0)

#define ASSERT_NEQ(a, b)                                                   \
    do {                                                                   \
        long long _a = (long long)(a);                                     \
        long long _b = (long long)(b);                                     \
        if (_a == _b) {                                                    \
            fprintf(stderr,                                                \
                    "  ASSERT_NEQ FAILED: both equal %lld (0x%llx)\n"     \
                    "    at %s:%d\n",                                      \
                    _a, _a, __FILE__, __LINE__);                           \
            g_test_fail_count++;                                           \
            return;                                                        \
        }                                                                  \
    } while (0)

// ── Test registration functions (one per test file) ─────────────────────

void register_bus_tests(void);
void register_pic_tests(void);
void register_pit_tests(void);
void register_dma_tests(void);
void register_rom_tests(void);
void register_ppi_tests(void);
void register_ems_tests(void);
void register_rtc_tests(void);
#ifdef DEBUG_SERVER
void register_debug_tests(void);
#endif

#endif // VXT_MODULE_TEST_H
