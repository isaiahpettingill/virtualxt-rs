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
// DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDERS OR CONTRIBUTORS BE LIABLE
// FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
// DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
// SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
// CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
// OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
// OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

#include "audio_mixer.h"
#include "vxt/sound_events.h"
#include "utils/utils.h"

// ── Constants ───────────────────────────────────────────────────────────

#define LED_TIMEOUT     3    // frames (~50 ms)

// Fan volume reduction: 1 = 100%, 2 = 50%, 4 = 25%, etc.
#define FAN_VOLUME_SCALE    2

// ── Sample bank (injected by frontend) ──────────────────────────────────

// Opaque pointer -- actual type is sample_entry_t from generated header.
typedef struct {
    const int16_t *data;
    uint32_t       length;
    uint8_t        distance;
} sample_entry_t;

static const sample_entry_t *sample_banks[SAMPLE_BANK_COUNT] = {NULL};
static int                   sample_counts[SAMPLE_BANK_COUNT] = {0};

// ── State ───────────────────────────────────────────────────────────────

static bool     mixer_enabled   = false;
static int      master_volume   = 100; // percent

// Fan idle loop.
static const int16_t *fan_data   = NULL;
static uint32_t       fan_length = 0;
static uint32_t       fan_position = 0;

// Sample-based seek voice (shared by floppy, HDD, and HostFS).
static bool     seek_voice_active = false;
static const int16_t *seek_data   = NULL;
static uint32_t seek_length       = 0;
static uint32_t seek_position     = 0;

// LED timeout.
static int      led_counter     = 0;

// Simple PRNG for HostFS fake distance.
static uint32_t prng_state      = 0x12345678;

// ── Helpers ─────────────────────────────────────────────────────────────

static inline uint32_t lcg_next(uint32_t *seed) {
    *seed = (*seed) * 1103515245u + 12345u;
    return *seed;
}

static inline int clamp16(int32_t v) {
    if (v > 32767) return 32767;
    if (v < -32768) return -32768;
    return (int)v;
}

// Weighted random distance for HostFS (1-40, shorter more common).
// Distribution: 1-10 (50%), 11-20 (30%), 21-40 (20%).
static int hostfs_fake_distance(void) {
    uint32_t r = lcg_next(&prng_state) % 100;
    int dist;
    if (r < 50) {
        // 1-10
        dist = 1 + (int)(lcg_next(&prng_state) % 10);
    } else if (r < 80) {
        // 11-20
        dist = 11 + (int)(lcg_next(&prng_state) % 10);
    } else {
        // 21-40
        dist = 21 + (int)(lcg_next(&prng_state) % 20);
    }
    return dist;
}

// ── Public API ──────────────────────────────────────────────────────────

void audio_mixer_init(void) {
    mixer_enabled   = false;
    master_volume   = 100;
    fan_data        = NULL;
    fan_length      = 0;
    fan_position    = 0;
    seek_voice_active = false;
    led_counter     = 0;
    prng_state      = 0x12345678;
}

void audio_mixer_register_samples(sample_bank_type_t type, const void *entries, int count) {
    if (type < SAMPLE_BANK_COUNT) {
        sample_banks[type]  = (const sample_entry_t *)entries;
        sample_counts[type] = count;
    }
}

void audio_mixer_register_fan(const int16_t *data, uint32_t length) {
    fan_data   = data;
    fan_length = length;
    fan_position = 0;
}

void audio_mixer_shutdown(void) {
    mixer_enabled = false;
}

void audio_mixer_reset(void) {
    fan_position     = 0;
    seek_voice_active = false;
    led_counter      = 0;
    prng_state       = 0x12345678;
}

void audio_mixer_set_enabled(bool enabled) {
    mixer_enabled = enabled;
}

void audio_mixer_set_volume(int percent) {
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    master_volume = percent;
}

static void trigger_seek(sample_bank_type_t bank, int distance) {
    if (!sample_banks[bank] || sample_counts[bank] <= 0) {
        // Fall back to floppy samples if specific bank empty.
        if (bank != SAMPLE_BANK_FLOPPY) {
            bank = SAMPLE_BANK_FLOPPY;
        }
        if (!sample_banks[bank] || sample_counts[bank] <= 0)
            return;
    }

    // Find the sample with the closest normalized distance.
    int best_idx = 0;
    int best_diff = 1000;
    for (int i = 0; i < sample_counts[bank]; i++) {
        int diff = (int)sample_banks[bank][i].distance - distance;
        if (diff < 0) diff = -diff;
        if (diff < best_diff) {
            best_diff = diff;
            best_idx = i;
        }
    }

    seek_voice_active = true;
    seek_data         = sample_banks[bank][best_idx].data;
    seek_length       = sample_banks[bank][best_idx].length;
    seek_position     = 0;
}

void audio_mixer_event(int event, int param) {
    switch (event) {
    case VXT_SOUND_FLOPPY_SEEK:
        if (mixer_enabled && !seek_voice_active)
            trigger_seek(SAMPLE_BANK_FLOPPY, param);
        led_counter = LED_TIMEOUT;
        break;

    case VXT_SOUND_HDD_SEEK:
        if (mixer_enabled && !seek_voice_active)
            trigger_seek(SAMPLE_BANK_HDD, param);
        led_counter = LED_TIMEOUT;
        break;

    case VXT_SOUND_HOSTFS_ACCESS:
        if (mixer_enabled && !seek_voice_active) {
            int dist = hostfs_fake_distance();
            trigger_seek(SAMPLE_BANK_HOSTFS, dist);
        }
        led_counter = LED_TIMEOUT;
        break;
    }
}

bool audio_mixer_led_active(void) {
    if (led_counter > 0) led_counter--;
    return led_counter > 0;
}

void audio_mixer_process(int16_t *stereo_buffer, int frames) {
    if (!mixer_enabled || master_volume <= 0)
        return;

    int vol = (master_volume * 65535) / 100;

    for (int i = 0; i < frames; i++) {
        int32_t l = (int32_t)stereo_buffer[i * 2];
        int32_t r = (int32_t)stereo_buffer[i * 2 + 1];

        // ── Fan idle loop ──
        if (fan_data && fan_length > 0) {
            int16_t s = fan_data[fan_position++];
            if (fan_position >= fan_length)
                fan_position = 0;

            int fan_scaled = (((int)s / FAN_VOLUME_SCALE) * vol) / 65535;
            l += fan_scaled;
            r += fan_scaled;
        }

        // ── Sample-based seek voice ──
        if (seek_voice_active) {
            if (seek_position < seek_length) {
                int16_t s = seek_data[seek_position++];
                int sample_scaled = ((int)s * vol) / 65535;
                l += sample_scaled;
                r += sample_scaled;
            } else {
                seek_voice_active = false;
            }
        }

        stereo_buffer[i * 2]     = (int16_t)clamp16(l);
        stereo_buffer[i * 2 + 1] = (int16_t)clamp16(r);
    }
}
