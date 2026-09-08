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

// Private internal header shared between cpu.c, alu.c, div.c, cpu_v20.c,
// cpu_cycles.c, and cpu_remap.c. NOT part of the public API.

#ifndef VXT_CPU_INTERNAL_H
#define VXT_CPU_INTERNAL_H

#include "vxt/cpu.h"

// ── Constants ───────────────────────────────────────────────────────────

// Segment indices.
enum {
    SEG_EXTRA = 0,
    SEG_CODE  = 1,
    SEG_STACK = 2,
    SEG_DATA  = 3,
};

// ── Execution function pointer type ─────────────────────────────────────

typedef void (*exec_fn)(void);

// ── Shared state (defined in cpu.c) ─────────────────────────────────────



// Per-instruction decode state.
typedef struct {
    uint8_t  opcode_byte;
    bool     undocumented;
    exec_fn  exec;

    struct {
        unsigned size;
        uint16_t ip;     // IP at start of instruction (before prefixes)
    } stream;

    // ModR/M decode state.
    uint8_t  mod;        // mod field (0-3).
    uint8_t  reg;        // reg field (0-7).
    uint8_t  rm;         // rm field (0-7).
    uint16_t disp;       // Displacement (0/sign-extended byte/word).
    uint16_t ea_offset;  // Effective address offset.
    unsigned ea_cycles;  // EA calculation cycle cost.

    uint8_t  rep_prefix;       // 0 = none, 0xF2 = REPNE, 0xF3 = REPE, 0x64 = REPNC, 0x65 = REPC.
    uint8_t  ib;        // Decoded immediate byte operand.
    uint16_t iw1;       // Decoded immediate word operand.
    uint16_t iw2;       // Second immediate word (CALL/JMP far).
    uint8_t  reg_gen;   // Decoded general register target (0-7).
    int      reg_seg;   // Decoded segment register target (SEG_*).
} cpu_instruction_t;



// Persistent CPU state across instructions.
typedef struct {
    unsigned ex_cycles;
    unsigned bu_cycles;
    int      base_ds;
    int      base_ss;
    bool     flush;
    bool     halt;
    bool     trap;
    bool     div_zero;
    bool     invert_quotient;
    uint16_t reserved_flags;  // always-set bits in FLAGS register
    uint8_t  shift_count;     // Shift/rotate count for D0-D3
    vxt_cpu_type_t cpu_type;  // CPU type: 8088 or V20.

    // Prefetch queue (circular buffer).
    uint8_t  pq_data[VXT_PREFETCH_QUEUE_SIZE];
    unsigned pq_head;
    unsigned pq_len;
} cpu_state_t;

#include "vxt/context.h"
#define registers (vxt_context_current()->regs)
#define instruction (vxt_context_current()->decode)
#define cpu_state (vxt_context_current()->execution)

// ── Parity table (defined in cpu.c) ────────────────────────────────────

extern const bool parity_table[256];

// ── Flag helpers (defined in cpu.c) ─────────────────────────────────────

void set_flag(uint16_t mask, bool cond);
void set_psz_flags_b(uint8_t v);
void set_psz_flags_w(uint16_t v);

// ── ModR/M load/store helpers (defined in cpu.c) ────────────────────────

uint8_t  load_eb(void);
uint16_t load_ew(void);
uint16_t load_rw(void);
void     store_eb(uint8_t v);
void     store_ew(uint16_t v);
void     store_rw(uint16_t v);

// ── Segment / bus helpers (defined in cpu.c) ────────────────────────────

int      get_ea_segment(void);
void     write_segment_byte(int seg, uint16_t offset, uint8_t data);
void     write_segment_word(int seg, uint16_t offset, uint16_t data);
uint8_t  read_segment_byte(int seg, uint16_t offset);
uint16_t read_segment_word(int seg, uint16_t offset);

// ── Stack helpers (defined in cpu.c) ────────────────────────────────────

void     stack_push(uint16_t data);
uint16_t stack_pop(void);

// ── Cycle helpers (defined in cpu.c) ────────────────────────────────────

void     mem_cycles(unsigned penalty);

// ── String op index helpers (defined in cpu.c) ──────────────────────────

void     update_si(uint16_t delta);
void     update_di(uint16_t delta);

// ── Shift/rotate helpers (defined in cpu.c) ─────────────────────────────

void     do_shift_eb(void);
void     do_shift_ew(void);

// ── Interrupt dispatch (defined in cpu.c) ───────────────────────────────

void trigger_interrupt(uint8_t vector);

// ── ALU primitives (defined in alu.c) ───────────────────────────────────

uint16_t alu_imul_186_w(uint16_t a, uint16_t b);

