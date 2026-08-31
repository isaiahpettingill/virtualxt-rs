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

// EMS module tests.

#include "tests/module.h"
#include "modules/ems/ems.h"
#include "vxt/peripheral.h"
#include "vxt/machine.h"

// Each test calls vxt_machine_create() before and vxt_machine_destroy()
// after, so the arena is reset between tests (EMS is ~2 MB per instance).

// ── Test: memory size constant ──────────────────────────────────────────

static void test_ems_memory_size(void) {
    ASSERT_EQ(0x200000, VXT_EMS_MEMORY_SIZE);
}

// ── Test: default configuration ─────────────────────────────────────────

static void test_ems_defaults(void) {
    vxt_machine_create();
    vxt_ems_t *ems = vxt_ems_create();
    ASSERT(ems != NULL);

    ASSERT_EQ(0xD0000, ems->mem_base);
    ASSERT_EQ(0x260,   ems->io_base);

    for (int i = 0; i < 4; i++)
        ASSERT_EQ(0, ems->page_selectors[i]);
    vxt_machine_destroy();
}

// ── Test: physical address calculation ──────────────────────────────────

static void test_ems_physical_address(void) {
    vxt_machine_create();
    vxt_ems_t *ems = vxt_ems_create();
    ASSERT(ems != NULL);

    // Page 0, offset 0 -> physical 0.
    ems->page_selectors[0] = 0;
    ems->page_selectors[1] = 0;
    ems->page_selectors[2] = 0;
    ems->page_selectors[3] = 0;

    // Read from base address -- should map to physical 0.
    // Write a known value at physical 0 and verify via read callback.
    ems->mem[0] = 0x42;
    ASSERT_EQ(0x42, ems->base.read(&ems->base, 0xD0000));

    // Offset 0x100.
    ems->mem[0x100] = 0x55;
    ASSERT_EQ(0x55, ems->base.read(&ems->base, 0xD0100));

    // Set page selector 0 to page 1 (0x4000 bytes per page).
    ems->page_selectors[0] = 1;
    ems->mem[0x4000] = 0xAA;
    ASSERT_EQ(0xAA, ems->base.read(&ems->base, 0xD0000));

    // Frame 1 (0xD4000-0xD7FFF) with selector 2.
    ems->page_selectors[1] = 2;
    ems->mem[0x8000] = 0xBB;
    ASSERT_EQ(0xBB, ems->base.read(&ems->base, 0xD4000));

    // Frame 2 (0xD8000-0xDBFFF) with selector 5.
    ems->page_selectors[2] = 5;
    ems->mem[0x14000] = 0xCC;
    ASSERT_EQ(0xCC, ems->base.read(&ems->base, 0xD8000));

    // Frame 3 (0xDC000-0xDFFFF) with selector 0x7F (page 127).
    ems->page_selectors[3] = 0x7F;
    ems->mem[0x1FC000] = 0xDD;
    ASSERT_EQ(0xDD, ems->base.read(&ems->base, 0xDC000));
    vxt_machine_destroy();
}

// ── Test: frame selection across all 4 frames ───────────────────────────

static void test_ems_frame_selection(void) {
    vxt_machine_create();
    vxt_ems_t *ems = vxt_ems_create();
    ASSERT(ems != NULL);

    ems->page_selectors[0] = 10;
    ems->page_selectors[1] = 20;
    ems->page_selectors[2] = 30;
    ems->page_selectors[3] = 40;

    // Frame 0: 0xD0000-0xD3FFF -> page 10.
    ems->mem[10 * 0x4000] = 0xA0;
    ASSERT_EQ(0xA0, ems->base.read(&ems->base, 0xD0000));

    ems->mem[10 * 0x4000 + 0x3FFF] = 0xA1;
    ASSERT_EQ(0xA1, ems->base.read(&ems->base, 0xD3FFF));

    // Frame 1: 0xD4000-0xD7FFF -> page 20.
    ems->mem[20 * 0x4000] = 0xB0;
    ASSERT_EQ(0xB0, ems->base.read(&ems->base, 0xD4000));

    // Frame 2: 0xD8000-0xDBFFF -> page 30.
    ems->mem[30 * 0x4000] = 0xC0;
    ASSERT_EQ(0xC0, ems->base.read(&ems->base, 0xD8000));

    // Frame 3: 0xDC000-0xDFFFF -> page 40.
    ems->mem[40 * 0x4000] = 0xD0;
    ASSERT_EQ(0xD0, ems->base.read(&ems->base, 0xDC000));
    vxt_machine_destroy();
}

