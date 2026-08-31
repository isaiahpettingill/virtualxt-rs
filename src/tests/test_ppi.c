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

// Intel 8255 PPI (Programmable Peripheral Interface) tests.

#include "tests/module.h"
#include "vxt/machine.h"
#include "modules/chipset/ppi.h"
#include "modules/chipset/pic.h"
#include "modules/chipset/pit.h"

// ── Helpers ─────────────────────────────────────────────────────────────

// Set up PPI with PIC and PIT on the bus.
static void setup_ppi(vxt_ppi_t **out_ppi, vxt_pic_t **out_pic, vxt_pit_t **out_pit) {
    vxt_machine_create();

    vxt_pic_t *pic = vxt_pic_create();
    vxt_register_peripheral(&pic->base, NULL);

    vxt_pit_t *pit = vxt_pit_create();
    vxt_register_peripheral(&pit->base, NULL);

    vxt_ppi_t *ppi = vxt_ppi_create();
    vxt_register_peripheral(&ppi->base, NULL);

    vxt_peripheral_install_all();

    pic_init_xt(&pic->base, true);

    *out_ppi = ppi;
    *out_pic = pic;
    *out_pit = pit;
}

// ── Tests ───────────────────────────────────────────────────────────────

static void test_ppi_create(void) {
    vxt_ppi_t *ppi = vxt_ppi_create();

    ASSERT_EQ(VXT_CLASS_PPI | VXT_CLASS_AUDIO, ppi->base.class);
    ASSERT(ppi->base.io_in != NULL);
    ASSERT(ppi->base.io_out != NULL);
    ASSERT_EQ(VXT_PPI_DEFAULT_SWITCHES, ppi->xt_switches);
    ASSERT(!ppi->spk_enabled);
    ASSERT_EQ(0, ppi->data_port);
}

static void test_ppi_switches_default(void) {
    vxt_ppi_t *ppi = vxt_ppi_create();

    ASSERT_EQ(0x2E, vxt_ppi_get_switches(ppi));
}

static void test_ppi_switches_set_get(void) {
    vxt_ppi_t *ppi = vxt_ppi_create();

    vxt_ppi_set_switches(ppi, 0x4D);
    ASSERT_EQ(0x4D, vxt_ppi_get_switches(ppi));
}

static void test_ppi_port62_low_nibble(void) {
    // When port 0x61 bit 3 is clear, port 0x62 returns low nibble of switches.
    vxt_ppi_t *ppi;
    vxt_pic_t *pic;
    vxt_pit_t *pit;
    setup_ppi(&ppi, &pic, &pit);

    vxt_ppi_set_switches(ppi, 0xAB);

    // Ensure bit 3 of port_61 is clear.
    ppi->port_61 &= ~0x08;

    uint8_t val = ppi->base.io_in(&ppi->base, 0x62);
    ASSERT_EQ(0x0B, val);  // low nibble of 0xAB

    vxt_machine_destroy();
}

static void test_ppi_port62_high_nibble(void) {
    // When port 0x61 bit 3 is set, port 0x62 returns high nibble of switches.
    vxt_ppi_t *ppi;
    vxt_pic_t *pic;
    vxt_pit_t *pit;
    setup_ppi(&ppi, &pic, &pit);

    vxt_ppi_set_switches(ppi, 0xAB);

    // Set bit 3 of port_61.
    ppi->port_61 |= 0x08;

    uint8_t val = ppi->base.io_in(&ppi->base, 0x62);
    ASSERT_EQ(0x0A, val);  // high nibble of 0xAB >> 4

    vxt_machine_destroy();
}

static void test_ppi_port61_refresh_toggle(void) {
    // Each read of port 0x61 toggles bit 4 (RAM refresh indicator).
    vxt_ppi_t *ppi;
    vxt_pic_t *pic;
    vxt_pit_t *pit;
    setup_ppi(&ppi, &pic, &pit);

    uint8_t v1 = ppi->base.io_in(&ppi->base, 0x61);
    uint8_t v2 = ppi->base.io_in(&ppi->base, 0x61);

    // Bit 4 should differ between consecutive reads.
    ASSERT_NEQ(v1 & 0x10, v2 & 0x10);

    vxt_machine_destroy();
}

