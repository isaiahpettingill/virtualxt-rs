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

// ROM module tests.

#include "tests/module.h"
#include "vxt/machine.h"
#include "modules/rom/rom.h"

// ── Helpers ─────────────────────────────────────────────────────────────

// Test ROM data (16 bytes, aligned to a page boundary).
static const uint8_t rom_data_a[] = {
    0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
    0x88, 0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF,
};

static const uint8_t rom_data_b[] = {
    0xDE, 0xAD, 0xBE, 0xEF, 0xCA, 0xFE, 0xBA, 0xBE,
    0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08,
};

// ── Tests ───────────────────────────────────────────────────────────────

static void test_rom_create(void) {
    vxt_rom_t *rom = vxt_rom_create("Test ROM", 0xF0000, rom_data_a,
                                    (uint32_t)sizeof(rom_data_a));

    ASSERT_EQ(VXT_CLASS_GENERIC, rom->base.class);
    ASSERT(rom->base.read != NULL);
    ASSERT(rom->base.write != NULL);
    ASSERT_EQ(0xF0000, rom->rom_base);
    ASSERT_EQ(sizeof(rom_data_a), rom->rom_size);
}

static void test_rom_read(void) {
    vxt_machine_create();

    vxt_rom_t *rom = vxt_rom_create("Test ROM", 0xF0000, rom_data_a,
                                    (uint32_t)sizeof(rom_data_a));
    vxt_register_peripheral(&rom->base, NULL);
    vxt_peripheral_install_all();

    // Read each byte of the ROM through the bus.
    for (int i = 0; i < (int)sizeof(rom_data_a); i++) {
        uint8_t val = vxt_bus_read((uint32_t)(0xF0000 + i));
        ASSERT_EQ(rom_data_a[i], val);
    }

    vxt_machine_destroy();
}

static void test_rom_write_protected(void) {
    vxt_machine_create();

    vxt_rom_t *rom = vxt_rom_create("Test ROM", 0xF0000, rom_data_a,
                                    (uint32_t)sizeof(rom_data_a));
    vxt_register_peripheral(&rom->base, NULL);
    vxt_peripheral_install_all();

    // Read original value.
    uint8_t orig = vxt_bus_read(0xF0000);
    ASSERT_EQ(0x00, orig);

    // Attempt to write -- should be silently ignored.
    vxt_bus_write(0xF0000, 0xFF);

    // Value should remain unchanged.
    uint8_t after = vxt_bus_read(0xF0000);
    ASSERT_EQ(0x00, after);

    vxt_machine_destroy();
}

static void test_rom_outside_range(void) {
    vxt_machine_create();

    vxt_rom_t *rom = vxt_rom_create("Test ROM", 0xF0000, rom_data_a,
                                    (uint32_t)sizeof(rom_data_a));
    vxt_register_peripheral(&rom->base, NULL);
    vxt_peripheral_install_all();

    // Addresses outside the ROM range should go to the default peripheral
    // (which was initialized with pseudo-random data, so just verify the
    // read doesn't crash and returns something).
    uint8_t val = vxt_bus_read(0xE0000);
    (void)val;  // just verifying no crash

    vxt_machine_destroy();
}

static void test_rom_multiple_regions(void) {
    vxt_machine_create();

    vxt_rom_t *rom_a = vxt_rom_create("ROM A", 0xF0000, rom_data_a,
                                      (uint32_t)sizeof(rom_data_a));
    vxt_register_peripheral(&rom_a->base, NULL);

    vxt_rom_t *rom_b = vxt_rom_create("ROM B", 0xE0000, rom_data_b,
                                      (uint32_t)sizeof(rom_data_b));
    vxt_register_peripheral(&rom_b->base, NULL);

    vxt_peripheral_install_all();

    // Read from ROM A.
    ASSERT_EQ(0x00, vxt_bus_read(0xF0000));
    ASSERT_EQ(0xFF, vxt_bus_read(0xF000F));

    // Read from ROM B.
    ASSERT_EQ(0xDE, vxt_bus_read(0xE0000));
    ASSERT_EQ(0x08, vxt_bus_read(0xE000F));

    vxt_machine_destroy();
}

static void test_rom_install_fails_without_data(void) {
    vxt_machine_create();

    vxt_rom_t *rom = vxt_rom_create("Empty ROM", 0xF0000, NULL, 0);
    vxt_register_peripheral(&rom->base, NULL);

    // Install should fail because data is NULL and size is 0.
    bool ok = vxt_peripheral_install_all();
    ASSERT(!ok);

    vxt_machine_destroy();
}

static void test_rom_name(void) {
    vxt_rom_t *rom = vxt_rom_create("BIOS ROM", 0xF0000, rom_data_a,
                                    (uint32_t)sizeof(rom_data_a));

    const char *name = rom->base.name(&rom->base);
    ASSERT(name != NULL);
    ASSERT_EQ(0, strcmp(name, "BIOS ROM"));
}

// ── Registration ────────────────────────────────────────────────────────

void register_rom_tests(void) {
    REGISTER_TEST(test_rom_create);
    REGISTER_TEST(test_rom_read);
    REGISTER_TEST(test_rom_write_protected);
    REGISTER_TEST(test_rom_outside_range);
    REGISTER_TEST(test_rom_multiple_regions);
    REGISTER_TEST(test_rom_install_fails_without_data);
    REGISTER_TEST(test_rom_name);
}
