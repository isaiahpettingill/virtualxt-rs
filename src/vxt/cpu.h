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

#ifndef VXT_CPU_H
#define VXT_CPU_H

#include "vxt/common.h"
#include "vxt/peripheral.h"

// CPU step result.
typedef struct vxt_step {
    unsigned int cycles;
    bool         repeat;
    bool         div_zero;
    bool         undocumented; // An undocumented instruction was executed.
    bool         invalid;      // Instruction had no valid exec handler.
} vxt_step_t;

// Initialize the CPU with the given CPU type.
void vxt_cpu_init(vxt_cpu_type_t type);

// Reset the CPU to power-on state.
void vxt_cpu_reset(void);

// Execute a single instruction. Returns step result.
vxt_step_t vxt_cpu_step(void);

// Get a pointer to the CPU register file.
vxt_registers_t *vxt_cpu_registers(void);

// Charge extra execution cycles (used by peripherals via bus wait).
void vxt_cpu_exec_cycles(unsigned int cycles);

#endif // VXT_CPU_H