static void test_ppi_speaker_enable(void) {
    vxt_ppi_t *ppi;
    vxt_pic_t *pic;
    vxt_pit_t *pit;
    setup_ppi(&ppi, &pic, &pit);

    // Speaker requires both bits 0 and 1 of port 0x61.
    ASSERT(!ppi->spk_enabled);

    // Set bit 0 only -- not enough.
    ppi->base.io_out(&ppi->base, 0x61, 0x01);
    ASSERT(!ppi->spk_enabled);

    // Set bit 1 only -- not enough.
    ppi->base.io_out(&ppi->base, 0x61, 0x02);
    ASSERT(!ppi->spk_enabled);

    // Set both bits 0 and 1 -- speaker enabled.
    ppi->base.io_out(&ppi->base, 0x61, 0x03);
    ASSERT(ppi->spk_enabled);

    // Clear bit 0 -- speaker disabled.
    ppi->base.io_out(&ppi->base, 0x61, 0x02);
    ASSERT(!ppi->spk_enabled);

    vxt_machine_destroy();
}

static void test_ppi_keyboard_scancode(void) {
    vxt_ppi_t *ppi;
    vxt_pic_t *pic;
    vxt_pit_t *pit;
    setup_ppi(&ppi, &pic, &pit);

    // Push a scancode.
    vxt_ppi_push_event(ppi, 0x1E);  // 'A' key press

    // Scancode is queued; timer callback drains it to data_port.
    ppi->base.timer(&ppi->base, 0, 0);

    // Read from port 0x60.
    uint8_t sc = ppi->base.io_in(&ppi->base, 0x60);
    ASSERT_EQ(0x1E, sc);

    vxt_machine_destroy();
}

static void test_ppi_audio_frequency(void) {
    vxt_ppi_t *ppi = vxt_ppi_create();

    vxt_ppi_set_audio_frequency(ppi, 44100);
    ASSERT_EQ(44100, ppi->audio_freq);
}

static void test_ppi_generate_sample_no_pit(void) {
    // Without a PIT, generate_sample should return 0.
    vxt_ppi_t *ppi = vxt_ppi_create();

    ppi->spk_enabled = true;
    vxt_ppi_set_audio_frequency(ppi, 44100);

    int16_t sample = vxt_ppi_generate_sample(ppi);
    ASSERT_EQ(0, sample);
}

static void test_ppi_generate_sample_disabled(void) {
    // With speaker disabled, generate_sample should return 0 even with a PIT.
    vxt_ppi_t *ppi;
    vxt_pic_t *pic;
    vxt_pit_t *pit;
    setup_ppi(&ppi, &pic, &pit);

    vxt_ppi_set_audio_frequency(ppi, 44100);

    // Configure PIT channel 2 with a nonzero reload.
    pit->channels[2].chdata = 1000;

    ASSERT(!ppi->spk_enabled);
    int16_t sample = vxt_ppi_generate_sample(ppi);
    ASSERT_EQ(0, sample);

    vxt_machine_destroy();
}

static void test_ppi_generate_sample_with_tone(void) {
    // With speaker enabled and PIT channel 2 configured, should get non-zero.
    vxt_ppi_t *ppi;
    vxt_pic_t *pic;
    vxt_pit_t *pit;
    setup_ppi(&ppi, &pic, &pit);

    vxt_ppi_set_audio_frequency(ppi, 44100);

    // Configure PIT channel 2 with a known reload value.
    pit->channels[2].chdata = 1000;

    // Enable speaker.
    ppi->base.io_out(&ppi->base, 0x61, 0x03);
    ASSERT(ppi->spk_enabled);

    // Generate several samples -- at least one should be non-zero.
    bool got_nonzero = false;
    for (int i = 0; i < 100; i++) {
        int16_t s = vxt_ppi_generate_sample(ppi);
        if (s != 0) {
            got_nonzero = true;
            break;
        }
    }
    ASSERT(got_nonzero);

    vxt_machine_destroy();
}

static void test_ppi_reset_preserves_switches(void) {
    vxt_ppi_t *ppi;
    vxt_pic_t *pic;
    vxt_pit_t *pit;
    setup_ppi(&ppi, &pic, &pit);

    vxt_ppi_set_switches(ppi, 0x55);
    vxt_ppi_set_audio_frequency(ppi, 22050);

    ppi->base.reset(&ppi->base);

    // Switches and audio_freq should survive reset.
    ASSERT_EQ(0x55, ppi->xt_switches);
    ASSERT_EQ(22050, ppi->audio_freq);

    // But transient state should be cleared.
    ASSERT(!ppi->spk_enabled);
    ASSERT_EQ(0, ppi->data_port);

    vxt_machine_destroy();
}

