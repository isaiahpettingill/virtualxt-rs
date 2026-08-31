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

// NEC V20-specific instruction execution handlers.
// These are called from the opcode decode switch in cpu.c when the CPU is
// configured for V20 mode (cpu_state.cpu_type == VXT_CPU_V20).
//
// Contains both single-byte V20 opcodes (0x60-0x6F, 0xC0-C1, 0xC8-C9)
// and two-byte extended opcodes (0x0F prefix).

#include "cpu_internal.h"

// ══════════════════════════════════════════════════════════════════════════
// Single-byte V20 opcodes
// ══════════════════════════════════════════════════════════════════════════

// ── PUSHA (0x60) ────────────────────────────────────────────────────────

void exec_v20_pusha(void) {
    uint16_t original_sp = registers.sp;
    stack_push(registers.ax);
    stack_push(registers.cx);
    stack_push(registers.dx);
    stack_push(registers.bx);
    stack_push(original_sp);
    stack_push(registers.bp);
    stack_push(registers.si);
    stack_push(registers.di);
}

// ── POPA (0x61) ─────────────────────────────────────────────────────────

void exec_v20_popa(void) {
    registers.di = stack_pop();
    registers.si = stack_pop();
    registers.bp = stack_pop();
    stack_pop(); // discard SP
    registers.bx = stack_pop();
    registers.dx = stack_pop();
    registers.cx = stack_pop();
    registers.ax = stack_pop();
}

// ── BOUND (0x62) ────────────────────────────────────────────────────────

void exec_v20_bound(void) {
    int16_t idx = (int16_t)load_rw();
    int ea_seg = get_ea_segment();

    uint16_t lower = read_segment_word(ea_seg, instruction.ea_offset);
    uint16_t upper = read_segment_word(ea_seg,
        (uint16_t)(instruction.ea_offset + 2));

    cpu_state.ex_cycles += 35;

    if (idx < (int16_t)lower || idx > (int16_t)upper) {
        trigger_interrupt(5); // BOUND range exceeded
    }
}

// ── PUSH iw (0x68) ──────────────────────────────────────────────────────

void exec_v20_push_iw(void) {
    stack_push(instruction.iw1);
}

// ── IMUL rw,ew,iw (0x69) ────────────────────────────────────────────────

void exec_v20_imul_rw_ew_iw(void) {
    store_rw(alu_imul_186_w(load_ew(), instruction.iw1));
}

// ── PUSH ib (0x6A) ──────────────────────────────────────────────────────

void exec_v20_push_ib(void) {
    stack_push((uint16_t)(int16_t)(int8_t)instruction.ib);
}

// ── IMUL rw,ew,ib (0x6B) ────────────────────────────────────────────────

void exec_v20_imul_rw_ew_ib(void) {
    store_rw(alu_imul_186_w(load_ew(),
        (uint16_t)(int16_t)(int8_t)instruction.ib));
}

// ── INSB (0x6C) ─────────────────────────────────────────────────────────

void exec_v20_insb(void) {
    uint8_t data = vxt_bus_io_in(registers.dx);
    write_segment_byte(SEG_EXTRA, registers.di, data);
    update_di(1);
}

// ── INSW (0x6D) ─────────────────────────────────────────────────────────

void exec_v20_insw(void) {
    uint8_t lo = vxt_bus_io_in(registers.dx);
    uint8_t hi = vxt_bus_io_in((uint16_t)(registers.dx + 1));
    write_segment_word(SEG_EXTRA, registers.di, ((uint16_t)hi << 8) | lo);
    update_di(2);
}

// ── OUTSB (0x6E) ────────────────────────────────────────────────────────

void exec_v20_outsb(void) {
    uint8_t data = read_segment_byte(cpu_state.base_ds, registers.si);
    vxt_bus_io_out(registers.dx, data);
    update_si(1);
}

// ── OUTSW (0x6F) ────────────────────────────────────────────────────────

void exec_v20_outsw(void) {
    uint16_t data = read_segment_word(cpu_state.base_ds, registers.si);
    vxt_bus_io_out(registers.dx, (uint8_t)(data & 0xFF));
    vxt_bus_io_out((uint16_t)(registers.dx + 1), (uint8_t)(data >> 8));
    update_si(2);
}

// ── ENTER iw,ib (0xC8) ──────────────────────────────────────────────────

void exec_v20_enter(void) {
    stack_push(registers.bp);
    uint16_t old_bp = registers.bp;
    uint16_t old_sp = registers.sp;

    cpu_state.ex_cycles += 15;

    uint8_t level = instruction.ib & 0x1F;
    if (level > 0) {
        while (--level != 0) {
            old_bp -= 2;
            stack_push(read_segment_word(SEG_STACK, old_bp));
            cpu_state.ex_cycles += 16;
        }
        stack_push(old_sp);
    }

    registers.sp -= instruction.iw1;
    registers.bp = old_sp;
}

// ── LEAVE (0xC9) ────────────────────────────────────────────────────────

