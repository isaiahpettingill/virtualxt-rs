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

// Intel 8259 PIC (Programmable Interrupt Controller) tests.

#include "tests/module.h"
#include "vxt/machine.h"
#include "modules/chipset/pic.h"

// ── Tests ───────────────────────────────────────────────────────────────

static void test_pic_create(void) {
    vxt_pic_t *pic = vxt_pic_create();

    ASSERT_EQ(VXT_CLASS_PIC, pic->base.class);
    ASSERT(pic->base.io_in != NULL);
    ASSERT(pic->base.io_out != NULL);
    ASSERT(pic->base.pic_next != NULL);
    ASSERT(pic->base.pic_irq != NULL);
    ASSERT_EQ(0, pic->mask_reg);
    ASSERT_EQ(0, pic->request_reg);
    ASSERT_EQ(0, pic->service_reg);
}

static void test_pic_icw_sequence(void) {
    // Test ICW1-ICW2-ICW4 sequence (single mode, skip ICW3).
    vxt_machine_create();

    vxt_pic_t *pic = vxt_pic_create();
    vxt_register_peripheral(&pic->base, NULL);
    vxt_peripheral_install_all();

    // ICW1: bit 4 set, single mode (bit 1), ICW4 needed (bit 0).
    pic->base.io_out(&pic->base, 0x20, 0x13);
    ASSERT_EQ(0x13, pic->icw[1]);

    // ICW2: vector base = 0x08.
    pic->base.io_out(&pic->base, 0x21, 0x08);
    ASSERT_EQ(0x08, pic->icw[2]);

    // ICW3 is skipped (single mode: ICW1 bit 1 set).
    // ICW4: 8086 mode.
    pic->base.io_out(&pic->base, 0x21, 0x01);
    ASSERT_EQ(0x01, pic->icw[4]);

    vxt_machine_destroy();
}

static void test_pic_mask_register(void) {
    vxt_pic_t *pic = setup_pic_machine(false);

    // Write IMR: mask all IRQs.
    pic->base.io_out(&pic->base, 0x21, 0xFF);
    ASSERT_EQ(0xFF, pic->mask_reg);

    // Read IMR back via port 0x21.
    uint8_t imr = pic->base.io_in(&pic->base, 0x21);
    ASSERT_EQ(0xFF, imr);

    // Unmask IRQ0 only.
    pic->base.io_out(&pic->base, 0x21, 0xFE);
    ASSERT_EQ(0xFE, pic->mask_reg);
    ASSERT_EQ(0xFE, pic->base.io_in(&pic->base, 0x21));

    vxt_machine_destroy();
}

static void test_pic_irq_request(void) {
    vxt_pic_t *pic = setup_pic_machine(true);

    // Assert IRQ 3.
    pic->base.pic_irq(&pic->base, 3);
    ASSERT_EQ(0x08, pic->request_reg);  // bit 3

    vxt_machine_destroy();
}

static void test_pic_next_returns_vector(void) {
    vxt_pic_t *pic = setup_pic_machine(true);

    // Assert IRQ 2, which should produce vector base + 2 = 0x0A.
    pic->base.pic_irq(&pic->base, 2);
    int vec = pic->base.pic_next(&pic->base);
    ASSERT_EQ(0x0A, vec);

    // IRR should be cleared, ISR should have bit 2 set.
    ASSERT_EQ(0x00, pic->request_reg);
    ASSERT_EQ(0x04, pic->service_reg);

    vxt_machine_destroy();
}

static void test_pic_masked_irq_not_serviced(void) {
    vxt_pic_t *pic = setup_pic_machine(false);

    // Mask IRQ 5.
    pic->base.io_out(&pic->base, 0x21, 0x20);

    // Assert IRQ 5.
    pic->base.pic_irq(&pic->base, 5);
    ASSERT_EQ(0x20, pic->request_reg);

    // pic_next should return -1 (IRQ 5 is masked).
    int vec = pic->base.pic_next(&pic->base);
    ASSERT_EQ(-1, vec);

    // IRR should still have the request pending.
    ASSERT_EQ(0x20, pic->request_reg);

    vxt_machine_destroy();
}