static void test_ppi_only_writes_port61(void) {
    // Writes to ports other than 0x61 should be ignored.
    vxt_ppi_t *ppi;
    vxt_pic_t *pic;
    vxt_pit_t *pit;
    setup_ppi(&ppi, &pic, &pit);

    uint8_t before = ppi->port_61;

    // Write to port 0x60 (should be ignored by PPI).
    ppi->base.io_out(&ppi->base, 0x60, 0xFF);

    // port_61 should not have changed.
    ASSERT_EQ(before, ppi->port_61);

    vxt_machine_destroy();
}

static void test_ppi_keyboard_queue_multiple(void) {
    // Multiple scancodes should be queued and delivered in order.
    vxt_ppi_t *ppi;
    vxt_pic_t *pic;
    vxt_pit_t *pit;
    setup_ppi(&ppi, &pic, &pit);

    vxt_ppi_push_event(ppi, 0x1E);  // 'A' press
    vxt_ppi_push_event(ppi, 0x9E);  // 'A' release
    vxt_ppi_push_event(ppi, 0x20);  // 'D' press

    ASSERT_EQ(3, ppi->kb_queue_count);

    // Drain queue one by one via timer.
    ppi->base.timer(&ppi->base, 0, 0);
    ASSERT_EQ(0x1E, ppi->data_port);
    ASSERT_EQ(2, ppi->kb_queue_count);

    ppi->base.timer(&ppi->base, 0, 0);
    ASSERT_EQ(0x9E, ppi->data_port);
    ASSERT_EQ(1, ppi->kb_queue_count);

    ppi->base.timer(&ppi->base, 0, 0);
    ASSERT_EQ(0x20, ppi->data_port);
    ASSERT_EQ(0, ppi->kb_queue_count);

    // Timer with empty queue is a no-op.
    ppi->base.timer(&ppi->base, 0, 0);
    ASSERT_EQ(0x20, ppi->data_port);

    vxt_machine_destroy();
}

static void test_ppi_keyboard_queue_drops_when_full(void) {
    // Queue should drop new events when at capacity.
    vxt_ppi_t *ppi;
    vxt_pic_t *pic;
    vxt_pit_t *pit;
    setup_ppi(&ppi, &pic, &pit);

    // Fill the queue.
    for (int i = 0; i < VXT_PPI_KB_QUEUE_SIZE; i++)
        vxt_ppi_push_event(ppi, (uint8_t)i);

    ASSERT_EQ(VXT_PPI_KB_QUEUE_SIZE, ppi->kb_queue_count);

    // One more event should be silently dropped.
    vxt_ppi_push_event(ppi, 0xFF);
    ASSERT_EQ(VXT_PPI_KB_QUEUE_SIZE, ppi->kb_queue_count);

    vxt_machine_destroy();
}

// ── Registration ────────────────────────────────────────────────────────

void register_ppi_tests(void) {
    REGISTER_TEST(test_ppi_create);
    REGISTER_TEST(test_ppi_switches_default);
    REGISTER_TEST(test_ppi_switches_set_get);
    REGISTER_TEST(test_ppi_port62_low_nibble);
    REGISTER_TEST(test_ppi_port62_high_nibble);
    REGISTER_TEST(test_ppi_port61_refresh_toggle);
    REGISTER_TEST(test_ppi_speaker_enable);
    REGISTER_TEST(test_ppi_keyboard_scancode);
    REGISTER_TEST(test_ppi_audio_frequency);
    REGISTER_TEST(test_ppi_generate_sample_no_pit);
    REGISTER_TEST(test_ppi_generate_sample_disabled);
    REGISTER_TEST(test_ppi_generate_sample_with_tone);
    REGISTER_TEST(test_ppi_reset_preserves_switches);
    REGISTER_TEST(test_ppi_only_writes_port61);
    REGISTER_TEST(test_ppi_keyboard_queue_multiple);
    REGISTER_TEST(test_ppi_keyboard_queue_drops_when_full);
}
