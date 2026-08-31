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

// Bus dispatch and peripheral manager tests.

#include "tests/module.h"
#include "vxt/peripheral.h"
#include "vxt/machine.h"

// ── Helpers ─────────────────────────────────────────────────────────────

// A minimal test peripheral that records reads/writes.
typedef struct {
    vxt_peripheral_t base;
    uint8_t          mem[256];       // small memory buffer
    uint8_t          io_last_port;   // last I/O port accessed
    uint8_t          io_last_data;   // last data written via I/O
    bool             io_in_called;
    bool             io_out_called;
    bool             installed;
    bool             was_reset;
    int              timer_fired;
    vxt_timer_id_t   timer_id;

    // Ranges to register during install (so they override the default peripheral).
    bool     has_mem_range;
    uint32_t mem_from;
    uint32_t mem_to;
    bool     has_io_range;
    uint16_t io_from;
    uint16_t io_to;
} test_peripheral_t;

static bool test_install(vxt_peripheral_t *self) {
    test_peripheral_t *tp = (test_peripheral_t *)self;
    tp->installed = true;
    if (tp->has_mem_range)
        vxt_register_memory_range(self, tp->mem_from, tp->mem_to);
    if (tp->has_io_range)
        vxt_register_io_range(self, tp->io_from, tp->io_to);
    return true;
}

static bool test_reset(vxt_peripheral_t *self) {
    ((test_peripheral_t *)self)->was_reset = true;
    return true;
}

static const char *test_name(vxt_peripheral_t *self) {
    (void)self;
    return "Test Peripheral";
}

static uint8_t test_read(vxt_peripheral_t *self, uint32_t addr) {
    test_peripheral_t *tp = (test_peripheral_t *)self;
    return tp->mem[addr & 0xFF];
}

static void test_write(vxt_peripheral_t *self, uint32_t addr, uint8_t data) {
    test_peripheral_t *tp = (test_peripheral_t *)self;
    tp->mem[addr & 0xFF] = data;
}

static uint8_t test_io_in(vxt_peripheral_t *self, uint16_t port) {
    test_peripheral_t *tp = (test_peripheral_t *)self;
    tp->io_in_called = true;
    tp->io_last_port = (uint8_t)(port & 0xFF);
    return 0x42;
}

static void test_io_out(vxt_peripheral_t *self, uint16_t port, uint8_t data) {
    test_peripheral_t *tp = (test_peripheral_t *)self;
    tp->io_out_called = true;
    tp->io_last_port  = (uint8_t)(port & 0xFF);
    tp->io_last_data  = data;
}

static void test_timer_cb(vxt_peripheral_t *self, vxt_timer_id_t id,
                           unsigned int cycles) {
    (void)id;
    (void)cycles;
    ((test_peripheral_t *)self)->timer_fired++;
}

static void init_test_peripheral(test_peripheral_t *tp) {
    *tp = (test_peripheral_t){0};
    tp->base = (vxt_peripheral_t){
        .class   = VXT_CLASS_GENERIC,
        .install = test_install,
        .reset   = test_reset,
        .name    = test_name,
        .read    = test_read,
        .write   = test_write,
        .io_in   = test_io_in,
        .io_out  = test_io_out,
        .timer   = test_timer_cb,
    };
}

// ── Tests ───────────────────────────────────────────────────────────────

static void test_bus_peripheral_registration(void) {
    // Machine create registers the default peripheral at index 0.
    vxt_machine_create();

    ASSERT_EQ(1, vxt_peripheral_count());

    test_peripheral_t tp;
    init_test_peripheral(&tp);
    int idx = vxt_register_peripheral(&tp.base, NULL);
    ASSERT(idx >= 0);
    ASSERT_EQ(2, vxt_peripheral_count());
    ASSERT_EQ(&tp.base, vxt_peripheral_get(idx));

    vxt_machine_destroy();
}