// ── Test: read/write operations ─────────────────────────────────────────

static void test_ems_read_write(void) {
    vxt_machine_create();
    vxt_ems_t *ems = vxt_ems_create();
    ASSERT(ems != NULL);

    ems->page_selectors[0] = 0;

    // Write and read back.
    ems->base.write(&ems->base, 0xD0000, 0xAB);
    ASSERT_EQ(0xAB, ems->base.read(&ems->base, 0xD0000));

    // Write to different offset.
    ems->base.write(&ems->base, 0xD0100, 0xCD);
    ASSERT_EQ(0xCD, ems->base.read(&ems->base, 0xD0100));

    // First write should still be there.
    ASSERT_EQ(0xAB, ems->base.read(&ems->base, 0xD0000));
    vxt_machine_destroy();
}

// ── Test: page switching preserves data ─────────────────────────────────

static void test_ems_page_switching(void) {
    vxt_machine_create();
    vxt_ems_t *ems = vxt_ems_create();
    ASSERT(ems != NULL);

    // Write to page 0.
    ems->page_selectors[0] = 0;
    ems->base.write(&ems->base, 0xD0000, 0x11);

    // Write to page 1.
    ems->page_selectors[0] = 1;
    ems->base.write(&ems->base, 0xD0000, 0x22);

    // Read from page 1.
    ASSERT_EQ(0x22, ems->base.read(&ems->base, 0xD0000));

    // Switch back to page 0 and verify data.
    ems->page_selectors[0] = 0;
    ASSERT_EQ(0x11, ems->base.read(&ems->base, 0xD0000));
    vxt_machine_destroy();
}

// ── Test: I/O output sets page selectors ────────────────────────────────

static void test_ems_io_out(void) {
    vxt_machine_create();
    vxt_ems_t *ems = vxt_ems_create();
    ASSERT(ems != NULL);

    ems->base.io_out(&ems->base, 0x260, 0x05);
    ASSERT_EQ(0x05, ems->page_selectors[0]);

    ems->base.io_out(&ems->base, 0x261, 0x10);
    ASSERT_EQ(0x10, ems->page_selectors[1]);

    ems->base.io_out(&ems->base, 0x262, 0x20);
    ASSERT_EQ(0x20, ems->page_selectors[2]);

    ems->base.io_out(&ems->base, 0x263, 0x7F);
    ASSERT_EQ(0x7F, ems->page_selectors[3]);
    vxt_machine_destroy();
}

// ── Test: I/O input returns 0xFF (not supported) ────────────────────────

static void test_ems_io_in(void) {
    vxt_machine_create();
    vxt_ems_t *ems = vxt_ems_create();
    ASSERT(ems != NULL);

    ASSERT_EQ(0xFF, ems->base.io_in(&ems->base, 0x260));
    vxt_machine_destroy();
}

// ── Test: out-of-bounds read returns 0xFF ───────────────────────────────

static void test_ems_out_of_bounds(void) {
    vxt_machine_create();
    vxt_ems_t *ems = vxt_ems_create();
    ASSERT(ems != NULL);

    // Selector 0xFF -> physical = 0xFF * 0x4000 = 0x3FC000, beyond 2MB.
    ems->page_selectors[0] = 0xFF;
    ASSERT_EQ(0xFF, ems->base.read(&ems->base, 0xD0000));
    vxt_machine_destroy();
}

// ── Registration ────────────────────────────────────────────────────────

void register_ems_tests(void) {
    REGISTER_TEST(test_ems_memory_size);
    REGISTER_TEST(test_ems_defaults);
    REGISTER_TEST(test_ems_physical_address);
    REGISTER_TEST(test_ems_frame_selection);
    REGISTER_TEST(test_ems_read_write);
    REGISTER_TEST(test_ems_page_switching);
    REGISTER_TEST(test_ems_io_out);
    REGISTER_TEST(test_ems_io_in);
    REGISTER_TEST(test_ems_out_of_bounds);
}
