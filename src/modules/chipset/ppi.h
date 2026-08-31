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

#ifndef VXT_PPI_H
#define VXT_PPI_H

#include "modules/chipset/pit.h"

// PPI peripheral: Intel 8255 Programmable Peripheral Interface.
// Handles keyboard data (port 0x60), control/speaker (port 0x61),
// XT DIP switches (port 0x62), and PC speaker square-wave generation.

#define VXT_PPI_DEFAULT_SWITCHES 0x2E  // 640K, 80-col CGA, 1 floppy, no FPU
#define VXT_PPI_TONE_VOLUME      8192
#define VXT_PPI_KB_QUEUE_SIZE    16

typedef struct {
    vxt_peripheral_t base;             // must be at offset 0
    uint8_t          data_port;        // keyboard scancode (port 0x60)
    uint8_t          port_61;          // control register (port 0x61)
    uint8_t          xt_switches;      // XT DIP switch byte
    bool             spk_enabled;      // speaker output active
    int64_t          spk_sample_index; // speaker square wave position
    unsigned int     audio_freq;       // host audio sample rate (Hz)
    vxt_pit_t       *pit;              // PIT reference (for speaker tone)

    // Keyboard event queue (ring buffer) -- prevents scancode loss
    // during rapid input.
    uint8_t          kb_queue[VXT_PPI_KB_QUEUE_SIZE];
    unsigned int     kb_head;          // next pop position
    unsigned int     kb_queue_count;   // entries in queue
} vxt_ppi_t;

// Allocate and initialize a PPI peripheral with default XT switches (0x2E).
vxt_ppi_t *vxt_ppi_create(void);

// Set/get XT DIP switch byte.
void    vxt_ppi_set_switches(vxt_ppi_t *ppi, uint8_t switches);
uint8_t vxt_ppi_get_switches(const vxt_ppi_t *ppi);

// Set the video-adapter bits (5:4) of the XT DIP switches:
// monochrome = 11 (80x25 mono), color = 00 (EGA/VGA).
void    vxt_ppi_set_video_switches(vxt_ppi_t *ppi, bool monochrome);

// Set host audio sample rate for speaker square-wave generation.
void vxt_ppi_set_audio_frequency(vxt_ppi_t *ppi, unsigned int freq);

// Push a keyboard scancode event (XT scan code set 1).
// Bit 7 set = key release, clear = key press.
void vxt_ppi_push_event(vxt_ppi_t *ppi, uint8_t scancode);

// Generate one audio sample for the PC speaker.
// Returns a signed 16-bit PCM sample.
int16_t vxt_ppi_generate_sample(vxt_ppi_t *ppi);

#endif // VXT_PPI_H