uint8_t  alu_add_b(uint8_t a, uint8_t b);
uint16_t alu_add_w(uint16_t a, uint16_t b);
uint8_t  alu_adc_b(uint8_t a, uint8_t b);
uint16_t alu_adc_w(uint16_t a, uint16_t b);
uint8_t  alu_sub_b(uint8_t a, uint8_t b);
uint16_t alu_sub_w(uint16_t a, uint16_t b);
uint8_t  alu_sbb_b(uint8_t a, uint8_t b);
uint16_t alu_sbb_w(uint16_t a, uint16_t b);
uint8_t  alu_and_b(uint8_t a, uint8_t b);
uint16_t alu_and_w(uint16_t a, uint16_t b);
uint8_t  alu_or_b(uint8_t a, uint8_t b);
uint16_t alu_or_w(uint16_t a, uint16_t b);
uint8_t  alu_xor_b(uint8_t a, uint8_t b);
uint16_t alu_xor_w(uint16_t a, uint16_t b);

// ── INC / DEC helpers (defined in alu.c) ────────────────────────────────

uint8_t  alu_inc_b(uint8_t a);
uint8_t  alu_dec_b(uint8_t a);
uint16_t alu_inc_w(uint16_t a);
uint16_t alu_dec_w(uint16_t a);

// ── Shift / rotate helpers (defined in alu.c) ───────────────────────────

uint8_t  alu_rol_b(uint8_t v, uint8_t count);
uint16_t alu_rol_w(uint16_t v, uint8_t count);
uint8_t  alu_ror_b(uint8_t v, uint8_t count);
uint16_t alu_ror_w(uint16_t v, uint8_t count);
uint8_t  alu_rcl_b(uint8_t v, uint8_t count);
uint16_t alu_rcl_w(uint16_t v, uint8_t count);
uint8_t  alu_rcr_b(uint8_t v, uint8_t count);
uint16_t alu_rcr_w(uint16_t v, uint8_t count);
uint8_t  alu_shl_b(uint8_t v, uint8_t count);
uint16_t alu_shl_w(uint16_t v, uint8_t count);
uint8_t  alu_shr_b(uint8_t v, uint8_t count);
uint16_t alu_shr_w(uint16_t v, uint8_t count);
uint8_t  alu_sar_b(uint8_t v, uint8_t count);
uint16_t alu_sar_w(uint16_t v, uint8_t count);

// ── DIV/IDIV exec handlers (defined in div.c) ──────────────────────────

void exec_f6_div_eb(void);
void exec_f6_idiv_eb(void);
void exec_f7_div_ew(void);
void exec_f7_idiv_ew(void);

// ── Opcode remap (defined in cpu_remap.c) ───────────────────────────────

void cpu_apply_remap(uint8_t *opcode, bool *undocumented);

// ── V20 extended opcode handlers ────────────────────────────────────────

void exec_ext_test1_cl_b(void);
void exec_ext_test1_cl_w(void);
void exec_ext_clr1_cl_b(void);
void exec_ext_clr1_cl_w(void);
void exec_ext_set1_cl_b(void);
void exec_ext_set1_cl_w(void);
void exec_ext_not1_cl_b(void);
void exec_ext_not1_cl_w(void);
void exec_ext_test1_imm_b(void);
void exec_ext_test1_imm_w(void);
void exec_ext_clr1_imm_b(void);
void exec_ext_clr1_imm_w(void);
void exec_ext_set1_imm_b(void);
void exec_ext_set1_imm_w(void);
void exec_ext_not1_imm_b(void);
void exec_ext_not1_imm_w(void);
void exec_ext_add4s(void);
void exec_ext_sub4s(void);
void exec_ext_cmp4s(void);
void exec_ext_rol4(void);
void exec_ext_ror4(void);
void exec_ext_ins(void);
void exec_ext_ext(void);
void exec_ext_ins_imm(void);
void exec_ext_ext_imm(void);

// ── V20 single-byte opcode handlers (defined in cpu_v20.c) ──────────────

void exec_v20_pusha(void);
void exec_v20_popa(void);
void exec_v20_bound(void);
void exec_v20_push_iw(void);
void exec_v20_push_ib(void);
void exec_v20_imul_rw_ew_iw(void);
void exec_v20_imul_rw_ew_ib(void);
void exec_v20_insb(void);
void exec_v20_insw(void);
void exec_v20_outsb(void);
void exec_v20_outsw(void);
void exec_v20_enter(void);
void exec_v20_leave(void);
void exec_v20_shift_eb_ib(void);
void exec_v20_shift_ew_ib(void);

#endif // VXT_CPU_INTERNAL_H