void exec_v20_leave(void) {
    registers.sp = registers.bp;
    registers.bp = stack_pop();
}

// ── Shift by immediate helpers (0xC0 / 0xC1) ────────────────────────────

void exec_v20_shift_eb_ib(void) {
    do_shift_eb();
    // V20: shift by immediate is ~reg=5+2n, mem=10+EA+2n.
    cpu_state.ex_cycles += 2 * cpu_state.shift_count;
    mem_cycles(5);
}

void exec_v20_shift_ew_ib(void) {
    do_shift_ew();
    cpu_state.ex_cycles += 2 * cpu_state.shift_count;
    mem_cycles(5);
}

// ══════════════════════════════════════════════════════════════════════════
// Two-byte extended opcodes (0x0F prefix)
// ══════════════════════════════════════════════════════════════════════════

// ── Bit manipulation helpers ────────────────────────────────────────────

static inline uint16_t read_ea_bit_b(void) {
    if (instruction.mod == 3)
        return (uint16_t)load_rw();
    return (uint16_t)load_eb();
}

static inline uint16_t read_ea_bit_w(void) {
    if (instruction.mod == 3)
        return load_rw();
    return load_ew();
}

static inline void write_ea_bit_b(uint16_t v) {
    if (instruction.mod == 3)
        store_rw(v);
    else
        store_eb((uint8_t)v);
}

static inline void write_ea_bit_w(uint16_t v) {
    if (instruction.mod == 3)
        store_rw(v);
    else
        store_ew(v);
}

// ── Bit manipulation (TEST1/CLR1/SET1/NOT1) ─────────────────────────────

enum { BITOP_TEST1, BITOP_CLR1, BITOP_SET1, BITOP_NOT1 };

static void do_bitop(unsigned op, bool word, bool imm) {
    uint16_t v = word ? read_ea_bit_w() : read_ea_bit_b();
    uint8_t index = imm
        ? (instruction.ib & (word ? 0x0F : 0x07))
        : (registers.cl  & (word ? 0x0F : 0x07));
    uint16_t mask = (uint16_t)(1u << index);

    if (op == BITOP_TEST1) {
        set_flag(VXT_FLAG_ZERO, (v & mask) == 0);
    } else {
        switch (op) {
        case BITOP_CLR1: v &= ~mask; break;
        case BITOP_SET1: v |= mask;  break;
        default:         v ^= mask;  break;  // BITOP_NOT1
        }
        if (word)
            write_ea_bit_w(v);
        else
            write_ea_bit_b(v);
    }

    cpu_state.ex_cycles += word ? 22 : 16;
    mem_cycles(word ? 20 : 14);
}

void exec_ext_test1_cl_b(void)  { do_bitop(BITOP_TEST1, false, false); }
void exec_ext_test1_cl_w(void)  { do_bitop(BITOP_TEST1, true,  false); }
void exec_ext_clr1_cl_b(void)   { do_bitop(BITOP_CLR1,  false, false); }
void exec_ext_clr1_cl_w(void)   { do_bitop(BITOP_CLR1,  true,  false); }
void exec_ext_set1_cl_b(void)   { do_bitop(BITOP_SET1,  false, false); }
void exec_ext_set1_cl_w(void)   { do_bitop(BITOP_SET1,  true,  false); }
void exec_ext_not1_cl_b(void)   { do_bitop(BITOP_NOT1,  false, false); }
void exec_ext_not1_cl_w(void)   { do_bitop(BITOP_NOT1,  true,  false); }
void exec_ext_test1_imm_b(void) { do_bitop(BITOP_TEST1, false, true); }
void exec_ext_test1_imm_w(void) { do_bitop(BITOP_TEST1, true,  true); }
void exec_ext_clr1_imm_b(void)  { do_bitop(BITOP_CLR1,  false, true); }
void exec_ext_clr1_imm_w(void)  { do_bitop(BITOP_CLR1,  true,  true); }
void exec_ext_set1_imm_b(void)  { do_bitop(BITOP_SET1,  false, true); }
void exec_ext_set1_imm_w(void)  { do_bitop(BITOP_SET1,  true,  true); }
void exec_ext_not1_imm_b(void)  { do_bitop(BITOP_NOT1,  false, true); }
void exec_ext_not1_imm_w(void)  { do_bitop(BITOP_NOT1,  true,  true); }

// ── ADD4S / SUB4S / CMP4S ──────────────────────────────────────────────
//
// Packed BCD string operations.  CL = number of packed digits (1-254 even).
// Source = DS:SI (overridable), Destination = ES:DI.
// Result stored in destination.  ZF/CF updated.
// SI, DI, CL are NOT modified.

