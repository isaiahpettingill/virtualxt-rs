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

#ifndef VXT_COMMON_H
#define VXT_COMMON_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

// Main oscillator frequency (14.31818 MHz).
#define VXT_MAIN_OSCILLATOR 14318180

// Default CPU frequency: main oscillator / 3 (~4.77 MHz).
#define VXT_DEFAULT_CPU_FREQUENCY (VXT_MAIN_OSCILLATOR / 3)

// Maximum number of peripherals.
#define VXT_MAX_PERIPHERALS 64

// Maximum number of registered timers.
#define VXT_MAX_TIMERS 256

// Main memory size (1 MB).
#define VXT_MAIN_MEMORY_SIZE 0x100000

// Prefetch queue size (4 bytes for 8088).
#define VXT_PREFETCH_QUEUE_SIZE 4

// Reserved flag bits: bits 12-15 always read as 1 (8088 and V20).
#define VXT_FLAG_RESERVED_HIGH 0xF000

// Bus cycles per prefetch byte fetch (8088 BIU timing).
#define VXT_CYCLES_PER_FETCH 2

// Convert segment:offset to 20-bit linear address.
static inline uint32_t vxt_linear_address(uint16_t seg, uint16_t off) {
    return (uint32_t)seg * 0x10 + (uint32_t)off;
}

#endif // VXT_COMMON_H