static void test_bus_peripheral_find_class(void) {
    vxt_machine_create();

    test_peripheral_t tp;
    init_test_peripheral(&tp);
    tp.base.class = VXT_CLASS_VIDEO;
    vxt_register_peripheral(&tp.base, NULL);

    vxt_peripheral_t *found = vxt_peripheral_find_class(VXT_CLASS_VIDEO);
    ASSERT(found != NULL);
    ASSERT_EQ(&tp.base, found);

    // Class that doesn't exist should return NULL.
    vxt_peripheral_t *missing = vxt_peripheral_find_class(VXT_CLASS_UART);
    ASSERT(missing == NULL);

    vxt_machine_destroy();
}

static void test_bus_memory_dispatch(void) {
    vxt_machine_create();

    test_peripheral_t tp;
    init_test_peripheral(&tp);
    tp.has_mem_range = true;
    tp.mem_from = 0xD0000;
    tp.mem_to   = 0xD00FF;
    int idx = vxt_register_peripheral(&tp.base, NULL);
    ASSERT(idx >= 0);

    // Ranges are registered inside install callback, so they override
    // the default peripheral (which maps the full address space first).
    vxt_peripheral_install_all();

    // Write through bus, should route to test peripheral.
    vxt_bus_write(0xD0000, 0xAB);
    ASSERT_EQ(0xAB, tp.mem[0]);

    // Read back through bus.
    uint8_t val = vxt_bus_read(0xD0000);
    ASSERT_EQ(0xAB, val);

    // Write at offset within range.
    vxt_bus_write(0xD000A, 0xCD);
    ASSERT_EQ(0xCD, tp.mem[0x0A]);

    vxt_machine_destroy();
}

static void test_bus_io_dispatch(void) {
    vxt_machine_create();

    test_peripheral_t tp;
    init_test_peripheral(&tp);
    tp.has_io_range = true;
    tp.io_from = 0x300;
    tp.io_to   = 0x30F;
    vxt_register_peripheral(&tp.base, NULL);

    // Ranges are registered inside install callback, so they override
    // the default peripheral's full I/O mapping.
    vxt_peripheral_install_all();

    // I/O out should route to test peripheral.
    vxt_bus_io_out(0x300, 0x77);
    ASSERT(tp.io_out_called);
    ASSERT_EQ(0x00, tp.io_last_port); // 0x300 & 0xFF = 0x00
    ASSERT_EQ(0x77, tp.io_last_data);

    // I/O in should route to test peripheral (returns 0x42).
    uint8_t val = vxt_bus_io_in(0x305);
    ASSERT(tp.io_in_called);
    ASSERT_EQ(0x42, val);

    vxt_machine_destroy();
}

static void test_bus_unmapped_returns_ff(void) {
    vxt_machine_create();
    vxt_peripheral_install_all();

    // Default peripheral I/O in returns 0xFF for unmapped ports.
    uint8_t val = vxt_bus_io_in(0xFFFF);
    ASSERT_EQ(0xFF, val);

    vxt_machine_destroy();
}

static void test_bus_install_and_reset(void) {
    vxt_machine_create();

    test_peripheral_t tp;
    init_test_peripheral(&tp);
    vxt_register_peripheral(&tp.base, NULL);

    ASSERT(!tp.installed);
    vxt_peripheral_install_all();
    ASSERT(tp.installed);

    ASSERT(!tp.was_reset);
    vxt_peripheral_reset_all();
    ASSERT(tp.was_reset);

    vxt_machine_destroy();
}

static void test_bus_timer_registration(void) {
    vxt_machine_create();

    test_peripheral_t tp;
    init_test_peripheral(&tp);
    vxt_register_peripheral(&tp.base, NULL);
    vxt_peripheral_install_all();

    // Register a timer with interval 0 (fires every update).
    tp.timer_id = vxt_register_timer(&tp.base, 0);
    ASSERT(tp.timer_id >= 0);

    // Update timers -- should fire immediately (interval 0).
    ASSERT_EQ(VXT_DEFAULT_CPU_FREQUENCY, vxt_bus_frequency());
    vxt_update_timers(100);
    ASSERT(tp.timer_fired > 0);

    vxt_machine_destroy();
}

