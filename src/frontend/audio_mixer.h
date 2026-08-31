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

#ifndef AUDIO_MIXER_H
#define AUDIO_MIXER_H

#include <stdint.h>
#include <stdbool.h>

// Frontend-only audio mixer for artificial PC sound effects (fan noise, drive
// sounds).  These are mixed on top of emulated hardware audio (PC speaker).
//
// The mixer receives discrete events from core peripherals (disk, hostfs) and
// synthesises procedural audio.  It is entirely freestanding.

// Initialize the mixer.  Must be called once before use.
void audio_mixer_init(void);

// Shut down the mixer and release any resources.
void audio_mixer_shutdown(void);

// Reset mixer state (sample positions, LED, PRNG seed).
void audio_mixer_reset(void);

// Enable or disable the mixer.  When disabled, process() is a no-op.
void audio_mixer_set_enabled(bool enabled);

// Set the master volume for artificial effects (0-100).  Does not affect the
// PC speaker signal already in the buffer passed to process().
void audio_mixer_set_volume(int percent);

// Process one frame of audio.  The caller must fill stereo_buffer with the
// PC speaker signal (or silence) before calling.  The mixer adds artificial
// effects in-place.
void audio_mixer_process(int16_t *stereo_buffer, int frames);

// Sample bank types for different drive kinds.
typedef enum {
    SAMPLE_BANK_FLOPPY,
    SAMPLE_BANK_HDD,
    SAMPLE_BANK_HOSTFS,
    SAMPLE_BANK_COUNT
} sample_bank_type_t;

// Register sample data for a specific drive type.
// The entries array must remain valid for the lifetime of the mixer.
void audio_mixer_register_samples(sample_bank_type_t type, const void *entries, int count);

// Register the fan idle loop sample.
void audio_mixer_register_fan(const int16_t *data, uint32_t length);

// Feed a sound event from a core peripheral.
// See src/vxt/sound_events.h for event IDs.
void audio_mixer_event(int event, int param);

// Query whether the disk activity LED should be on.  The mixer internally
// tracks a small timeout after the last disk event.
bool audio_mixer_led_active(void);

#endif // AUDIO_MIXER_H
