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

// Cycle-count lookup tables.
//
// The base table gives the execution-unit cycle cost for each primary opcode.
// A value of 0 means "dynamic -- handled by the exec handler".
// Group tables (F6, F7, FE, FF) give per-reg cycle overrides.
//
// Two CPU-specific base tables are provided: 8088 and V20.

#ifndef VXT_CPU_CYCLES_H
#define VXT_CPU_CYCLES_H

#include <stdint.h>

// Per-CPU base cycle table (256 entries, one per primary opcode).
// 0 = dynamic / handler-managed.
extern const uint16_t cpu_cycles_base_8088[256];
extern const uint16_t cpu_cycles_base_v20[256];

// Group instruction override tables (indexed by reg field 0-7).
// These REPLACE the base value (which is 0 for group opcodes).
extern const uint16_t cpu_cycles_f6[8];
extern const uint16_t cpu_cycles_f7[8];
extern const uint16_t cpu_cycles_fe[8];
extern const uint16_t cpu_cycles_ff[8];

// Apply the cycle count for the current instruction to cpu_state.ex_cycles.
// Must be called after decode_opcode() has fully populated the instruction
// struct (so opcode_byte, reg, cpu_type, etc. are known).
void cpu_cycles_apply(void);

#endif // VXT_CPU_CYCLES_H