static void test_pic_priority(void) {
    vxt_pic_t *pic = setup_pic_machine(true);

    // Assert IRQ 5 and IRQ 1 simultaneously.
    pic->base.pic_irq(&pic->base, 5);
    pic->base.pic_irq(&pic->base, 1);

    // IRQ 1 should be serviced first (lower number = higher priority).
    int vec = pic->base.pic_next(&pic->base);
    ASSERT_EQ(0x09, vec);  // base 0x08 + 1

    // Now send EOI to clear ISR bit 1.
    pic->base.io_out(&pic->base, 0x20, 0x20);

    // IRQ 5 should be next.
    vec = pic->base.pic_next(&pic->base);
    ASSERT_EQ(0x0D, vec);  // base 0x08 + 5

    vxt_machine_destroy();
}

static void test_pic_eoi(void) {
    vxt_pic_t *pic = setup_pic_machine(true);

    // Assert and service IRQ 0.
    pic->base.pic_irq(&pic->base, 0);
    int vec = pic->base.pic_next(&pic->base);
    ASSERT_EQ(0x08, vec);
    ASSERT_EQ(0x01, pic->service_reg);

    // Send non-specific EOI (0x20 to port 0x20).
    pic->base.io_out(&pic->base, 0x20, 0x20);
    ASSERT_EQ(0x00, pic->service_reg);

    vxt_machine_destroy();
}

static void test_pic_ocw3_read_mode(void) {
    vxt_pic_t *pic = setup_pic_machine(true);

    // Default read mode: port 0x20 reads IRR.
    pic->base.pic_irq(&pic->base, 4);
    uint8_t val = pic->base.io_in(&pic->base, 0x20);
    ASSERT_EQ(0x10, val);  // IRR bit 4

    // Switch to ISR read mode: OCW3 = 0x0B.
    pic->base.io_out(&pic->base, 0x20, 0x0B);

    // Service IRQ 4.
    pic->base.pic_next(&pic->base);
    val = pic->base.io_in(&pic->base, 0x20);
    ASSERT_EQ(0x10, val);  // ISR bit 4

    vxt_machine_destroy();
}

static void test_pic_reset(void) {
    vxt_pic_t *pic = setup_pic_machine(false);
    pic->base.io_out(&pic->base, 0x21, 0xAA);
    pic->base.pic_irq(&pic->base, 3);

    // Reset should clear all state.
    pic->base.reset(&pic->base);
    ASSERT_EQ(0, pic->mask_reg);
    ASSERT_EQ(0, pic->request_reg);
    ASSERT_EQ(0, pic->service_reg);

    vxt_machine_destroy();
}

static void test_pic_no_pending(void) {
    vxt_pic_t *pic = setup_pic_machine(false);

    // No IRQs asserted -- pic_next should return -1.
    int vec = pic->base.pic_next(&pic->base);
    ASSERT_EQ(-1, vec);

    vxt_machine_destroy();
}

static void test_pic_bus_integration(void) {
    // Test that PIC registers as the bus PIC and routing works.
    // install_all sets the PIC via class detection.
    vxt_pic_t *pic = setup_pic_machine(true);

    // Route IRQ through bus API.
    vxt_bus_interrupt(6);
    ASSERT_EQ(0x40, pic->request_reg);

    int vec = vxt_bus_pic_next();
    ASSERT_EQ(0x0E, vec);  // base 0x08 + 6

    vxt_machine_destroy();
}

// ── Registration ────────────────────────────────────────────────────────

void register_pic_tests(void) {
    REGISTER_TEST(test_pic_create);
    REGISTER_TEST(test_pic_icw_sequence);
    REGISTER_TEST(test_pic_mask_register);
    REGISTER_TEST(test_pic_irq_request);
    REGISTER_TEST(test_pic_next_returns_vector);
    REGISTER_TEST(test_pic_masked_irq_not_serviced);
    REGISTER_TEST(test_pic_priority);
    REGISTER_TEST(test_pic_eoi);
    REGISTER_TEST(test_pic_ocw3_read_mode);
    REGISTER_TEST(test_pic_reset);
    REGISTER_TEST(test_pic_no_pending);
    REGISTER_TEST(test_pic_bus_integration);
}
