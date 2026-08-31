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

// Intel 8237 DMA Controller tests.

#include "tests/module.h"
#include "vxt/machine.h"
#include "modules/chipset/dma.h"

// ── Helpers ─────────────────────────────────────────────────────────────

static vxt_dma_t *setup_dma(void) {
    vxt_machine_create();

    vxt_dma_t *dma = vxt_dma_create();
    vxt_register_peripheral(&dma->base, NULL);
    vxt_peripheral_install_all();
    return dma;
}

// ── Tests ───────────────────────────────────────────────────────────────

static void test_dma_create(void) {
    vxt_dma_t *dma = vxt_dma_create();

    ASSERT_EQ(VXT_CLASS_DMA, dma->base.class);
    ASSERT(dma->base.io_in != NULL);
    ASSERT(dma->base.io_out != NULL);
    ASSERT(dma->base.dma_read != NULL);
    ASSERT(dma->base.dma_write != NULL);

    // All channels should start masked.
    for (int i = 0; i < 4; i++)
        ASSERT(dma->channels[i].masked);

    ASSERT(!dma->flip);
}

static void test_dma_address_register(void) {
    vxt_dma_t *dma = setup_dma();

    // Clear flip-flop.
    dma->base.io_out(&dma->base, 0x0C, 0);

    // Write channel 0 address (port 0x00): low byte then high byte.
    dma->base.io_out(&dma->base, 0x00, 0x34);  // low
    dma->base.io_out(&dma->base, 0x00, 0x12);  // high → 0x1234
    ASSERT_EQ(0x1234, dma->channels[0].addr);
    ASSERT_EQ(0x1234, dma->channels[0].reload_addr);

    vxt_machine_destroy();
}

static void test_dma_count_register(void) {
    vxt_dma_t *dma = setup_dma();

    // Clear flip-flop.
    dma->base.io_out(&dma->base, 0x0C, 0);

    // Write channel 1 count (port 0x03): low then high.
    dma->base.io_out(&dma->base, 0x03, 0xFF);  // low
    dma->base.io_out(&dma->base, 0x03, 0x00);  // high → 0x00FF
    ASSERT_EQ(0x00FF, dma->channels[1].count);
    ASSERT_EQ(0x00FF, dma->channels[1].reload_count);

    vxt_machine_destroy();
}

static void test_dma_read_address(void) {
    vxt_dma_t *dma = setup_dma();

    // Set channel 2 address directly.
    dma->channels[2].addr = 0xABCD;

    // Clear flip-flop.
    dma->base.io_out(&dma->base, 0x0C, 0);

    // Read channel 2 address (port 0x04).
    uint8_t lo = dma->base.io_in(&dma->base, 0x04);
    uint8_t hi = dma->base.io_in(&dma->base, 0x04);
    ASSERT_EQ(0xCD, lo);
    ASSERT_EQ(0xAB, hi);

    vxt_machine_destroy();
}

static void test_dma_read_count(void) {
    vxt_dma_t *dma = setup_dma();

    // Set channel 3 count directly.
    dma->channels[3].count = 0x5678;

    // Clear flip-flop.
    dma->base.io_out(&dma->base, 0x0C, 0);

    // Read channel 3 count (port 0x07).
    uint8_t lo = dma->base.io_in(&dma->base, 0x07);
    uint8_t hi = dma->base.io_in(&dma->base, 0x07);
    ASSERT_EQ(0x78, lo);
    ASSERT_EQ(0x56, hi);

    vxt_machine_destroy();
}

static void test_dma_flip_flop(void) {
    vxt_dma_t *dma = setup_dma();

    // Flip-flop starts false after create.
    ASSERT(!dma->flip);

    // Clear flip-flop explicitly.
    dma->base.io_out(&dma->base, 0x0C, 0);
    ASSERT(!dma->flip);

    // Each byte write toggles the flip-flop.
    dma->base.io_out(&dma->base, 0x00, 0x11);
    ASSERT(dma->flip);  // now true (high byte next)

    dma->base.io_out(&dma->base, 0x00, 0x22);
    ASSERT(!dma->flip); // now false again

    vxt_machine_destroy();
}