static void test_bus_frequency_defaults_to_machine_frequency(void) {
    vxt_machine_create();

    ASSERT_EQ(VXT_DEFAULT_CPU_FREQUENCY, vxt_machine_frequency());
    ASSERT_EQ(VXT_DEFAULT_CPU_FREQUENCY, vxt_bus_frequency());

    vxt_machine_destroy();
}

static void test_machine_configure_cpu_frequency_updates_bus(void) {
    vxt_machine_create();

    ASSERT(vxt_machine_configure("machine", "cpu_frequency", "10000000"));
    ASSERT_EQ(10000000, vxt_machine_frequency());
    ASSERT_EQ(10000000, vxt_bus_frequency());

    ASSERT(vxt_machine_configure("machine", "cpu_frequency", "4770000"));
    ASSERT_EQ(4770000, vxt_machine_frequency());
    ASSERT_EQ(4770000, vxt_bus_frequency());

    vxt_machine_destroy();
}

static void test_machine_set_frequency_updates_bus(void) {
    vxt_machine_create();

    vxt_machine_set_frequency(10000000);
    ASSERT_EQ(10000000, vxt_machine_frequency());
    ASSERT_EQ(10000000, vxt_bus_frequency());

    vxt_machine_set_frequency(0);
    ASSERT_EQ(10000000, vxt_machine_frequency());
    ASSERT_EQ(10000000, vxt_bus_frequency());

    vxt_machine_destroy();
}

static void test_bus_pic_routing(void) {
    // Without a PIC installed, pic_next returns -1.
    vxt_machine_create();
    vxt_peripheral_install_all();

    int vec = vxt_bus_pic_next();
    ASSERT_EQ(-1, vec);

    vxt_machine_destroy();
}

static void test_bus_peripheral_index(void) {
    vxt_machine_create();

    test_peripheral_t tp;
    init_test_peripheral(&tp);
    int idx = vxt_register_peripheral(&tp.base, NULL);

    int found = vxt_peripheral_index(&tp.base);
    ASSERT_EQ(idx, found);

    // Unknown peripheral should return -1.
    test_peripheral_t tp2;
    init_test_peripheral(&tp2);
    ASSERT_EQ(-1, vxt_peripheral_index(&tp2.base));

    vxt_machine_destroy();
}

static void test_bus_default_memory_rw(void) {
    // The default peripheral (index 0) provides 1 MB RAM.
    vxt_machine_create();
    vxt_machine_init(VXT_CPU_8088);

    // Write and read back through the bus in low memory.
    vxt_bus_write(0x500, 0xDE);
    ASSERT_EQ(0xDE, vxt_bus_read(0x500));

    vxt_bus_write(0x501, 0xAD);
    ASSERT_EQ(0xAD, vxt_bus_read(0x501));

    vxt_machine_destroy();
}

// ── Registration ────────────────────────────────────────────────────────

void register_bus_tests(void) {
    REGISTER_TEST(test_bus_peripheral_registration);
    REGISTER_TEST(test_bus_peripheral_find_class);
    REGISTER_TEST(test_bus_memory_dispatch);
    REGISTER_TEST(test_bus_io_dispatch);
    REGISTER_TEST(test_bus_unmapped_returns_ff);
    REGISTER_TEST(test_bus_install_and_reset);
    REGISTER_TEST(test_bus_timer_registration);
    REGISTER_TEST(test_bus_frequency_defaults_to_machine_frequency);
    REGISTER_TEST(test_machine_configure_cpu_frequency_updates_bus);
    REGISTER_TEST(test_machine_set_frequency_updates_bus);
    REGISTER_TEST(test_bus_pic_routing);
    REGISTER_TEST(test_bus_peripheral_index);
    REGISTER_TEST(test_bus_default_memory_rw);
}
