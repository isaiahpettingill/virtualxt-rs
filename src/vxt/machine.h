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

#ifndef VXT_MACHINE_H
#define VXT_MACHINE_H

#include "vxt/common.h"
#include "vxt/peripheral.h"
#include "vxt/cpu.h"

// Create the machine (resets peripheral manager, sets up default peripheral).
bool vxt_machine_create(void);

// Initialize all peripherals and the CPU. Returns false on failure.
bool vxt_machine_init(vxt_cpu_type_t cpu_type);

// Reset all peripherals and the CPU. Returns false on failure.
bool vxt_machine_reset(void);

// Destroy the machine and all peripherals.
void vxt_machine_destroy(void);

// Execute at least `cycles` worth of instructions. The returned result
// OR-accumulates `undocumented`/`invalid` across all instructions, while
// `repeat`, `div_zero`, and `cycles` describe the last one executed.
vxt_step_t vxt_machine_step(unsigned int cycles);

// Get the current CPU frequency.
unsigned int vxt_machine_frequency(void);

// Set the current CPU frequency.
void vxt_machine_set_frequency(unsigned int freq);

// Get a pointer to the CPU register file (convenience wrapper).
vxt_registers_t *vxt_machine_registers(void);

// Broadcast a configuration key-value pair to all peripherals.
// If section is "machine", handles built-in keys (e.g. cpu_frequency).
// Otherwise forwards to every peripheral's config callback.
// Returns true if any peripheral accepted the pair, or if it was a
// machine-level key.
bool vxt_machine_configure(const char *section, const char *key, const char *value);

#endif // VXT_MACHINE_H