static void test_dma_page_register(void) {
    vxt_dma_t *dma = setup_dma();

    // Page registers map: port 0x87 → ch0, 0x83 → ch1, 0x81 → ch2, 0x82 → ch3.
    dma->base.io_out(&dma->base, 0x87, 0x0A);
    ASSERT_EQ(0x0A0000, dma->channels[0].page);

    dma->base.io_out(&dma->base, 0x83, 0x0B);
    ASSERT_EQ(0x0B0000, dma->channels[1].page);

    dma->base.io_out(&dma->base, 0x81, 0x0C);
    ASSERT_EQ(0x0C0000, dma->channels[2].page);

    dma->base.io_out(&dma->base, 0x82, 0x0D);
    ASSERT_EQ(0x0D0000, dma->channels[3].page);

    // Read back.
    ASSERT_EQ(0x0A, dma->base.io_in(&dma->base, 0x87));
    ASSERT_EQ(0x0B, dma->base.io_in(&dma->base, 0x83));
    ASSERT_EQ(0x0C, dma->base.io_in(&dma->base, 0x81));
    ASSERT_EQ(0x0D, dma->base.io_in(&dma->base, 0x82));

    vxt_machine_destroy();
}

static void test_dma_mode_register(void) {
    vxt_dma_t *dma = setup_dma();

    // Mode register (port 0x0B):
    // Bits 1:0 = channel, 3:2 = operation, 4 = auto-init, 5 = addr decrement,
    // 7:6 = mode.
    // Channel 2, read (op=2), auto-init, increment, single mode (01).
    // 0b01_0_1_10_10 = 0x5A
    dma->base.io_out(&dma->base, 0x0B, 0x5A);

    ASSERT_EQ(2, dma->channels[2].operation);  // read
    ASSERT(dma->channels[2].auto_init);
    ASSERT_EQ(1, dma->channels[2].addr_step);  // increment
    ASSERT_EQ(1, dma->channels[2].mode);        // single

    // Channel 1, write (op=1), no auto-init, decrement, demand mode (00).
    // 0b00_1_0_01_01 = 0x25
    dma->base.io_out(&dma->base, 0x0B, 0x25);
    ASSERT_EQ(1, dma->channels[1].operation);
    ASSERT(!dma->channels[1].auto_init);
    ASSERT_EQ(0xFFFFFFFF, dma->channels[1].addr_step);  // decrement
    ASSERT_EQ(0, dma->channels[1].mode);  // demand

    vxt_machine_destroy();
}

static void test_dma_single_channel_mask(void) {
    vxt_dma_t *dma = setup_dma();

    // Unmask channel 2: bit 2 clear, channel=2 → 0x02.
    dma->base.io_out(&dma->base, 0x0A, 0x02);
    ASSERT(!dma->channels[2].masked);

    // Mask channel 2: bit 2 set, channel=2 → 0x06.
    dma->base.io_out(&dma->base, 0x0A, 0x06);
    ASSERT(dma->channels[2].masked);

    vxt_machine_destroy();
}

static void test_dma_all_channel_mask(void) {
    vxt_dma_t *dma = setup_dma();

    // Write all mask bits (port 0x0F): mask ch0 and ch3, unmask ch1 and ch2.
    // 0b1001 = 0x09.
    dma->base.io_out(&dma->base, 0x0F, 0x09);
    ASSERT(dma->channels[0].masked);
    ASSERT(!dma->channels[1].masked);
    ASSERT(!dma->channels[2].masked);
    ASSERT(dma->channels[3].masked);

    vxt_machine_destroy();
}

static void test_dma_command_register(void) {
    vxt_dma_t *dma = setup_dma();

    // Command register (port 0x08): bit 0 = memory-to-memory enable.
    ASSERT(!dma->m2m);
    dma->base.io_out(&dma->base, 0x08, 0x01);
    ASSERT(dma->m2m);

    dma->base.io_out(&dma->base, 0x08, 0x00);
    ASSERT(!dma->m2m);

    vxt_machine_destroy();
}

static void test_dma_request_register(void) {
    vxt_dma_t *dma = setup_dma();

    // Request register (port 0x09): bits 1:0 = channel, bit 2 = set/clear.
    ASSERT(!dma->channels[1].request);

    dma->base.io_out(&dma->base, 0x09, 0x05);  // set ch1
    ASSERT(dma->channels[1].request);

    dma->base.io_out(&dma->base, 0x09, 0x01);  // clear ch1
    ASSERT(!dma->channels[1].request);

    vxt_machine_destroy();
}