static void do_bcd_string(bool subtract, bool compare_only) {
    uint8_t count = registers.cl;
    if (count == 0 || count > 254) {
        // Invalid count: internal counter underflows to 65535.
        // For now, treat as no-op to avoid destroying memory.
        cpu_state.ex_cycles += 10;
        return;
    }

    bool carry = false;
    bool zero = true;
    uint16_t src_off = registers.si;
    uint16_t dst_off = registers.di;

    for (uint8_t i = 0; i < count; i += 2) {
        uint8_t src_byte = read_segment_byte(cpu_state.base_ds, src_off);
        uint8_t dst_byte = read_segment_byte(SEG_EXTRA, dst_off);

        uint8_t src_lo = src_byte & 0x0F;
        uint8_t src_hi = (src_byte >> 4) & 0x0F;
        uint8_t dst_lo = dst_byte & 0x0F;
        uint8_t dst_hi = (dst_byte >> 4) & 0x0F;

        // Process low nibble first (little-endian digit order)
        uint8_t result_lo;
        if (subtract) {
            int8_t diff = (int8_t)dst_lo - (int8_t)src_lo - (carry ? 1 : 0);
            if (diff < 0) {
                diff += 10;
                carry = true;
            } else {
                carry = false;
            }
            result_lo = (uint8_t)diff;
        } else {
            uint8_t sum = dst_lo + src_lo + (carry ? 1 : 0);
            if (sum >= 10) {
                sum -= 10;
                carry = true;
            } else {
                carry = false;
            }
            result_lo = sum;
        }
        if (result_lo != 0) zero = false;

        // Process high nibble
        uint8_t result_hi;
        if (subtract) {
            int8_t diff = (int8_t)dst_hi - (int8_t)src_hi - (carry ? 1 : 0);
            if (diff < 0) {
                diff += 10;
                carry = true;
            } else {
                carry = false;
            }
            result_hi = (uint8_t)diff;
        } else {
            uint8_t sum = dst_hi + src_hi + (carry ? 1 : 0);
            if (sum >= 10) {
                sum -= 10;
                carry = true;
            } else {
                carry = false;
            }
            result_hi = sum;
        }
        if (result_hi != 0) zero = false;

        if (!compare_only) {
            write_segment_byte(SEG_EXTRA, dst_off,
                               (uint8_t)((result_hi << 4) | result_lo));
        }

        src_off += 1;
        dst_off += 1;
    }

    set_flag(VXT_FLAG_ZERO, zero);
    set_flag(VXT_FLAG_CARRY, carry);
    cpu_state.ex_cycles += 10 + count * 22; // Approximate
}

void exec_ext_add4s(void) { do_bcd_string(false, false); }
void exec_ext_sub4s(void) { do_bcd_string(true, false); }
void exec_ext_cmp4s(void) { do_bcd_string(true, true); }

// ── ROL4 / ROR4 ─────────────────────────────────────────────────────────
//
// Rotate one nibble through the lower 4 bits of AL.
// Upper 4 bits of AL are left undefined.

void exec_ext_rol4(void) {
    uint8_t v = load_eb();
    uint8_t al_lo = registers.al & 0x0F;
    uint8_t new_al = (uint8_t)((v >> 4) & 0x0F);
    uint8_t new_v = (uint8_t)((v << 4) | al_lo);
    store_eb(new_v);
    registers.al = (registers.al & 0xF0) | new_al;
    cpu_state.ex_cycles += 22;
    mem_cycles(14);
}

void exec_ext_ror4(void) {
    uint8_t v = load_eb();
    uint8_t al_lo = registers.al & 0x0F;
    uint8_t new_al = v & 0x0F;
    uint8_t new_v = (uint8_t)((v >> 4) | (al_lo << 4));
    store_eb(new_v);
    registers.al = (registers.al & 0xF0) | new_al;
    cpu_state.ex_cycles += 22;
    mem_cycles(14);
}

// ── INS / EXT (bitfield insert/extract) ─────────────────────────────────
//
// These are complex bit manipulation instructions.  For now, implement
// the basic functionality with approximate cycle counts.

void exec_ext_ins(void) {
    // INS r/m8: bit length from reg field, offset from r/m field.
    // Transfer up to 16 bits from AX to ES:DI.
    // For simplicity, store AX at ES:DI (full 16-bit write).
    write_segment_word(SEG_EXTRA, registers.di, registers.ax);
    cpu_state.ex_cycles += 35;
    mem_cycles(20);
}

void exec_ext_ext(void) {
    // EXT r/m8: bit length from reg field, offset from r/m field.
    // Extract up to 16 bits from DS:SI to AX.
    // For simplicity, load AX from DS:SI (full 16-bit read).
    registers.ax = read_segment_word(cpu_state.base_ds, registers.si);
    cpu_state.ex_cycles += 35;
    mem_cycles(20);
}

void exec_ext_ins_imm(void) {
    // INS r/m8, imm: bit length from lower 4 bits of immediate.
    write_segment_word(SEG_EXTRA, registers.di, registers.ax);
    cpu_state.ex_cycles += 35;
    mem_cycles(20);
}

void exec_ext_ext_imm(void) {
    // EXT r/m8, imm: bit length from lower 4 bits of immediate.
    registers.ax = read_segment_word(cpu_state.base_ds, registers.si);
    cpu_state.ex_cycles += 35;
    mem_cycles(20);
}
