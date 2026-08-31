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

#include "modules/chipset/ppi.h"
#include "utils/utils.h"

// ── PPI callbacks ───────────────────────────────────────────────────────

static bool ppi_install(vxt_peripheral_t *self) {
    vxt_ppi_t *ppi = (vxt_ppi_t *)self;
    vxt_register_io_range(self, 0x60, 0x63);

    // Keyboard event timer: drain queue every 1 ms.
    vxt_register_timer(self, 1000);

    // Find PIT peripheral for speaker tone generation.
    vxt_peripheral_t *pit_p = vxt_peripheral_find_class(VXT_CLASS_PIT);
    if (pit_p)
        ppi->pit = (vxt_pit_t *)pit_p;

    return true;
}

static const char *ppi_name(vxt_peripheral_t *self) {
    (void)self;
    return "PPI (Intel 8255)";
}

static void ppi_timer(vxt_peripheral_t *self, vxt_timer_id_t id, unsigned int cycles) {
    (void)id; (void)cycles;
    vxt_ppi_t *ppi = (vxt_ppi_t *)self;

    if (!ppi->kb_queue_count)
        return;

    ppi->data_port = ppi->kb_queue[ppi->kb_head];
    ppi->kb_head = (ppi->kb_head + 1) % VXT_PPI_KB_QUEUE_SIZE;
    ppi->kb_queue_count--;

    vxt_bus_interrupt(1);  // IRQ1 -- keyboard
}

static bool ppi_reset(vxt_peripheral_t *self) {
    vxt_ppi_t *ppi = (vxt_ppi_t *)self;
    // Preserve configuration that survives reset.
    uint8_t          switches   = ppi->xt_switches;
    unsigned int     audio_freq = ppi->audio_freq;
    vxt_pit_t       *pit        = ppi->pit;

    vxt_peripheral_zero_state(self, sizeof(*ppi));
    ppi->xt_switches = switches;
    ppi->audio_freq  = audio_freq;
    ppi->pit         = pit;
    return true;
}

static uint8_t ppi_io_in(vxt_peripheral_t *self, uint16_t port) {
    vxt_ppi_t *ppi = (vxt_ppi_t *)self;
    switch (port) {
    case 0x60:
        return ppi->data_port;

    case 0x61:
        // Toggle refresh bit (bit 4) on each read.
        ppi->port_61 ^= 0x10;
        return ppi->port_61;
    case 0x62:
        // XT switches: bit 3 of port 0x61 selects high/low nibble.
        return (ppi->port_61 & 0x08)
            ? (ppi->xt_switches >> 4)
            : (ppi->xt_switches & 0x0F);
    default:
        return 0xFF; // open bus
    }
}

static void ppi_io_out(vxt_peripheral_t *self, uint16_t port, uint8_t data) {
    vxt_ppi_t *ppi = (vxt_ppi_t *)self;
    if (port != 0x61)
        return;

    // Speaker enable: both bits 0 and 1 must be set.
    bool enable = (data & 3) == 3;
    if (enable != ppi->spk_enabled) {
        ppi->spk_enabled      = enable;
        ppi->spk_sample_index = 0;
    }

    ppi->port_61 = data;
}

// ── Config callback ─────────────────────────────────────────────────────

// Handles "chipset" section keys: set_switches, set_audio_frequency.
static bool ppi_config(vxt_peripheral_t *self, const char *section,
                       const char *key, const char *value) {
    vxt_ppi_t *ppi = (vxt_ppi_t *)self;

    if (utils_strcmp(section, "chipset") != 0)
        return false;

    if (utils_strcmp(key, "set_switches") == 0) {
        uint8_t sw = (uint8_t)utils_strtoul(value, NULL, 0);
        ppi->xt_switches = sw;
        return true;
    }

    if (utils_strcmp(key, "set_audio_frequency") == 0) {
        unsigned long freq = utils_strtoul(value, NULL, 0);
        ppi->audio_freq = (unsigned int)freq;
        return true;
    }

    return false;
}

// ── Public API ──────────────────────────────────────────────────────────

vxt_ppi_t *vxt_ppi_create(void) {
    vxt_ppi_t *ppi = (vxt_ppi_t *)vxt_allocate_peripheral(sizeof(vxt_ppi_t));
    ppi->xt_switches = VXT_PPI_DEFAULT_SWITCHES;
    ppi->base = (vxt_peripheral_t){
        .class   = VXT_CLASS_PPI | VXT_CLASS_AUDIO,
        .install = ppi_install,
        .reset   = ppi_reset,
        .config  = ppi_config,
        .name    = ppi_name,
        .timer   = ppi_timer,
        .io_in   = ppi_io_in,
        .io_out  = ppi_io_out,
    };
    return ppi;
}

void vxt_ppi_set_switches(vxt_ppi_t *ppi, uint8_t switches) {
    ppi->xt_switches = switches;
}

uint8_t vxt_ppi_get_switches(const vxt_ppi_t *ppi) {
    return ppi->xt_switches;
}

void vxt_ppi_set_video_switches(vxt_ppi_t *ppi, bool monochrome) {
    // Bits 5:4 of XT switches: 00 = EGA/VGA, 11 = monochrome 80x25.
    ppi->xt_switches = (uint8_t)((ppi->xt_switches & 0xCF) | (monochrome ? 0x30 : 0));
}

void vxt_ppi_set_audio_frequency(vxt_ppi_t *ppi, unsigned int freq) {
    ppi->audio_freq = freq;
}

void vxt_ppi_push_event(vxt_ppi_t *ppi, uint8_t scancode) {
    if (ppi->kb_queue_count >= VXT_PPI_KB_QUEUE_SIZE)
        return;
    unsigned int tail = (ppi->kb_head + ppi->kb_queue_count) % VXT_PPI_KB_QUEUE_SIZE;
    ppi->kb_queue[tail] = scancode;
    ppi->kb_queue_count++;
}

int16_t vxt_ppi_generate_sample(vxt_ppi_t *ppi) {
    if (!ppi->pit)
        return 0;

    double tone_hz = vxt_pit_get_frequency(ppi->pit, 2);
    if (!ppi->spk_enabled || tone_hz <= 0.0)
        return 0;

    int64_t square_wave_period = (int64_t)((double)ppi->audio_freq / tone_hz);
    int64_t half = square_wave_period / 2;
    if (half == 0)
        return 0;

    ppi->spk_sample_index++;
    return ((ppi->spk_sample_index / half) % 2)
        ? VXT_PPI_TONE_VOLUME
        : -VXT_PPI_TONE_VOLUME;
}