static void test_dma_master_reset(void) {
    vxt_dma_t *dma = setup_dma();

    // Set some state.
    dma->channels[0].addr = 0x1234;
    dma->channels[1].count = 0x5678;
    dma->flip = true;
    dma->m2m = true;

    // Master reset (port 0x0D).
    dma->base.io_out(&dma->base, 0x0D, 0x00);

    // Everything should be reset, all channels masked.
    ASSERT(!dma->flip);
    ASSERT(!dma->m2m);
    for (int i = 0; i < 4; i++)
        ASSERT(dma->channels[i].masked);
    ASSERT_EQ(0, dma->channels[0].addr);
    ASSERT_EQ(0, dma->channels[1].count);

    vxt_machine_destroy();
}

static void test_dma_transfer_read(void) {
    vxt_dma_t *dma = setup_dma();

    // Write a known byte to memory via the bus.
    vxt_bus_write(0x50100, 0xBE);

    // Configure channel 0: page=0x05, addr=0x0100, increment.
    dma->channels[0].page = 0x050000;
    dma->channels[0].addr = 0x0100;
    dma->channels[0].count = 1;
    dma->channels[0].addr_step = 1;

    // DMA read: fetch byte from memory.
    uint8_t data = dma->base.dma_read(&dma->base, 0);
    ASSERT_EQ(0xBE, data);

    // Address should have incremented.
    ASSERT_EQ(0x0101, dma->channels[0].addr);

    vxt_machine_destroy();
}

static void test_dma_transfer_write(void) {
    vxt_dma_t *dma = setup_dma();

    // Configure channel 1: page=0x03, addr=0x0200, increment.
    dma->channels[1].page = 0x030000;
    dma->channels[1].addr = 0x0200;
    dma->channels[1].count = 1;
    dma->channels[1].addr_step = 1;

    // DMA write: store byte to memory.
    dma->base.dma_write(&dma->base, 1, 0xEF);

    // Verify byte was written to bus memory.
    ASSERT_EQ(0xEF, vxt_bus_read(0x30200));

    // Address should have incremented.
    ASSERT_EQ(0x0201, dma->channels[1].addr);

    vxt_machine_destroy();
}

static void test_dma_auto_init(void) {
    vxt_dma_t *dma = setup_dma();

    // Configure channel 0 with auto-init, count = 1 (will wrap after 2 transfers).
    dma->channels[0].page = 0x000000;
    dma->channels[0].addr = 0x0000;
    dma->channels[0].reload_addr = 0x0000;
    dma->channels[0].count = 0;  // one transfer remaining (count is N-1)
    dma->channels[0].reload_count = 0;
    dma->channels[0].addr_step = 1;
    dma->channels[0].auto_init = true;

    // First transfer: count goes from 0 to 0xFFFFFFFF, which triggers auto-init.
    dma->base.dma_read(&dma->base, 0);

    // After auto-init, count and addr should be reloaded.
    ASSERT_EQ(0x0000, dma->channels[0].count);
    ASSERT_EQ(0x0000, dma->channels[0].addr);

    vxt_machine_destroy();
}

static void test_dma_status_register(void) {
    vxt_dma_t *dma = setup_dma();

    // Status register (port 0x08 read) returns stub 0x0F.
    uint8_t status = dma->base.io_in(&dma->base, 0x08);
    ASSERT_EQ(0x0F, status);

    vxt_machine_destroy();
}

static void test_dma_unmapped_page_port(void) {
    vxt_dma_t *dma = setup_dma();

    // Page port 0x84 doesn't map to any channel → read returns 0xFF.
    uint8_t val = dma->base.io_in(&dma->base, 0x84);
    ASSERT_EQ(0xFF, val);

    vxt_machine_destroy();
}

// ── Registration ────────────────────────────────────────────────────────

void register_dma_tests(void) {
    REGISTER_TEST(test_dma_create);
    REGISTER_TEST(test_dma_address_register);
    REGISTER_TEST(test_dma_count_register);
    REGISTER_TEST(test_dma_read_address);
    REGISTER_TEST(test_dma_read_count);
    REGISTER_TEST(test_dma_flip_flop);
    REGISTER_TEST(test_dma_page_register);
    REGISTER_TEST(test_dma_mode_register);
    REGISTER_TEST(test_dma_single_channel_mask);
    REGISTER_TEST(test_dma_all_channel_mask);
    REGISTER_TEST(test_dma_command_register);
    REGISTER_TEST(test_dma_request_register);
    REGISTER_TEST(test_dma_master_reset);
    REGISTER_TEST(test_dma_transfer_read);
    REGISTER_TEST(test_dma_transfer_write);
    REGISTER_TEST(test_dma_auto_init);
    REGISTER_TEST(test_dma_status_register);
    REGISTER_TEST(test_dma_unmapped_page_port);
}
