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

#include "cpu_internal.h"
#include "cpu_cycles.h"

// ── Forward declarations ────────────────────────────────────────────────

static uint16_t validate_flags(uint16_t flags);

// ── File-static state (singleton) ───────────────────────────────────────

vxt_registers_t   registers   = {0};
cpu_instruction_t instruction = {0};
cpu_state_t       cpu_state   = {0};

// ── Segment helpers ─────────────────────────────────────────────────────

static uint16_t *get_segment_register(int seg) {
    switch (seg) {
    case SEG_EXTRA: return &registers.es;
    case SEG_CODE:  return &registers.cs;
    case SEG_STACK: return &registers.ss;
    case SEG_DATA:  return &registers.ds;
    }
    return &registers.ds;
}

static void set_segment_register(int seg, uint16_t value) {
    uint16_t *reg = get_segment_register(seg);
    *reg = value;

    // Map SEG_* index to debug-event tag (CS=0, SS=1, DS=2, ES=3).
    static const uint8_t seg_debug_tag[4] = {3, 0, 1, 2};  // ES, CS, SS, DS
    if ((unsigned)seg >= 4)
        return;

    vxt_bus_debug_event((vxt_debug_event_t){
        .type = VXT_DEBUG_EVENT_SEGMENT_LOAD,
        .value = seg_debug_tag[seg],
        .aux = value,
    });
}

static uint32_t get_physical_address(int seg, uint16_t offset) {
    return ((uint32_t)*get_segment_register(seg) << 4) + (uint32_t)offset;
}

// ── General register accessors ──────────────────────────────────────────
//
// Encoding follows the standard 8086 register numbering:
//   Byte: 0=AL, 1=CL, 2=DL, 3=BL, 4=AH, 5=CH, 6=DH, 7=BH
//   Word: 0=AX, 1=CX, 2=DX, 3=BX, 4=SP, 5=BP, 6=SI, 7=DI

static uint8_t *get_byte_register(uint8_t reg) {
    switch (reg) {
    case 0: return &registers.al;
    case 1: return &registers.cl;
    case 2: return &registers.dl;
    case 3: return &registers.bl;
    case 4: return &registers.ah;
    case 5: return &registers.ch;
    case 6: return &registers.dh;
    case 7: return &registers.bh;
    }
    return &registers.al; // Unreachable.
}

static uint16_t *get_word_register(uint8_t reg) {
    switch (reg) {
    case 0: return &registers.ax;
    case 1: return &registers.cx;
    case 2: return &registers.dx;
    case 3: return &registers.bx;
    case 4: return &registers.sp;
    case 5: return &registers.bp;
    case 6: return &registers.si;
    case 7: return &registers.di;
    }
    return &registers.ax; // Unreachable.
}

// ── Bus access with cycle charging ──────────────────────────────────────

uint8_t read_segment_byte(int seg, uint16_t offset) {
    cpu_state.bu_cycles += 2;
    return vxt_bus_read(get_physical_address(seg, offset));
}

void write_segment_byte(int seg, uint16_t offset, uint8_t data) {
    cpu_state.bu_cycles += 2;
    vxt_bus_write(get_physical_address(seg, offset), data);
}

void write_segment_word(int seg, uint16_t offset, uint16_t data) {
    write_segment_byte(seg, offset, (uint8_t)(data & 0xFF));
    write_segment_byte(seg, (uint16_t)(offset + 1), (uint8_t)(data >> 8));
}

uint16_t read_segment_word(int seg, uint16_t offset) {
    uint8_t lo = read_segment_byte(seg, offset);
    uint8_t hi = read_segment_byte(seg, (uint16_t)(offset + 1));
    return ((uint16_t)hi << 8) | (uint16_t)lo;
}

// ── Parity lookup table ─────────────────────────────────────────────────
//
// parity_table[v] is true when byte v has an even number of set bits.

const bool parity_table[256] = {
    1,0,0,1,0,1,1,0,0,1,1,0,1,0,0,1,
    0,1,1,0,1,0,0,1,1,0,0,1,0,1,1,0,
    0,1,1,0,1,0,0,1,1,0,0,1,0,1,1,0,
    1,0,0,1,0,1,1,0,0,1,1,0,1,0,0,1,
    0,1,1,0,1,0,0,1,1,0,0,1,0,1,1,0,
    1,0,0,1,0,1,1,0,0,1,1,0,1,0,0,1,
    1,0,0,1,0,1,1,0,0,1,1,0,1,0,0,1,
    0,1,1,0,1,0,0,1,1,0,0,1,0,1,1,0,
    0,1,1,0,1,0,0,1,1,0,0,1,0,1,1,0,
    1,0,0,1,0,1,1,0,0,1,1,0,1,0,0,1,
    1,0,0,1,0,1,1,0,0,1,1,0,1,0,0,1,
    0,1,1,0,1,0,0,1,1,0,0,1,0,1,1,0,
    1,0,0,1,0,1,1,0,0,1,1,0,1,0,0,1,
    0,1,1,0,1,0,0,1,1,0,0,1,0,1,1,0,
    0,1,1,0,1,0,0,1,1,0,0,1,0,1,1,0,
    1,0,0,1,0,1,1,0,0,1,1,0,1,0,0,1,
};

// ── Flag helpers ────────────────────────────────────────────────────────

void set_flag(uint16_t mask, bool cond) {
    if (cond)
        registers.flags |= mask;
    else
        registers.flags &= ~mask;
}

void set_psz_flags_b(uint8_t v) {
    set_flag(VXT_FLAG_PARITY, parity_table[v]);
    set_flag(VXT_FLAG_SIGN,   (v & 0x80) != 0);
    set_flag(VXT_FLAG_ZERO,   v == 0);
}

void set_psz_flags_w(uint16_t v) {
    set_flag(VXT_FLAG_PARITY, parity_table[v & 0xFF]);
    set_flag(VXT_FLAG_SIGN,   (v & 0x8000) != 0);
    set_flag(VXT_FLAG_ZERO,   v == 0);
}

// ── Prefetch queue helpers ──────────────────────────────────────────────

static void pq_clear(void) {
    cpu_state.pq_head = 0;
    cpu_state.pq_len  = 0;
}

// Pop one byte from the front of the prefetch queue.
// Returns true if a byte was available, false if empty.
static bool pq_pop(uint8_t *out) {
    if (cpu_state.pq_len == 0)
        return false;
    *out = cpu_state.pq_data[cpu_state.pq_head];
    cpu_state.pq_head = (cpu_state.pq_head + 1) % VXT_PREFETCH_QUEUE_SIZE;
    cpu_state.pq_len--;
    return true;
}

// Push one byte to the back of the prefetch queue.
static void pq_push(uint8_t data) {
    unsigned idx = (cpu_state.pq_head + cpu_state.pq_len) % VXT_PREFETCH_QUEUE_SIZE;
    cpu_state.pq_data[idx] = data;
    cpu_state.pq_len++;
}

// ── Instruction stream fetch ────────────────────────────────────────────

static uint8_t decode_fetch_byte(void) {
    uint8_t data;
    if (!pq_pop(&data)) {
        // Queue empty -- read directly from bus (costs 2 bu_cycles).
        data = read_segment_byte(SEG_CODE,
            (uint16_t)(registers.ip + instruction.stream.size));
    }
    instruction.stream.size++;
    return data;
}

static uint16_t decode_fetch_word(void) {
    uint8_t lo = decode_fetch_byte();
    uint8_t hi = decode_fetch_byte();
    return ((uint16_t)hi << 8) | (uint16_t)lo;
}

// ── ModR/M effective address segment ────────────────────────────────────

int get_ea_segment(void) {
    switch (instruction.rm) {
    case 0: case 1: case 4: case 5: case 7:
        return cpu_state.base_ds;
    case 2: case 3:
        return cpu_state.base_ss;
    }
    // rm == 6: direct addressing if mod==0, otherwise BP-relative (SS).
    return (instruction.mod == 0) ? cpu_state.base_ds : cpu_state.base_ss;
}

// ── ModR/M decode infrastructure ────────────────────────────────────────

static void decode_ea_offset(void) {
    switch (instruction.rm) {
    case 0: instruction.ea_offset = registers.bx + registers.si + instruction.disp; break;
    case 1: instruction.ea_offset = registers.bx + registers.di + instruction.disp; break;
    case 2: instruction.ea_offset = registers.bp + registers.si + instruction.disp; break;
    case 3: instruction.ea_offset = registers.bp + registers.di + instruction.disp; break;
    case 4: instruction.ea_offset = registers.si + instruction.disp; break;
    case 5: instruction.ea_offset = registers.di + instruction.disp; break;
    case 6: instruction.ea_offset = (instruction.mod == 0)
            ? instruction.disp
            : (uint16_t)(registers.bp + instruction.disp); break;
    case 7: instruction.ea_offset = registers.bx + instruction.disp; break;
    }

    // V20: hardware EA calculation takes 2 cycles regardless of mode.
    if (cpu_state.cpu_type == VXT_CPU_V20) {
        instruction.ea_cycles += 2;
        return;
    }

    static const uint8_t ea_cycles_8088[8] = {7, 8, 8, 7, 5, 5, 6, 5};
    instruction.ea_cycles += ea_cycles_8088[instruction.rm];
}

static void decode_mod_reg_rm(void) {
    uint8_t d = decode_fetch_byte();
    instruction.mod  = (d >> 6) & 3;
    instruction.reg  = (d >> 3) & 7;
    instruction.rm   = d & 7;
    instruction.disp = 0;
    instruction.ea_cycles = 0;

    if (instruction.mod == 0 && instruction.rm == 6) {
        // Direct addressing [disp16]: fetch word, no displacement penalty.
        instruction.disp = decode_fetch_word();
    } else if (instruction.mod == 1) {
        instruction.disp = (uint16_t)(int16_t)(int8_t)decode_fetch_byte();
        // 8088: displacement adds 4 cycles. V20: no extra cycles (fetch is pipelined).
        if (cpu_state.cpu_type != VXT_CPU_V20)
            instruction.ea_cycles += 4;
    } else if (instruction.mod == 2) {
        instruction.disp = decode_fetch_word();
        if (cpu_state.cpu_type != VXT_CPU_V20)
            instruction.ea_cycles += 4;
    }

    if (instruction.mod < 3)
        decode_ea_offset();
}

// ── ModR/M load/store helpers ───────────────────────────────────────────

// Add a memory-form cycle penalty (only when operand is in memory).
// This captures the difference between reg-form and mem-form timing
// for each instruction family, on top of the EA calculation cycles.
// Called from exec handlers (after decode has already transferred ea_cycles),
// so we add directly to ex_cycles.
void mem_cycles(unsigned penalty) {
    if (instruction.mod < 3)
        cpu_state.ex_cycles += penalty;
}

uint8_t load_eb(void) {
    if (instruction.mod == 3)
        return *get_byte_register(instruction.rm);
    return read_segment_byte(get_ea_segment(), instruction.ea_offset);
}

uint16_t load_ew(void) {
    if (instruction.mod == 3)
        return *get_word_register(instruction.rm);
    return read_segment_word(get_ea_segment(), instruction.ea_offset);
}

static uint8_t load_rb(void) {
    return *get_byte_register(instruction.reg);
}

uint16_t load_rw(void) {
    return *get_word_register(instruction.reg);
}

static uint16_t load_sr(void) {
    return *get_segment_register(instruction.reg & 3);
}

void store_eb(uint8_t v) {
    if (instruction.mod == 3) {
        *get_byte_register(instruction.rm) = v;
        return;
    }
    write_segment_byte(get_ea_segment(), instruction.ea_offset, v);
}

void store_ew(uint16_t v) {
    if (instruction.mod == 3) {
        *get_word_register(instruction.rm) = v;
        return;
    }
    write_segment_word(get_ea_segment(), instruction.ea_offset, v);
}

static void store_rb(uint8_t v) {
    *get_byte_register(instruction.reg) = v;
}

void store_rw(uint16_t v) {
    *get_word_register(instruction.reg) = v;
}

static void store_sr(uint16_t v) {
    set_segment_register(instruction.reg & 3, v);
}

// ── Decode phases ───────────────────────────────────────────────────────

static void decode_prepare(void) {
    cpu_state.invert_quotient = false;
    cpu_state.div_zero = false;
    cpu_state.base_ds = SEG_DATA;
    cpu_state.base_ss = SEG_STACK;

    instruction.undocumented = false;
    instruction.exec = NULL;
    instruction.opcode_byte = 0;
    instruction.rep_prefix = 0;
    instruction.ib = 0;
    instruction.iw1 = 0;
    instruction.iw2 = 0;
    instruction.reg_gen = 0;
    instruction.reg_seg = SEG_DATA;
    instruction.mod = 0;
    instruction.reg = 0;
    instruction.rm = 0;
    instruction.disp = 0;
    instruction.ea_offset = 0;
    instruction.ea_cycles = 0;

    instruction.stream.ip = registers.ip;
    instruction.stream.size = 0;
}

static void decode_prefix(void) {
    for (;;) {
        instruction.opcode_byte = decode_fetch_byte();

        // Each prefix byte advances IP and resets stream size so the
        // final instruction size only covers the opcode + operands.
        registers.ip += 1;
        instruction.stream.size = 0;

        switch (instruction.opcode_byte) {
        case 0x26: // Segment Override: ES
            cpu_state.base_ds = SEG_EXTRA;
            cpu_state.base_ss = SEG_EXTRA;
            continue;
        case 0x2E: // Segment Override: CS
            cpu_state.base_ds = SEG_CODE;
            cpu_state.base_ss = SEG_CODE;
            continue;
        case 0x36: // Segment Override: SS
            cpu_state.base_ds = SEG_STACK;
            cpu_state.base_ss = SEG_STACK;
            continue;
        case 0x3E: // Segment Override: DS
            cpu_state.base_ds = SEG_DATA;
            cpu_state.base_ss = SEG_DATA;
            continue;
        case 0xF0: // LOCK
            continue;
        case 0xF1: // LOCK (undocumented alias)
            instruction.undocumented = true;
            continue;
        case 0xF2: // REPNE/REPNZ
        case 0xF3: // REP/REPE
            instruction.rep_prefix = instruction.opcode_byte;
            continue;
        case 0x64: // REPNC (V20 only)
            if (cpu_state.cpu_type == VXT_CPU_V20) {
                instruction.rep_prefix = 0x64;
                continue;
            }
            break;
        case 0x65: // REPC (V20 only)
            if (cpu_state.cpu_type == VXT_CPU_V20) {
                instruction.rep_prefix = 0x65;
                continue;
            }
            break;
        default:
            break;
        }

        // Non-prefix byte: validate REP / REPNC / REPC prefix applicability.
        if (instruction.rep_prefix != 0) {
            switch (instruction.opcode_byte) {
            case 0xA4: case 0xA5: case 0xA6: case 0xA7:
            case 0xAA: case 0xAB: case 0xAC: case 0xAD:
            case 0xAE: case 0xAF:
                return; // Valid string ops to repeat.
            case 0x6C: case 0x6D: case 0x6E: case 0x6F:
                if (cpu_state.cpu_type == VXT_CPU_V20)
                    return; // Valid on V20.
                break;
            case 0xF6: case 0xF7:
                if (cpu_state.cpu_type != VXT_CPU_V20)
                    cpu_state.invert_quotient = true; // 8088 side effect for IDIV.
                break;
            }
            instruction.rep_prefix = 0;
        }
        return;
    }
}

// ── Stack operations ────────────────────────────────────────────────────

void stack_push(uint16_t data) {
    registers.sp -= 2;
    write_segment_word(SEG_STACK, registers.sp, data);
}

uint16_t stack_pop(void) {
    uint16_t data = read_segment_word(SEG_STACK, registers.sp);
    registers.sp += 2;
    return data;
}

// ── Branch / call / return ──────────────────────────────────────────────

static void flush_prefetch(void) {
    cpu_state.flush = true;
}

static void branch_near(uint16_t ip) {
    registers.ip = ip;
    flush_prefetch();
}

static void branch_far(uint16_t seg, uint16_t offset) {
    set_segment_register(SEG_CODE, seg);
    registers.ip = offset;
    flush_prefetch();
}

static void call_near(int16_t offset) {
    stack_push(registers.ip);
    branch_near((uint16_t)((int16_t)registers.ip + offset));
}

static void call_far(uint16_t seg, uint16_t offset) {
    stack_push(registers.cs);
    stack_push(registers.ip);
    branch_far(seg, offset);
}

static void return_near(uint16_t ip, uint16_t pop) {
    registers.ip = ip;
    registers.sp += pop;
    flush_prefetch();
}

static void return_far(uint16_t seg, uint16_t ip, uint16_t pop) {
    set_segment_register(SEG_CODE, seg);
    return_near(ip, pop);
}

// ── Interrupt dispatch ──────────────────────────────────────────────────

// Read a word directly from the bus without cycle charging (for IVT reads).
static uint16_t read_bus_word(uint32_t addr) {
    uint8_t lo = vxt_bus_read(addr);
    uint8_t hi = vxt_bus_read(addr + 1);
    return ((uint16_t)hi << 8) | (uint16_t)lo;
}

void trigger_interrupt(uint8_t vector) {
    vxt_bus_debug_event((vxt_debug_event_t){
        .type = VXT_DEBUG_EVENT_INTERRUPT,
        .value = vector,
        .aux = 0,
    });

    stack_push(validate_flags(registers.flags));
    stack_push(registers.cs);

    if (instruction.rep_prefix != 0) {
        stack_push(instruction.stream.ip);
        instruction.rep_prefix = 0;
    } else {
        stack_push(registers.ip);
    }

    if (vector == 0)
        cpu_state.div_zero = true;

    registers.flags &= ~(VXT_FLAG_INTERRUPT | VXT_FLAG_TRAP);

    uint32_t ivt_addr = (uint32_t)vector * 4;
    uint16_t new_ip = read_bus_word(ivt_addr);
    uint16_t new_cs = read_bus_word(ivt_addr + 2);
    branch_far(new_cs, new_ip);
}

static void decode_shift_common(void) {
    decode_mod_reg_rm();
    // SETMO is undocumented on the 8088 (on V20, reg 6 is documented SHL).
    if (instruction.reg == 6 && cpu_state.cpu_type != VXT_CPU_V20)
        instruction.undocumented = true;
}

// ── NOP execution handler ───────────────────────────────────────────────

static void exec_nop(void) {
    // cycles handled by table.
}

// ── Flag manipulation handlers ──────────────────────────────────────────

static void exec_clc(void) {
    registers.flags &= ~VXT_FLAG_CARRY;
    // cycles handled by table.
}

static void exec_stc(void) {
    registers.flags |= VXT_FLAG_CARRY;
    // cycles handled by table.
}

static void exec_cmc(void) {
    registers.flags ^= VXT_FLAG_CARRY;
    // cycles handled by table.
}

static void exec_cld(void) {
    registers.flags &= ~VXT_FLAG_DIRECTION;
    // cycles handled by table.
}

static void exec_std(void) {
    registers.flags |= VXT_FLAG_DIRECTION;
    // cycles handled by table.
}

static void exec_cli(void) {
    registers.flags &= ~VXT_FLAG_INTERRUPT;
    // cycles handled by table.
}

static void exec_sti(void) {
    registers.flags |= VXT_FLAG_INTERRUPT;
    // cycles handled by table.
}

// ── XCHG AX,r16 handler ────────────────────────────────────────────────

static void exec_xchg_ax(void) {
    uint16_t *reg = get_word_register(instruction.reg_gen);
    uint16_t tmp = *reg;
    *reg = registers.ax;
    registers.ax = tmp;
    // cycles handled by table.
}

// ── MOV r8,imm8 handler ────────────────────────────────────────────────

static void exec_mov_rb_ib(void) {
    *get_byte_register(instruction.reg_gen) = instruction.ib;
    // cycles handled by table.
}

// ── MOV r16,imm16 handler ──────────────────────────────────────────────

static void exec_mov_rw_iw(void) {
    *get_word_register(instruction.reg_gen) = instruction.iw1;
    // cycles handled by table.
}

// ── CBW handler ─────────────────────────────────────────────────────────

static void exec_cbw(void) {
    registers.ah = (registers.al & 0x80) ? 0xFF : 0x00;
    // cycles handled by table.
}

// ── CWD handler ─────────────────────────────────────────────────────────

static void exec_cwd(void) {
    registers.dx = (registers.ax & 0x8000) ? 0xFFFF : 0x0000;
    // cycles handled by table.
}

// ── SAHF handler ────────────────────────────────────────────────────────

static void exec_sahf(void) {
    // Store AH into the low byte of FLAGS, preserving the high byte.
    registers.flags = (registers.flags & VXT_VALID_HIGH_FLAGS)
                    | validate_flags((uint16_t)registers.ah);
    // cycles handled by table.
}

// ── LAHF handler ────────────────────────────────────────────────────────

static void exec_lahf(void) {
    registers.ah = (uint8_t)registers.flags;
    // cycles handled by table.
}

// ── SALC handler (undocumented) ─────────────────────────────────────────

static void exec_salc(void) {
    registers.al = (registers.flags & VXT_FLAG_CARRY) ? 0xFF : 0x00;
    // cycles handled by table.
}

// ── Phase 2a: INC/DEC r16, PUSH/POP r16, PUSH/POP segment ──────────────

static void exec_inc_rw(void) {
    uint16_t *r = get_word_register(instruction.reg_gen);
    *r = alu_inc_w(*r);
    // cycles handled by table.
}

static void exec_dec_rw(void) {
    uint16_t *r = get_word_register(instruction.reg_gen);
    *r = alu_dec_w(*r);
    // cycles handled by table.
}

static void exec_push_rw(void) {
    stack_push(*get_word_register(instruction.reg_gen));
    // cycles handled by table.
}

static void exec_push_sp(void) {
    // 8088 special case: push SP value BEFORE decrement.
    registers.sp -= 2;
    write_segment_word(SEG_STACK, registers.sp, registers.sp);
    // cycles handled by table.
}

static void exec_pop_rw(void) {
    *get_word_register(instruction.reg_gen) = stack_pop();
    // cycles handled by table.
}

static void exec_pop_sp(void) {
    // 8088 special case: read directly from SS:SP.
    registers.sp = read_segment_word(SEG_STACK, registers.sp);
    // cycles handled by table.
}

static void exec_push_sr(void) {
    stack_push(*get_segment_register(instruction.reg_seg));
    // cycles handled by table.
}

static void exec_pop_sr(void) {
    set_segment_register(instruction.reg_seg, stack_pop());
    // cycles handled by table.
}

// ── Phase 2b: ALU AL/AX,imm and TEST AL/AX,imm ────────────────────────

static void exec_add_al_ib(void) {
    registers.al = alu_add_b(registers.al, instruction.ib);
}
static void exec_add_ax_iw(void) {
    registers.ax = alu_add_w(registers.ax, instruction.iw1);
}
static void exec_or_al_ib(void) {
    registers.al = alu_or_b(registers.al, instruction.ib);
}
static void exec_or_ax_iw(void) {
    registers.ax = alu_or_w(registers.ax, instruction.iw1);
}
static void exec_adc_al_ib(void) {
    registers.al = alu_adc_b(registers.al, instruction.ib);
}
static void exec_adc_ax_iw(void) {
    registers.ax = alu_adc_w(registers.ax, instruction.iw1);
}
static void exec_sbb_al_ib(void) {
    registers.al = alu_sbb_b(registers.al, instruction.ib);
}
static void exec_sbb_ax_iw(void) {
    registers.ax = alu_sbb_w(registers.ax, instruction.iw1);
}
static void exec_and_al_ib(void) {
    registers.al = alu_and_b(registers.al, instruction.ib);
}
static void exec_and_ax_iw(void) {
    registers.ax = alu_and_w(registers.ax, instruction.iw1);
}
static void exec_sub_al_ib(void) {
    registers.al = alu_sub_b(registers.al, instruction.ib);
}
static void exec_sub_ax_iw(void) {
    registers.ax = alu_sub_w(registers.ax, instruction.iw1);
}
static void exec_xor_al_ib(void) {
    registers.al = alu_xor_b(registers.al, instruction.ib);
}
static void exec_xor_ax_iw(void) {
    registers.ax = alu_xor_w(registers.ax, instruction.iw1);
}
static void exec_cmp_al_ib(void) {
    alu_sub_b(registers.al, instruction.ib);
}
static void exec_cmp_ax_iw(void) {
    alu_sub_w(registers.ax, instruction.iw1);
}
static void exec_test_al_ib(void) {
    alu_and_b(registers.al, instruction.ib);
}
static void exec_test_ax_iw(void) {
    alu_and_w(registers.ax, instruction.iw1);
}

// ── Phase 2c: Jcc, LOOP/LOOPZ/LOOPNZ/JCXZ ─────────────────────────────

// Helper: test Jcc condition from 4-bit code (opcode & 0x0F).
static bool jcc_condition(uint8_t code) {
    bool sf = (registers.flags & VXT_FLAG_SIGN)     != 0;
    bool of = (registers.flags & VXT_FLAG_OVERFLOW)  != 0;
    bool zf = (registers.flags & VXT_FLAG_ZERO)      != 0;
    bool cf = (registers.flags & VXT_FLAG_CARRY)     != 0;
    bool pf = (registers.flags & VXT_FLAG_PARITY)    != 0;

    switch (code) {
    case 0x0: return of;              // JO
    case 0x1: return !of;             // JNO
    case 0x2: return cf;              // JB/JC
    case 0x3: return !cf;             // JNB/JNC
    case 0x4: return zf;              // JE/JZ
    case 0x5: return !zf;             // JNE/JNZ
    case 0x6: return cf || zf;        // JBE
    case 0x7: return !cf && !zf;      // JA
    case 0x8: return sf;              // JS
    case 0x9: return !sf;             // JNS
    case 0xA: return pf;              // JP/JPE
    case 0xB: return !pf;             // JNP/JPO
    case 0xC: return sf != of;        // JL
    case 0xD: return sf == of;        // JGE/JNL
    case 0xE: return (sf != of) || zf; // JLE
    case 0xF: return (sf == of) && !zf; // JG/JNLE
    }
    return false;
}

static void exec_jcc(void) {
    if (jcc_condition(instruction.opcode_byte & 0x0F)) {
        branch_near((uint16_t)((int16_t)registers.ip + (int8_t)instruction.ib));
        cpu_state.ex_cycles += 12;
    }
}

static void exec_loopnz(void) {
    registers.cx -= 1;
    if (registers.cx != 0 && !(registers.flags & VXT_FLAG_ZERO)) {
        branch_near((uint16_t)((int16_t)registers.ip + (int8_t)instruction.ib));
        cpu_state.ex_cycles += 14;
    }
}

static void exec_loopz(void) {
    registers.cx -= 1;
    if (registers.cx != 0 && (registers.flags & VXT_FLAG_ZERO)) {
        branch_near((uint16_t)((int16_t)registers.ip + (int8_t)instruction.ib));
        cpu_state.ex_cycles += 12;
    }
}

static void exec_loop(void) {
    registers.cx -= 1;
    if (registers.cx != 0) {
        branch_near((uint16_t)((int16_t)registers.ip + (int8_t)instruction.ib));
        cpu_state.ex_cycles += 12;
    }
}

static void exec_jcxz(void) {
    if (registers.cx == 0) {
        branch_near((uint16_t)((int16_t)registers.ip + (int8_t)instruction.ib));
        cpu_state.ex_cycles += 12;
    }
}

// ── Phase 2d: CALL/JMP/RET, PUSHF/POPF ─────────────────────────────────

static void exec_call_near(void) {
    call_near((int16_t)instruction.iw1);
}

static void exec_call_far(void) {
    call_far(instruction.iw2, instruction.iw1);
}

static void exec_ret_near(void) {
    return_near(stack_pop(), 0);
}

static void exec_ret_near_imm(void) {
    return_near(stack_pop(), instruction.iw1);
}

static void exec_ret_far_imm(void) {
    uint16_t ip = stack_pop();
    uint16_t cs = stack_pop();
    return_far(cs, ip, instruction.iw1);
}

static void exec_ret_far(void) {
    uint16_t ip = stack_pop();
    uint16_t cs = stack_pop();
    return_far(cs, ip, 0);
}

static void exec_jmp_near(void) {
    branch_near((uint16_t)((int16_t)registers.ip + (int16_t)instruction.iw1));
}

static void exec_jmp_far(void) {
    branch_far(instruction.iw2, instruction.iw1);
}

static void exec_jmp_short(void) {
    branch_near((uint16_t)((int16_t)registers.ip + (int8_t)instruction.ib));
}

static void exec_pushf(void) {
    stack_push(validate_flags(registers.flags));
}

static void exec_popf(void) {
    registers.flags = validate_flags(stack_pop());
}

// ── Phase 2e: IN/OUT, INT/INTO/IRET ─────────────────────────────────────

static void exec_in_al_ib(void) {
    registers.al = vxt_bus_io_in((uint16_t)instruction.ib);
}

static void exec_in_ax_ib(void) {
    uint16_t port = (uint16_t)instruction.ib;
    registers.al = vxt_bus_io_in(port);
    registers.ah = vxt_bus_io_in(port + 1);
}

static void exec_out_ib_al(void) {
    vxt_bus_io_out((uint16_t)instruction.ib, registers.al);
}

static void exec_out_ib_ax(void) {
    uint16_t port = (uint16_t)instruction.ib;
    vxt_bus_io_out(port, registers.al);
    vxt_bus_io_out(port + 1, registers.ah);
}

static void exec_in_al_dx(void) {
    registers.al = vxt_bus_io_in(registers.dx);
}

static void exec_in_ax_dx(void) {
    registers.al = vxt_bus_io_in(registers.dx);
    registers.ah = vxt_bus_io_in((uint16_t)(registers.dx + 1));
}

static void exec_out_dx_al(void) {
    vxt_bus_io_out(registers.dx, registers.al);
}

static void exec_out_dx_ax(void) {
    vxt_bus_io_out(registers.dx, registers.al);
    vxt_bus_io_out((uint16_t)(registers.dx + 1), registers.ah);
}

static void exec_int3(void) {
    trigger_interrupt(3);
}

static void exec_int_ib(void) {
    trigger_interrupt(instruction.ib);
}

static void exec_into(void) {
    if (registers.flags & VXT_FLAG_OVERFLOW) {
        trigger_interrupt(4);
        cpu_state.ex_cycles += 69;
    }
}

static void exec_iret(void) {
    uint16_t ip = stack_pop();
    uint16_t cs = stack_pop();
    registers.flags = validate_flags(stack_pop());
    branch_far(cs, ip);
}

// ── Phase 2f: MOV moffs, DAA/DAS/AAA/AAS/AAD, XLAT ─────────────────────

static void exec_mov_al_moffs(void) {
    registers.al = read_segment_byte(cpu_state.base_ds, instruction.iw1);
}

static void exec_mov_ax_moffs(void) {
    registers.ax = read_segment_word(cpu_state.base_ds, instruction.iw1);
}

static void exec_mov_moffs_al(void) {
    write_segment_byte(cpu_state.base_ds, instruction.iw1, registers.al);
}

static void exec_mov_moffs_ax(void) {
    write_segment_word(cpu_state.base_ds, instruction.iw1, registers.ax);
}

static void exec_daa(void) {
    uint8_t reg = registers.al;
    bool af = (registers.flags & VXT_FLAG_AUXILIARY) != 0;

    if ((reg & 0xF) > 9 || af) {
        registers.al += 6;
        registers.flags |= VXT_FLAG_AUXILIARY;
    } else {
        registers.flags &= ~VXT_FLAG_AUXILIARY;
    }

    if (reg > (af ? 0x9F : 0x99) || (registers.flags & VXT_FLAG_CARRY)) {
        registers.al += 0x60;
        registers.flags |= VXT_FLAG_CARRY;
    } else {
        registers.flags &= ~VXT_FLAG_CARRY;
    }

    set_psz_flags_b(registers.al);
}

static void exec_das(void) {
    uint8_t reg = registers.al;
    bool af = (registers.flags & VXT_FLAG_AUXILIARY) != 0;

    if ((registers.al & 0xF) > 9 || af) {
        registers.al -= 6;
        registers.flags |= VXT_FLAG_AUXILIARY;
    } else {
        registers.flags &= ~VXT_FLAG_AUXILIARY;
    }

    if (reg > (af ? 0x9F : 0x99) || (registers.flags & VXT_FLAG_CARRY)) {
        registers.al -= 0x60;
        registers.flags |= VXT_FLAG_CARRY;
    } else {
        registers.flags &= ~VXT_FLAG_CARRY;
    }

    set_psz_flags_b(registers.al);
}

static void exec_aaa(void) {
    if ((registers.al & 0xF) > 9 || (registers.flags & VXT_FLAG_AUXILIARY)) {
        registers.al += 6;
        registers.ah += 1;
        registers.flags |= VXT_FLAG_AUXILIARY | VXT_FLAG_CARRY;
    } else {
        registers.flags &= ~(VXT_FLAG_AUXILIARY | VXT_FLAG_CARRY);
    }
    registers.al &= 0xF;
}

static void exec_aas(void) {
    if ((registers.al & 0xF) > 9 || (registers.flags & VXT_FLAG_AUXILIARY)) {
        registers.al -= 6;
        registers.ah -= 1;
        registers.flags |= VXT_FLAG_AUXILIARY | VXT_FLAG_CARRY;
    } else {
        registers.flags &= ~(VXT_FLAG_AUXILIARY | VXT_FLAG_CARRY);
    }
    registers.al &= 0xF;
}

static void exec_aad(void) {
    uint8_t base = instruction.ib;
    // V20 ignores the immediate and always uses base 10.
    if (cpu_state.cpu_type == VXT_CPU_V20)
        base = 10;
    registers.ax = ((uint16_t)registers.ah * (uint16_t)base
                    + (uint16_t)registers.al) & 0xFF;
    set_psz_flags_b(registers.al);
}

static void exec_aam(void) {
    if (instruction.ib == 0) {
        // 8088: div-by-zero does not modify AX but updates PSZ flags
        // (ALU yields 0 for the flag computation), then triggers INT 0.
        // V20: AH=FF, AL unchanged, PSZ updated against AL.
        if (cpu_state.cpu_type == VXT_CPU_V20) {
            registers.ah = 0xFF;
            set_psz_flags_b(registers.al);
        } else {
            set_psz_flags_b(0);
        }
        // OF, AF, CF are cleared by the hardware (undefined per spec).
        set_flag(VXT_FLAG_OVERFLOW, false);
        set_flag(VXT_FLAG_AUXILIARY, false);
        set_flag(VXT_FLAG_CARRY, false);
        if (cpu_state.cpu_type != VXT_CPU_V20)
            trigger_interrupt(0);
        return;
    }
    uint8_t temp = registers.al;
    registers.ah = temp / instruction.ib;
    registers.al = temp % instruction.ib;
    set_psz_flags_b(registers.al);
    // OF, AF, CF are cleared by the hardware (undefined per spec).
    set_flag(VXT_FLAG_OVERFLOW, false);
    set_flag(VXT_FLAG_AUXILIARY, false);
    set_flag(VXT_FLAG_CARRY, false);
}

static void exec_xlat(void) {
    registers.al = read_segment_byte(cpu_state.base_ds,
        (uint16_t)(registers.bx + (uint16_t)registers.al));
}

// ── Phase 2g: String ops ────────────────────────────────────────────────

static void update_si_di(uint16_t delta) {
    if (registers.flags & VXT_FLAG_DIRECTION) {
        registers.si -= delta;
        registers.di -= delta;
    } else {
        registers.si += delta;
        registers.di += delta;
    }
}

void update_si(uint16_t delta) {
    if (registers.flags & VXT_FLAG_DIRECTION)
        registers.si -= delta;
    else
        registers.si += delta;
}

void update_di(uint16_t delta) {
    if (registers.flags & VXT_FLAG_DIRECTION)
        registers.di -= delta;
    else
        registers.di += delta;
}

static void exec_movsb(void) {
    write_segment_byte(SEG_EXTRA, registers.di,
        read_segment_byte(cpu_state.base_ds, registers.si));
    update_si_di(1);
}

static void exec_movsw(void) {
    write_segment_word(SEG_EXTRA, registers.di,
        read_segment_word(cpu_state.base_ds, registers.si));
    update_si_di(2);
}

static void exec_cmpsb(void) {
    // V20 with REP reads ES first, then DS (opposite of 8088).
    // Without REP, V20 behaves like 8088 (DS first).
    if (cpu_state.cpu_type == VXT_CPU_V20 && instruction.rep_prefix != 0) {
        uint8_t es_byte = read_segment_byte(SEG_EXTRA, registers.di);
        uint8_t ds_byte = read_segment_byte(cpu_state.base_ds, registers.si);
        alu_sub_b(ds_byte, es_byte);
    } else {
        alu_sub_b(read_segment_byte(cpu_state.base_ds, registers.si),
                  read_segment_byte(SEG_EXTRA, registers.di));
    }
    update_si_di(1);
}

static void exec_cmpsw(void) {
    // V20 with REP reads ES first, then DS (opposite of 8088).
    if (cpu_state.cpu_type == VXT_CPU_V20 && instruction.rep_prefix != 0) {
        uint16_t es_word = read_segment_word(SEG_EXTRA, registers.di);
        uint16_t ds_word = read_segment_word(cpu_state.base_ds, registers.si);
        alu_sub_w(ds_word, es_word);
    } else {
        alu_sub_w(read_segment_word(cpu_state.base_ds, registers.si),
                  read_segment_word(SEG_EXTRA, registers.di));
    }
    update_si_di(2);
}

static void exec_stosb(void) {
    write_segment_byte(SEG_EXTRA, registers.di, registers.al);
    update_di(1);
}

static void exec_stosw(void) {
    write_segment_word(SEG_EXTRA, registers.di, registers.ax);
    update_di(2);
}

static void exec_lodsb(void) {
    registers.al = read_segment_byte(cpu_state.base_ds, registers.si);
    update_si(1);
}

static void exec_lodsw(void) {
    registers.ax = read_segment_word(cpu_state.base_ds, registers.si);
    update_si(2);
}

static void exec_scasb(void) {
    alu_sub_b(registers.al, read_segment_byte(SEG_EXTRA, registers.di));
    update_di(1);
}

static void exec_scasw(void) {
    alu_sub_w(registers.ax, read_segment_word(SEG_EXTRA, registers.di));
    update_di(2);
}

// ── Phase 3/4: ModR/M opcode handlers ───────────────────────────────────

// ALU r/m,r (direction=0: EA is destination)
static void exec_add_eb_rb(void) { mem_cycles(21); store_eb(alu_add_b(load_eb(), load_rb())); }
static void exec_add_ew_rw(void) { mem_cycles(21); store_ew(alu_add_w(load_ew(), load_rw())); }
static void exec_add_rb_eb(void) { mem_cycles(10); store_rb(alu_add_b(load_rb(), load_eb())); }
static void exec_add_rw_ew(void) { mem_cycles(10); store_rw(alu_add_w(load_rw(), load_ew())); }

static void exec_or_eb_rb(void)  { mem_cycles(21); store_eb(alu_or_b(load_eb(), load_rb())); }
static void exec_or_ew_rw(void)  { mem_cycles(21); store_ew(alu_or_w(load_ew(), load_rw())); }
static void exec_or_rb_eb(void)  { mem_cycles(10); store_rb(alu_or_b(load_rb(), load_eb())); }
static void exec_or_rw_ew(void)  { mem_cycles(10); store_rw(alu_or_w(load_rw(), load_ew())); }

static void exec_adc_eb_rb(void) { mem_cycles(21); store_eb(alu_adc_b(load_eb(), load_rb())); }
static void exec_adc_ew_rw(void) { mem_cycles(21); store_ew(alu_adc_w(load_ew(), load_rw())); }
static void exec_adc_rb_eb(void) { mem_cycles(10); store_rb(alu_adc_b(load_rb(), load_eb())); }
static void exec_adc_rw_ew(void) { mem_cycles(10); store_rw(alu_adc_w(load_rw(), load_ew())); }

static void exec_sbb_eb_rb(void) { mem_cycles(21); store_eb(alu_sbb_b(load_eb(), load_rb())); }
static void exec_sbb_ew_rw(void) { mem_cycles(21); store_ew(alu_sbb_w(load_ew(), load_rw())); }
static void exec_sbb_rb_eb(void) { mem_cycles(10); store_rb(alu_sbb_b(load_rb(), load_eb())); }
static void exec_sbb_rw_ew(void) { mem_cycles(10); store_rw(alu_sbb_w(load_rw(), load_ew())); }

static void exec_and_eb_rb(void) { mem_cycles(21); store_eb(alu_and_b(load_eb(), load_rb())); }
static void exec_and_ew_rw(void) { mem_cycles(21); store_ew(alu_and_w(load_ew(), load_rw())); }
static void exec_and_rb_eb(void) { mem_cycles(10); store_rb(alu_and_b(load_rb(), load_eb())); }
static void exec_and_rw_ew(void) { mem_cycles(10); store_rw(alu_and_w(load_rw(), load_ew())); }

static void exec_sub_eb_rb(void) { mem_cycles(21); store_eb(alu_sub_b(load_eb(), load_rb())); }
static void exec_sub_ew_rw(void) { mem_cycles(21); store_ew(alu_sub_w(load_ew(), load_rw())); }
static void exec_sub_rb_eb(void) { mem_cycles(10); store_rb(alu_sub_b(load_rb(), load_eb())); }
static void exec_sub_rw_ew(void) { mem_cycles(10); store_rw(alu_sub_w(load_rw(), load_ew())); }

static void exec_xor_eb_rb(void) { mem_cycles(21); store_eb(alu_xor_b(load_eb(), load_rb())); }
static void exec_xor_ew_rw(void) { mem_cycles(21); store_ew(alu_xor_w(load_ew(), load_rw())); }
static void exec_xor_rb_eb(void) { mem_cycles(10); store_rb(alu_xor_b(load_rb(), load_eb())); }
static void exec_xor_rw_ew(void) { mem_cycles(10); store_rw(alu_xor_w(load_rw(), load_ew())); }

static void exec_cmp_eb_rb(void) { mem_cycles(10); alu_sub_b(load_eb(), load_rb()); }
static void exec_cmp_ew_rw(void) { mem_cycles(10); alu_sub_w(load_ew(), load_rw()); }
static void exec_cmp_rb_eb(void) { mem_cycles(10); alu_sub_b(load_rb(), load_eb()); }
static void exec_cmp_rw_ew(void) { mem_cycles(10); alu_sub_w(load_rw(), load_ew()); }

// ALU group 80/82: eb,ib
static void exec_grp1_add_eb_ib(void) { store_eb(alu_add_b(load_eb(), instruction.ib)); mem_cycles(19); }
static void exec_grp1_or_eb_ib(void)  { store_eb(alu_or_b(load_eb(), instruction.ib));  mem_cycles(19); }
static void exec_grp1_adc_eb_ib(void) { store_eb(alu_adc_b(load_eb(), instruction.ib)); mem_cycles(19); }
static void exec_grp1_sbb_eb_ib(void) { store_eb(alu_sbb_b(load_eb(), instruction.ib)); mem_cycles(19); }
static void exec_grp1_and_eb_ib(void) { store_eb(alu_and_b(load_eb(), instruction.ib)); mem_cycles(19); }
static void exec_grp1_sub_eb_ib(void) { store_eb(alu_sub_b(load_eb(), instruction.ib)); mem_cycles(19); }
static void exec_grp1_xor_eb_ib(void) { store_eb(alu_xor_b(load_eb(), instruction.ib)); mem_cycles(19); }
static void exec_grp1_cmp_eb_ib(void) { alu_sub_b(load_eb(), instruction.ib);           mem_cycles(10); }

// ALU group 81: ew,iw
static void exec_grp1_add_ew_iw(void) { store_ew(alu_add_w(load_ew(), instruction.iw1)); mem_cycles(19); }
static void exec_grp1_or_ew_iw(void)  { store_ew(alu_or_w(load_ew(), instruction.iw1));  mem_cycles(19); }
static void exec_grp1_adc_ew_iw(void) { store_ew(alu_adc_w(load_ew(), instruction.iw1)); mem_cycles(19); }
static void exec_grp1_sbb_ew_iw(void) { store_ew(alu_sbb_w(load_ew(), instruction.iw1)); mem_cycles(19); }
static void exec_grp1_and_ew_iw(void) { store_ew(alu_and_w(load_ew(), instruction.iw1)); mem_cycles(19); }
static void exec_grp1_sub_ew_iw(void) { store_ew(alu_sub_w(load_ew(), instruction.iw1)); mem_cycles(19); }
static void exec_grp1_xor_ew_iw(void) { store_ew(alu_xor_w(load_ew(), instruction.iw1)); mem_cycles(19); }
static void exec_grp1_cmp_ew_iw(void) { alu_sub_w(load_ew(), instruction.iw1);           mem_cycles(10); }

// Group-1 ALU dispatch, indexed by ModR/M reg field.
static const exec_fn grp1_eb_fns[8] = {
    exec_grp1_add_eb_ib, exec_grp1_or_eb_ib,  exec_grp1_adc_eb_ib, exec_grp1_sbb_eb_ib,
    exec_grp1_and_eb_ib, exec_grp1_sub_eb_ib, exec_grp1_xor_eb_ib, exec_grp1_cmp_eb_ib,
};
static const exec_fn grp1_ew_fns[8] = {
    exec_grp1_add_ew_iw, exec_grp1_or_ew_iw,  exec_grp1_adc_ew_iw, exec_grp1_sbb_ew_iw,
    exec_grp1_and_ew_iw, exec_grp1_sub_ew_iw, exec_grp1_xor_ew_iw, exec_grp1_cmp_ew_iw,
};

// TEST/XCHG/MOV r/m
static void exec_test_eb_rb(void) { alu_and_b(load_eb(), load_rb()); mem_cycles(10); }
static void exec_test_ew_rw(void) { alu_and_w(load_ew(), load_rw()); mem_cycles(10); }

static void exec_xchg_eb_rb(void) {
    uint8_t v = load_eb();
    store_eb(load_rb());
    store_rb(v);
    mem_cycles(21);
}

static void exec_xchg_ew_rw(void) {
    uint16_t v = load_ew();
    store_ew(load_rw());
    store_rw(v);
    mem_cycles(21);
}

static void exec_mov_eb_rb(void) { store_eb(load_rb()); mem_cycles(11); }
static void exec_mov_ew_rw(void) { store_ew(load_rw()); mem_cycles(11); }
static void exec_mov_rb_eb(void) { store_rb(load_eb()); mem_cycles(10); }
static void exec_mov_rw_ew(void) { store_rw(load_ew()); mem_cycles(10); }

// MOV ew,SR and MOV SR,ew
static void exec_mov_ew_sr(void) { store_ew(load_sr()); mem_cycles(11); }
static void exec_mov_sr_ew(void) { store_sr(load_ew()); mem_cycles(10); }

// LEA rw,m — computes effective address but doesn't access memory.
// EA cycles are still charged (address calculation takes time).
static void exec_lea(void) {
    store_rw(instruction.ea_offset);
}

// POP m16 (8F)
static void exec_pop_m16(void) {
    store_ew(stack_pop());
    mem_cycles(13); // Pastraiser: 25+EA for mem (25 - 12 = 13)
}

// LES/LDS: load far pointer
static void exec_les(void) {
    int ea_seg = get_ea_segment();
    uint16_t off = read_segment_word(ea_seg, instruction.ea_offset);
    uint16_t seg = read_segment_word(ea_seg, (uint16_t)(instruction.ea_offset + 2));
    set_segment_register(SEG_EXTRA, seg);
    store_rw(off);
}

static void exec_lds(void) {
    int ea_seg = get_ea_segment();
    uint16_t off = read_segment_word(ea_seg, instruction.ea_offset);
    uint16_t seg = read_segment_word(ea_seg, (uint16_t)(instruction.ea_offset + 2));
    set_segment_register(SEG_DATA, seg);
    store_rw(off);
}

// MOV eb,ib (C6) / MOV ew,iw (C7)
static void exec_mov_eb_ib(void) { store_eb(instruction.ib);  mem_cycles(10); }
static void exec_mov_ew_iw(void) { store_ew(instruction.iw1); mem_cycles(10); }

// HLT: halt CPU until interrupt.
static void exec_hlt(void) {
    cpu_state.halt = true;
}

// Shift/rotate helpers (dispatch on instruction.reg, use cpu_state.shift_count)
void do_shift_eb(void) {
    uint8_t v = load_eb();
    uint8_t c = cpu_state.shift_count;
    switch (instruction.reg) {
    case 0: v = alu_rol_b(v, c); break;
    case 1: v = alu_ror_b(v, c); break;
    case 2: v = alu_rcl_b(v, c); break;
    case 3: v = alu_rcr_b(v, c); break;
    case 4: v = alu_shl_b(v, c); break;
    case 5: v = alu_shr_b(v, c); break;
    case 6:
        if (cpu_state.cpu_type == VXT_CPU_V20)
            v = alu_shl_b(v, c); // V20: reg 6 is SHL/SAL (documented)
        else if (c > 0)
            v = 0xFF; // 8088: SETMO (undocumented)
        break;
    case 7: v = alu_sar_b(v, c); break;
    }
    store_eb(v);
}

void do_shift_ew(void) {
    uint16_t v = load_ew();
    uint8_t c = cpu_state.shift_count;
    switch (instruction.reg) {
    case 0: v = alu_rol_w(v, c); break;
    case 1: v = alu_ror_w(v, c); break;
    case 2: v = alu_rcl_w(v, c); break;
    case 3: v = alu_rcr_w(v, c); break;
    case 4: v = alu_shl_w(v, c); break;
    case 5: v = alu_shr_w(v, c); break;
    case 6:
        if (cpu_state.cpu_type == VXT_CPU_V20)
            v = alu_shl_w(v, c); // V20: reg 6 is SHL/SAL (documented)
        else if (c > 0)
            v = 0xFFFF; // 8088: SETMO (undocumented)
        break;
    case 7: v = alu_sar_w(v, c); break;
    }
    store_ew(v);
}

// Shift by 1 (D0/D1): reg=2, mem=23+EA → mem_cycles(21)
static void exec_shift1_eb(void) { do_shift_eb(); mem_cycles(21); }
static void exec_shift1_ew(void) { do_shift_ew(); mem_cycles(21); }

// Shift by CL (D2/D3): 8088 reg=8+4n mem=28+EA+4n; V20 reg=8+3n mem=20+EA+3n
static void exec_shiftcl_eb(void) {
    do_shift_eb();
    if (cpu_state.cpu_type == VXT_CPU_V20) {
        cpu_state.ex_cycles += 3 * cpu_state.shift_count;
        mem_cycles(16);
    } else {
        cpu_state.ex_cycles += 4 * cpu_state.shift_count;
        mem_cycles(20);
    }
}
static void exec_shiftcl_ew(void) {
    do_shift_ew();
    if (cpu_state.cpu_type == VXT_CPU_V20) {
        cpu_state.ex_cycles += 3 * cpu_state.shift_count;
        mem_cycles(16);
    } else {
        cpu_state.ex_cycles += 4 * cpu_state.shift_count;
        mem_cycles(20);
    }
}

// F6 group: TEST/NOT/NEG eb (skip MUL/IMUL/DIV/IDIV)
static void exec_f6_test_eb_ib(void) {
    alu_and_b(load_eb(), instruction.ib);
    mem_cycles(6);
}

static void exec_f6_not_eb(void) {
    store_eb((uint8_t)~load_eb());
    mem_cycles(21);
}

static void exec_f6_neg_eb(void) {
    store_eb(alu_sub_b(0, load_eb()));
    mem_cycles(21);
}

// F7 group: TEST/NOT/NEG ew (skip MUL/IMUL/DIV/IDIV)
static void exec_f7_test_ew_iw(void) {
    alu_and_w(load_ew(), instruction.iw1);
    mem_cycles(6);
}

static void exec_f7_not_ew(void) {
    store_ew((uint16_t)~load_ew());
    mem_cycles(21);
}

static void exec_f7_neg_ew(void) {
    store_ew(alu_sub_w(0, load_ew()));
    mem_cycles(21);
}

// F6 group: MUL/IMUL/DIV/IDIV eb
static void exec_f6_mul_eb(void) {
    uint8_t src = load_eb();
    uint16_t result = (uint16_t)registers.al * (uint16_t)src;
    registers.ax = result;
    bool upper = (registers.ah != 0);
    set_flag(VXT_FLAG_CARRY, upper);
    set_flag(VXT_FLAG_OVERFLOW, upper);
    // On the V20, MUL does not update PSZ flags.  This matches real
    // NEC V20 silicon and is also what the BIOS cpu_check tests for.
    if (cpu_state.cpu_type != VXT_CPU_V20)
        set_psz_flags_w(result);
}

static void exec_f6_imul_eb(void) {
    uint8_t src = load_eb();
    int16_t result = (int16_t)(int8_t)registers.al * (int16_t)(int8_t)src;
    registers.ax = (uint16_t)result;
    bool sign_ext = (registers.ah != ((registers.al & 0x80) ? 0xFF : 0x00));
    set_flag(VXT_FLAG_CARRY, sign_ext);
    set_flag(VXT_FLAG_OVERFLOW, sign_ext);
    set_psz_flags_w((uint16_t)result);
}

// F7 group: MUL/IMUL/DIV/IDIV ew
static void exec_f7_mul_ew(void) {
    uint16_t src = load_ew();
    uint32_t result = (uint32_t)registers.ax * (uint32_t)src;
    registers.ax = (uint16_t)result;
    registers.dx = (uint16_t)(result >> 16);
    bool upper = (registers.dx != 0);
    set_flag(VXT_FLAG_CARRY, upper);
    set_flag(VXT_FLAG_OVERFLOW, upper);
    // On the V20, MUL does not update PSZ flags.
    if (cpu_state.cpu_type != VXT_CPU_V20)
        set_psz_flags_w(registers.ax);
}

static void exec_f7_imul_ew(void) {
    uint16_t src = load_ew();
    int32_t result = (int32_t)(int16_t)registers.ax * (int32_t)(int16_t)src;
    registers.ax = (uint16_t)result;
    registers.dx = (uint16_t)((uint32_t)result >> 16);
    bool sign_ext = (registers.dx != ((registers.ax & 0x8000) ? 0xFFFF : 0x0000));
    set_flag(VXT_FLAG_CARRY, sign_ext);
    set_flag(VXT_FLAG_OVERFLOW, sign_ext);
    set_psz_flags_w(registers.ax);
}

// FE group: INC/DEC eb
static void exec_fe_inc_eb(void) {
    store_eb(alu_inc_b(load_eb()));
    mem_cycles(20);
}

static void exec_fe_dec_eb(void) {
    store_eb(alu_dec_b(load_eb()));
    mem_cycles(20);
}

// FF group: INC/DEC ew, CALL/JMP near/far, PUSH m16
static void exec_ff_inc_ew(void) {
    store_ew(alu_inc_w(load_ew()));
    mem_cycles(20);
}

static void exec_ff_dec_ew(void) {
    store_ew(alu_dec_w(load_ew()));
    mem_cycles(20);
}

static void exec_ff_call_near(void) {
    uint16_t ip = load_ew();
    stack_push(registers.ip);
    branch_near(ip);
    mem_cycles(13); // Pastraiser: reg=16, mem=29+EA → 29-16=13
}

static void exec_ff_call_far(void) {
    int ea_seg = get_ea_segment();
    uint16_t ip = read_segment_word(ea_seg, instruction.ea_offset);
    uint16_t cs = read_segment_word(ea_seg, (uint16_t)(instruction.ea_offset + 2));
    stack_push(registers.cs);
    stack_push(registers.ip);
    branch_far(cs, ip);
}

static void exec_ff_jmp_near(void) {
    branch_near(load_ew());
    mem_cycles(7); // Pastraiser: reg=11, mem=18+EA → 18-11=7
}

static void exec_ff_jmp_far(void) {
    int ea_seg = get_ea_segment();
    uint16_t ip = read_segment_word(ea_seg, instruction.ea_offset);
    uint16_t cs = read_segment_word(ea_seg, (uint16_t)(instruction.ea_offset + 2));
    branch_far(cs, ip);
}

static void exec_ff_push_m16(void) {
    registers.sp -= 2;
    write_segment_word(SEG_STACK, registers.sp, load_ew());
    mem_cycles(9); // Pastraiser: reg=15, mem=24+EA → 24-15=9
}

// ── Opcode decode ───────────────────────────────────────────────────────

// V20 0x0F bit-manipulation dispatch, indexed by (ext - 0x10).
static const exec_fn bitop_fns[16] = {
    exec_ext_test1_cl_b,  exec_ext_test1_cl_w,
    exec_ext_clr1_cl_b,   exec_ext_clr1_cl_w,
    exec_ext_set1_cl_b,   exec_ext_set1_cl_w,
    exec_ext_not1_cl_b,   exec_ext_not1_cl_w,
    exec_ext_test1_imm_b, exec_ext_test1_imm_w,
    exec_ext_clr1_imm_b,  exec_ext_clr1_imm_w,
    exec_ext_set1_imm_b,  exec_ext_set1_imm_w,
    exec_ext_not1_imm_b,  exec_ext_not1_imm_w,
};

static void decode_opcode(void) {
    switch (instruction.opcode_byte) {

    // ── ALU r/m,r and r,r/m (Phase 4) ──────────────────────────────
    case 0x00: // ADD eb,rb
        decode_mod_reg_rm();
        instruction.exec = exec_add_eb_rb;
        break;
    case 0x01: // ADD ew,rw
        decode_mod_reg_rm();
        instruction.exec = exec_add_ew_rw;
        break;
    case 0x02: // ADD rb,eb
        decode_mod_reg_rm();
        instruction.exec = exec_add_rb_eb;
        break;
    case 0x03: // ADD rw,ew
        decode_mod_reg_rm();
        instruction.exec = exec_add_rw_ew;
        break;

    case 0x04: // ADD AL,ib
        instruction.ib = decode_fetch_byte();
        instruction.exec = exec_add_al_ib;
        break;
    case 0x05: // ADD AX,iw
        instruction.iw1 = decode_fetch_word();
        instruction.exec = exec_add_ax_iw;
        break;

    case 0x06: // PUSH ES
        instruction.reg_seg = SEG_EXTRA;
        instruction.exec = exec_push_sr;
        break;
    case 0x07: // POP ES
        instruction.reg_seg = SEG_EXTRA;
        instruction.exec = exec_pop_sr;
        break;

    case 0x08: // OR eb,rb
        decode_mod_reg_rm();
        instruction.exec = exec_or_eb_rb;
        break;
    case 0x09: // OR ew,rw
        decode_mod_reg_rm();
        instruction.exec = exec_or_ew_rw;
        break;
    case 0x0A: // OR rb,eb
        decode_mod_reg_rm();
        instruction.exec = exec_or_rb_eb;
        break;
    case 0x0B: // OR rw,ew
        decode_mod_reg_rm();
        instruction.exec = exec_or_rw_ew;
        break;

    case 0x0C: // OR AL,ib
        instruction.ib = decode_fetch_byte();
        instruction.exec = exec_or_al_ib;
        break;
    case 0x0D: // OR AX,iw
        instruction.iw1 = decode_fetch_word();
        instruction.exec = exec_or_ax_iw;
        break;

    case 0x0E: // PUSH CS
        instruction.reg_seg = SEG_CODE;
        instruction.exec = exec_push_sr;
        break;
    case 0x0F:
        if (cpu_state.cpu_type == VXT_CPU_V20) {
            // V20: 0x0F is an extension prefix for two-byte opcodes.
            uint8_t ext = decode_fetch_byte();
            cpu_state.ex_cycles += 1; // One-cycle delay after 0x0F.

            // Bit manipulation (TEST1/CLR1/SET1/NOT1)
            if (ext >= 0x10 && ext <= 0x1F) {
                decode_mod_reg_rm();
                if (ext & 0x08)
                    instruction.ib = decode_fetch_byte();
                instruction.exec = bitop_fns[ext - 0x10];
                break;
            }

            switch (ext) {
            case 0x20: instruction.exec = exec_ext_add4s; break;
            case 0x22: instruction.exec = exec_ext_sub4s; break;
            case 0x26: instruction.exec = exec_ext_cmp4s; break;
            case 0x28:
                decode_mod_reg_rm();
                instruction.exec = exec_ext_rol4;
                break;
            case 0x2A:
                decode_mod_reg_rm();
                instruction.exec = exec_ext_ror4;
                break;
            case 0x31:
                decode_mod_reg_rm();
                instruction.exec = exec_ext_ins;
                break;
            case 0x33:
                decode_mod_reg_rm();
                instruction.exec = exec_ext_ext;
                break;
            case 0x39:
                decode_mod_reg_rm();
                instruction.ib = decode_fetch_byte();
                instruction.exec = exec_ext_ins_imm;
                break;
            case 0x3B:
                decode_mod_reg_rm();
                instruction.ib = decode_fetch_byte();
                instruction.exec = exec_ext_ext_imm;
                break;
            default:
                // Unrecognised extended opcode: treat as invalid.
                instruction.exec = NULL;
                break;
            }
        } else {
            // 8088: POP CS (undocumented)
            instruction.undocumented = true;
            instruction.reg_seg = SEG_CODE;
            instruction.exec = exec_pop_sr;
        }
        break;

    case 0x10: // ADC eb,rb
        decode_mod_reg_rm();
        instruction.exec = exec_adc_eb_rb;
        break;
    case 0x11: // ADC ew,rw
        decode_mod_reg_rm();
        instruction.exec = exec_adc_ew_rw;
        break;
    case 0x12: // ADC rb,eb
        decode_mod_reg_rm();
        instruction.exec = exec_adc_rb_eb;
        break;
    case 0x13: // ADC rw,ew
        decode_mod_reg_rm();
        instruction.exec = exec_adc_rw_ew;
        break;

    case 0x14: // ADC AL,ib
        instruction.ib = decode_fetch_byte();
        instruction.exec = exec_adc_al_ib;
        break;
    case 0x15: // ADC AX,iw
        instruction.iw1 = decode_fetch_word();
        instruction.exec = exec_adc_ax_iw;
        break;

    case 0x16: // PUSH SS
        instruction.reg_seg = SEG_STACK;
        instruction.exec = exec_push_sr;
        break;
    case 0x17: // POP SS
        instruction.reg_seg = SEG_STACK;
        instruction.exec = exec_pop_sr;
        break;

    case 0x18: // SBB eb,rb
        decode_mod_reg_rm();
        instruction.exec = exec_sbb_eb_rb;
        break;
    case 0x19: // SBB ew,rw
        decode_mod_reg_rm();
        instruction.exec = exec_sbb_ew_rw;
        break;
    case 0x1A: // SBB rb,eb
        decode_mod_reg_rm();
        instruction.exec = exec_sbb_rb_eb;
        break;
    case 0x1B: // SBB rw,ew
        decode_mod_reg_rm();
        instruction.exec = exec_sbb_rw_ew;
        break;

    case 0x1C: // SBB AL,ib
        instruction.ib = decode_fetch_byte();
        instruction.exec = exec_sbb_al_ib;
        break;
    case 0x1D: // SBB AX,iw
        instruction.iw1 = decode_fetch_word();
        instruction.exec = exec_sbb_ax_iw;
        break;

    case 0x1E: // PUSH DS
        instruction.reg_seg = SEG_DATA;
        instruction.exec = exec_push_sr;
        break;
    case 0x1F: // POP DS
        instruction.reg_seg = SEG_DATA;
        instruction.exec = exec_pop_sr;
        break;

    case 0x20: // AND eb,rb
        decode_mod_reg_rm();
        instruction.exec = exec_and_eb_rb;
        break;
    case 0x21: // AND ew,rw
        decode_mod_reg_rm();
        instruction.exec = exec_and_ew_rw;
        break;
    case 0x22: // AND rb,eb
        decode_mod_reg_rm();
        instruction.exec = exec_and_rb_eb;
        break;
    case 0x23: // AND rw,ew
        decode_mod_reg_rm();
        instruction.exec = exec_and_rw_ew;
        break;

    case 0x24: // AND AL,ib
        instruction.ib = decode_fetch_byte();
        instruction.exec = exec_and_al_ib;
        break;
    case 0x25: // AND AX,iw
        instruction.iw1 = decode_fetch_word();
        instruction.exec = exec_and_ax_iw;
        break;

    case 0x27: // DAA
        instruction.exec = exec_daa;
        break;

    case 0x28: // SUB eb,rb
        decode_mod_reg_rm();
        instruction.exec = exec_sub_eb_rb;
        break;
    case 0x29: // SUB ew,rw
        decode_mod_reg_rm();
        instruction.exec = exec_sub_ew_rw;
        break;
    case 0x2A: // SUB rb,eb
        decode_mod_reg_rm();
        instruction.exec = exec_sub_rb_eb;
        break;
    case 0x2B: // SUB rw,ew
        decode_mod_reg_rm();
        instruction.exec = exec_sub_rw_ew;
        break;

    case 0x2C: // SUB AL,ib
        instruction.ib = decode_fetch_byte();
        instruction.exec = exec_sub_al_ib;
        break;
    case 0x2D: // SUB AX,iw
        instruction.iw1 = decode_fetch_word();
        instruction.exec = exec_sub_ax_iw;
        break;

    case 0x2F: // DAS
        instruction.exec = exec_das;
        break;

    case 0x30: // XOR eb,rb
        decode_mod_reg_rm();
        instruction.exec = exec_xor_eb_rb;
        break;
    case 0x31: // XOR ew,rw
        decode_mod_reg_rm();
        instruction.exec = exec_xor_ew_rw;
        break;
    case 0x32: // XOR rb,eb
        decode_mod_reg_rm();
        instruction.exec = exec_xor_rb_eb;
        break;
    case 0x33: // XOR rw,ew
        decode_mod_reg_rm();
        instruction.exec = exec_xor_rw_ew;
        break;

    case 0x34: // XOR AL,ib
        instruction.ib = decode_fetch_byte();
        instruction.exec = exec_xor_al_ib;
        break;
    case 0x35: // XOR AX,iw
        instruction.iw1 = decode_fetch_word();
        instruction.exec = exec_xor_ax_iw;
        break;

    case 0x37: // AAA
        instruction.exec = exec_aaa;
        break;

    case 0x38: // CMP eb,rb
        decode_mod_reg_rm();
        instruction.exec = exec_cmp_eb_rb;
        break;
    case 0x39: // CMP ew,rw
        decode_mod_reg_rm();
        instruction.exec = exec_cmp_ew_rw;
        break;
    case 0x3A: // CMP rb,eb
        decode_mod_reg_rm();
        instruction.exec = exec_cmp_rb_eb;
        break;
    case 0x3B: // CMP rw,ew
        decode_mod_reg_rm();
        instruction.exec = exec_cmp_rw_ew;
        break;

    case 0x3C: // CMP AL,ib
        instruction.ib = decode_fetch_byte();
        instruction.exec = exec_cmp_al_ib;
        break;
    case 0x3D: // CMP AX,iw
        instruction.iw1 = decode_fetch_word();
        instruction.exec = exec_cmp_ax_iw;
        break;

    case 0x3F: // AAS
        instruction.exec = exec_aas;
        break;

    // ── INC/DEC r16 ────────────────────────────────────────────────
    case 0x40: case 0x41: case 0x42: case 0x43:
    case 0x44: case 0x45: case 0x46: case 0x47:
        instruction.reg_gen = instruction.opcode_byte - 0x40;
        instruction.exec = exec_inc_rw;
        break;

    case 0x48: case 0x49: case 0x4A: case 0x4B:
    case 0x4C: case 0x4D: case 0x4E: case 0x4F:
        instruction.reg_gen = instruction.opcode_byte - 0x48;
        instruction.exec = exec_dec_rw;
        break;

    // ── PUSH/POP r16 ──────────────────────────────────────────────
    case 0x50: case 0x51: case 0x52: case 0x53:
    case 0x55: case 0x56: case 0x57:
        instruction.reg_gen = instruction.opcode_byte - 0x50;
        instruction.exec = exec_push_rw;
        break;
    case 0x54: // PUSH SP (special case)
        instruction.exec = exec_push_sp;
        break;

    case 0x58: case 0x59: case 0x5A: case 0x5B:
    case 0x5D: case 0x5E: case 0x5F:
        instruction.reg_gen = instruction.opcode_byte - 0x58;
        instruction.exec = exec_pop_rw;
        break;
    case 0x5C: // POP SP (special case)
        instruction.exec = exec_pop_sp;
        break;

    // ── 186-only opcodes (0x60-0x6F) ─────────────────────────────────
    case 0x60:
        instruction.exec = exec_v20_pusha;
        break;
    case 0x61:
        instruction.exec = exec_v20_popa;
        break;
    case 0x62:
        decode_mod_reg_rm();
        instruction.exec = exec_v20_bound;
        break;
    case 0x68:
        instruction.iw1 = decode_fetch_word();
        instruction.exec = exec_v20_push_iw;
        break;
    case 0x69:
        decode_mod_reg_rm();
        instruction.iw1 = decode_fetch_word();
        instruction.exec = exec_v20_imul_rw_ew_iw;
        break;
    case 0x6A:
        instruction.ib = decode_fetch_byte();
        instruction.exec = exec_v20_push_ib;
        break;
    case 0x6B:
        decode_mod_reg_rm();
        instruction.ib = decode_fetch_byte();
        instruction.exec = exec_v20_imul_rw_ew_ib;
        break;
    case 0x6C:
        instruction.exec = exec_v20_insb;
        break;
    case 0x6D:
        instruction.exec = exec_v20_insw;
        break;
    case 0x6E:
        instruction.exec = exec_v20_outsb;
        break;
    case 0x6F:
        instruction.exec = exec_v20_outsw;
        break;

    // ── Jcc (0x70-0x7F) ──────────────────────────────────────────────
    case 0x70: case 0x71: case 0x72: case 0x73:
    case 0x74: case 0x75: case 0x76: case 0x77:
    case 0x78: case 0x79: case 0x7A: case 0x7B:
    case 0x7C: case 0x7D: case 0x7E: case 0x7F:
        instruction.ib = decode_fetch_byte();
        instruction.exec = exec_jcc;
        break;

    // ── ALU group 80/82: eb,ib ─────────────────────────────────────
    case 0x82:
        instruction.undocumented = true;
        // fallthrough
    case 0x80:
        decode_mod_reg_rm();
        instruction.ib = decode_fetch_byte();
        instruction.exec = grp1_eb_fns[instruction.reg];
        break;

    // ── ALU group 81: ew,iw ────────────────────────────────────────
    case 0x81:
        decode_mod_reg_rm();
        instruction.iw1 = decode_fetch_word();
        instruction.exec = grp1_ew_fns[instruction.reg];
        break;

    // ── ALU group 83: ew,sign-extended ib (reuses group 81 handlers) ─
    case 0x83:
        decode_mod_reg_rm();
        instruction.iw1 = (uint16_t)(int16_t)(int8_t)decode_fetch_byte();
        instruction.exec = grp1_ew_fns[instruction.reg];
        break;

    // ── TEST/XCHG/MOV r/m ──────────────────────────────────────────
    case 0x84: // TEST eb,rb
        decode_mod_reg_rm();
        instruction.exec = exec_test_eb_rb;
        break;
    case 0x85: // TEST ew,rw
        decode_mod_reg_rm();
        instruction.exec = exec_test_ew_rw;
        break;
    case 0x86: // XCHG eb,rb
        decode_mod_reg_rm();
        instruction.exec = exec_xchg_eb_rb;
        break;
    case 0x87: // XCHG ew,rw
        decode_mod_reg_rm();
        instruction.exec = exec_xchg_ew_rw;
        break;
    case 0x88: // MOV eb,rb
        decode_mod_reg_rm();
        instruction.exec = exec_mov_eb_rb;
        break;
    case 0x89: // MOV ew,rw
        decode_mod_reg_rm();
        instruction.exec = exec_mov_ew_rw;
        break;
    case 0x8A: // MOV rb,eb
        decode_mod_reg_rm();
        instruction.exec = exec_mov_rb_eb;
        break;
    case 0x8B: // MOV rw,ew
        decode_mod_reg_rm();
        instruction.exec = exec_mov_rw_ew;
        break;
    case 0x8C: // MOV ew,SR
        decode_mod_reg_rm();
        instruction.exec = exec_mov_ew_sr;
        break;
    case 0x8D: // LEA rw,m
        decode_mod_reg_rm();
        instruction.exec = exec_lea;
        break;
    case 0x8E: // MOV SR,ew
        decode_mod_reg_rm();
        instruction.exec = exec_mov_sr_ew;
        break;
    case 0x8F: // POP m16
        decode_mod_reg_rm();
        instruction.exec = exec_pop_m16;
        break;

    // ── NOP / XCHG AX,r16 ─────────────────────────────────────────
    case 0x90: // NOP
        instruction.exec = exec_nop;
        break;
    case 0x91: case 0x92: case 0x93: case 0x94:
    case 0x95: case 0x96: case 0x97:
        instruction.reg_gen = instruction.opcode_byte - 0x90;
        instruction.exec = exec_xchg_ax;
        break;

    // ── CBW / CWD ──────────────────────────────────────────────────
    case 0x98:
        instruction.exec = exec_cbw;
        break;
    case 0x99:
        instruction.exec = exec_cwd;
        break;

    case 0x9A: // CALL cd
        instruction.iw1 = decode_fetch_word();
        instruction.iw2 = decode_fetch_word();
        instruction.exec = exec_call_far;
        break;
    case 0x9B: // WAIT (no coprocessor -- NOP)
        instruction.exec = exec_nop;
        break;

    case 0x9C: // PUSHF
        instruction.exec = exec_pushf;
        break;
    case 0x9D: // POPF
        instruction.exec = exec_popf;
        break;
    case 0x9E: // SAHF
        instruction.exec = exec_sahf;
        break;
    case 0x9F: // LAHF
        instruction.exec = exec_lahf;
        break;

    // ── MOV moffs ──────────────────────────────────────────────────
    case 0xA0:
        instruction.iw1 = decode_fetch_word();
        instruction.exec = exec_mov_al_moffs;
        break;
    case 0xA1:
        instruction.iw1 = decode_fetch_word();
        instruction.exec = exec_mov_ax_moffs;
        break;
    case 0xA2:
        instruction.iw1 = decode_fetch_word();
        instruction.exec = exec_mov_moffs_al;
        break;
    case 0xA3:
        instruction.iw1 = decode_fetch_word();
        instruction.exec = exec_mov_moffs_ax;
        break;

    // ── String ops ─────────────────────────────────────────────────
    case 0xA4: instruction.exec = exec_movsb; break;
    case 0xA5: instruction.exec = exec_movsw; break;
    case 0xA6: instruction.exec = exec_cmpsb; break;
    case 0xA7: instruction.exec = exec_cmpsw; break;

    case 0xA8: // TEST AL,ib
        instruction.ib = decode_fetch_byte();
        instruction.exec = exec_test_al_ib;
        break;
    case 0xA9: // TEST AX,iw
        instruction.iw1 = decode_fetch_word();
        instruction.exec = exec_test_ax_iw;
        break;

    case 0xAA: instruction.exec = exec_stosb; break;
    case 0xAB: instruction.exec = exec_stosw; break;
    case 0xAC: instruction.exec = exec_lodsb; break;
    case 0xAD: instruction.exec = exec_lodsw; break;
    case 0xAE: instruction.exec = exec_scasb; break;
    case 0xAF: instruction.exec = exec_scasw; break;

    // ── MOV r,imm ──────────────────────────────────────────────────
    case 0xB0: case 0xB1: case 0xB2: case 0xB3:
    case 0xB4: case 0xB5: case 0xB6: case 0xB7:
        instruction.reg_gen = instruction.opcode_byte - 0xB0;
        instruction.ib = decode_fetch_byte();
        instruction.exec = exec_mov_rb_ib;
        break;
    case 0xB8: case 0xB9: case 0xBA: case 0xBB:
    case 0xBC: case 0xBD: case 0xBE: case 0xBF:
        instruction.reg_gen = instruction.opcode_byte - 0xB8;
        instruction.iw1 = decode_fetch_word();
        instruction.exec = exec_mov_rw_iw;
        break;

    // ── Shift by immediate (186) / RET near ───────────────────────
    case 0xC0:
        decode_mod_reg_rm();
        cpu_state.shift_count = decode_fetch_byte();
        instruction.exec = exec_v20_shift_eb_ib;
        break;
    case 0xC1:
        decode_mod_reg_rm();
        cpu_state.shift_count = decode_fetch_byte();
        instruction.exec = exec_v20_shift_ew_ib;
        break;
    case 0xC2:
        instruction.iw1 = decode_fetch_word();
        instruction.exec = exec_ret_near_imm;
        break;
    case 0xC3:
        instruction.exec = exec_ret_near;
        break;

    // ── LES / LDS ──────────────────────────────────────────────────
    case 0xC4: // LES rw,m
        decode_mod_reg_rm();
        instruction.exec = exec_les;
        break;
    case 0xC5: // LDS rw,m
        decode_mod_reg_rm();
        instruction.exec = exec_lds;
        break;

    // ── MOV r/m,imm ────────────────────────────────────────────────
    case 0xC6: // MOV eb,ib
        decode_mod_reg_rm();
        instruction.ib = decode_fetch_byte();
        instruction.exec = exec_mov_eb_ib;
        break;
    case 0xC7: // MOV ew,iw
        decode_mod_reg_rm();
        instruction.iw1 = decode_fetch_word();
        instruction.exec = exec_mov_ew_iw;
        break;

    // ── ENTER / LEAVE (186) / RET far ─────────────────────────────
    case 0xC8:
        instruction.iw1 = decode_fetch_word();
        instruction.ib = decode_fetch_byte();
        instruction.exec = exec_v20_enter;
        break;
    case 0xC9:
        instruction.exec = exec_v20_leave;
        break;
    case 0xCA:
        instruction.iw1 = decode_fetch_word();
        instruction.exec = exec_ret_far_imm;
        break;
    case 0xCB:
        instruction.exec = exec_ret_far;
        break;

    // ── INT / INTO / IRET ──────────────────────────────────────────
    case 0xCC:
        instruction.exec = exec_int3;
        break;
    case 0xCD:
        instruction.ib = decode_fetch_byte();
        instruction.exec = exec_int_ib;
        break;
    case 0xCE:
        instruction.exec = exec_into;
        break;
    case 0xCF:
        instruction.exec = exec_iret;
        break;

    // ── Shift/rotate (D0-D3) ───────────────────────────────────────
    case 0xD0: // Shift eb,1
        decode_shift_common();
        cpu_state.shift_count = 1;
        instruction.exec = exec_shift1_eb;
        break;
    case 0xD1: // Shift ew,1
        decode_shift_common();
        cpu_state.shift_count = 1;
        instruction.exec = exec_shift1_ew;
        break;
    case 0xD2: // Shift eb,CL
        decode_shift_common();
        cpu_state.shift_count = registers.cl;
        instruction.exec = exec_shiftcl_eb;
        break;
    case 0xD3: // Shift ew,CL
        decode_shift_common();
        cpu_state.shift_count = registers.cl;
        instruction.exec = exec_shiftcl_ew;
        break;

    case 0xD4: // AAM
        instruction.ib = decode_fetch_byte();
        instruction.exec = exec_aam;
        break;
    case 0xD5: // AAD
        instruction.ib = decode_fetch_byte();
        instruction.exec = exec_aad;
        break;
    case 0xD6:
        if (cpu_state.cpu_type == VXT_CPU_V20) {
            // V20: D6 performs XLAT (not SALC). Takes ~14-18 cycles more
            // than the normal D7 XLAT.
            instruction.exec = exec_xlat;
            cpu_state.ex_cycles += 16; // Approximate penalty over D7.
        } else {
            // 8088: SALC (undocumented)
            instruction.undocumented = true;
            instruction.exec = exec_salc;
        }
        break;
    case 0xD7: // XLAT
        instruction.exec = exec_xlat;
        break;

    // ── ESC (no 8087 -- consume ModR/M, NOP) ──────────────────────
    case 0xD8: case 0xD9: case 0xDA: case 0xDB:
    case 0xDC: case 0xDD: case 0xDE: case 0xDF:
        // ESC: FPU coprocessor escape (no 8087 installed -- consume ModR/M, NOP).
        decode_mod_reg_rm();
        instruction.exec = exec_nop;
        break;

    // ── LOOP/LOOPZ/LOOPNZ/JCXZ ────────────────────────────────────
    case 0xE0:
        instruction.ib = decode_fetch_byte();
        instruction.exec = exec_loopnz;
        break;
    case 0xE1:
        instruction.ib = decode_fetch_byte();
        instruction.exec = exec_loopz;
        break;
    case 0xE2:
        instruction.ib = decode_fetch_byte();
        instruction.exec = exec_loop;
        break;
    case 0xE3:
        instruction.ib = decode_fetch_byte();
        instruction.exec = exec_jcxz;
        break;

    // ── IN/OUT immediate port ──────────────────────────────────────
    case 0xE4:
        instruction.ib = decode_fetch_byte();
        instruction.exec = exec_in_al_ib;
        break;
    case 0xE5:
        instruction.ib = decode_fetch_byte();
        instruction.exec = exec_in_ax_ib;
        break;
    case 0xE6:
        instruction.ib = decode_fetch_byte();
        instruction.exec = exec_out_ib_al;
        break;
    case 0xE7:
        instruction.ib = decode_fetch_byte();
        instruction.exec = exec_out_ib_ax;
        break;

    // ── CALL/JMP near/far/short ────────────────────────────────────
    case 0xE8:
        instruction.iw1 = decode_fetch_word();
        instruction.exec = exec_call_near;
        break;
    case 0xE9:
        instruction.iw1 = decode_fetch_word();
        instruction.exec = exec_jmp_near;
        break;
    case 0xEA:
        instruction.iw1 = decode_fetch_word();
        instruction.iw2 = decode_fetch_word();
        instruction.exec = exec_jmp_far;
        break;
    case 0xEB:
        instruction.ib = decode_fetch_byte();
        instruction.exec = exec_jmp_short;
        break;

    // ── IN/OUT DX port ─────────────────────────────────────────────
    case 0xEC: instruction.exec = exec_in_al_dx;  break;
    case 0xED: instruction.exec = exec_in_ax_dx;  break;
    case 0xEE: instruction.exec = exec_out_dx_al; break;
    case 0xEF: instruction.exec = exec_out_dx_ax; break;

    // ── HLT ──────────────────────────────────────────────────────────
    case 0xF4: instruction.exec = exec_hlt; break;

    // ── Flag manipulation ──────────────────────────────────────────
    case 0xF5: instruction.exec = exec_cmc; break;

    // ── F6 group: byte unary ───────────────────────────────────────
    case 0xF6:
        decode_mod_reg_rm();
        switch (instruction.reg) {
        case 0: case 1: // TEST eb,ib
            instruction.ib = decode_fetch_byte();
            instruction.exec = exec_f6_test_eb_ib;
            break;
        case 2: // NOT eb
            instruction.exec = exec_f6_not_eb;
            break;
        case 3: // NEG eb
            instruction.exec = exec_f6_neg_eb;
            break;
        case 4: // MUL eb
            instruction.exec = exec_f6_mul_eb;
            break;
        case 5: // IMUL eb
            instruction.exec = exec_f6_imul_eb;
            break;
        case 6: // DIV eb
            instruction.exec = exec_f6_div_eb;
            break;
        case 7: // IDIV eb
            instruction.exec = exec_f6_idiv_eb;
            break;
        }
        break;

    // ── F7 group: word unary ───────────────────────────────────────
    case 0xF7:
        decode_mod_reg_rm();
        switch (instruction.reg) {
        case 0: case 1: // TEST ew,iw
            instruction.iw1 = decode_fetch_word();
            instruction.exec = exec_f7_test_ew_iw;
            break;
        case 2: // NOT ew
            instruction.exec = exec_f7_not_ew;
            break;
        case 3: // NEG ew
            instruction.exec = exec_f7_neg_ew;
            break;
        case 4: // MUL ew
            instruction.exec = exec_f7_mul_ew;
            break;
        case 5: // IMUL ew
            instruction.exec = exec_f7_imul_ew;
            break;
        case 6: // DIV ew
            instruction.exec = exec_f7_div_ew;
            break;
        case 7: // IDIV ew
            instruction.exec = exec_f7_idiv_ew;
            break;
        }
        break;

    case 0xF8: instruction.exec = exec_clc; break;
    case 0xF9: instruction.exec = exec_stc; break;
    case 0xFA: instruction.exec = exec_cli; break;
    case 0xFB: instruction.exec = exec_sti; break;
    case 0xFC: instruction.exec = exec_cld; break;
    case 0xFD: instruction.exec = exec_std; break;

    // ── FE group: INC/DEC eb + undocumented aliases of FF /2-/7 ────
    // On real 8088 silicon, 0xFE and 0xFF share microcode ROM entries
    // for reg fields 2-7.  The byte/word bit is only meaningful for
    // /0 (INC) and /1 (DEC).
    case 0xFE:
        decode_mod_reg_rm();
        switch (instruction.reg) {
        case 0: instruction.exec = exec_fe_inc_eb;    break;
        case 1: instruction.exec = exec_fe_dec_eb;    break;
        case 2: instruction.undocumented = true; instruction.exec = exec_ff_call_near; break;
        case 3:
            if (cpu_state.cpu_type == VXT_CPU_V20 && instruction.mod == 3) {
                // V20: FE.3 with register mode halts the CPU.
                instruction.exec = exec_hlt;
            } else {
                instruction.undocumented = true; instruction.exec = exec_ff_call_far;
            }
            break;
        case 4: instruction.undocumented = true; instruction.exec = exec_ff_jmp_near;  break;
        case 5:
            if (cpu_state.cpu_type == VXT_CPU_V20 && instruction.mod == 3) {
                // V20: FE.5 with register mode halts the CPU.
                instruction.exec = exec_hlt;
            } else {
                instruction.undocumented = true; instruction.exec = exec_ff_jmp_far;
            }
            break;
        case 6: case 7: instruction.undocumented = true; instruction.exec = exec_ff_push_m16; break;
        }
        break;

    // ── FF group: INC/DEC ew, CALL/JMP, PUSH ───────────────────────
    case 0xFF:
        decode_mod_reg_rm();
        switch (instruction.reg) {
        case 0: instruction.exec = exec_ff_inc_ew;    break;
        case 1: instruction.exec = exec_ff_dec_ew;    break;
        case 2: instruction.exec = exec_ff_call_near; break;
        case 3: instruction.exec = exec_ff_call_far;  break;
        case 4: instruction.exec = exec_ff_jmp_near;  break;
        case 5: instruction.exec = exec_ff_jmp_far;   break;
        case 6: case 7: instruction.exec = exec_ff_push_m16; break;
        }
        break;

    default:
        // Unreachable: all 256 opcode bytes are covered above. Defensive only.
        instruction.undocumented = true;
        break;
    }

    // Charge EA cycles accumulated during ModR/M decode.
    cpu_state.ex_cycles += instruction.ea_cycles;
}

// ── Flags validation ────────────────────────────────────────────────────

static uint16_t validate_flags(uint16_t flags) {
    return (flags & VXT_VALID_FLAGS) | cpu_state.reserved_flags;
}

// ── Interrupt checking ──────────────────────────────────────────────────

static void check_interrupts(void) {
    bool trap     = (registers.flags & VXT_FLAG_TRAP) != 0;
    bool int_flag = (registers.flags & VXT_FLAG_INTERRUPT) != 0;

    if (trap && !cpu_state.trap) {
        cpu_state.trap = int_flag;
        trigger_interrupt(1); // INT 1: debug single-step
    } else if (int_flag) {
        cpu_state.halt = false;
        cpu_state.trap = false;

        int vector = vxt_bus_pic_next();
        if (vector >= 0)
            trigger_interrupt((uint8_t)vector);
    } else if (cpu_state.cpu_type == VXT_CPU_V20 && cpu_state.halt) {
        // V20: INTR always wakes from HLT even when IF=0.
        // Check if an interrupt is pending without acknowledging it.
        int vector = vxt_bus_pic_next();
        if (vector >= 0) {
            cpu_state.halt = false;
            // Do NOT execute the interrupt handler; just resume.
        }
    }
}

// ── Public API ──────────────────────────────────────────────────────────

void vxt_cpu_init(vxt_cpu_type_t type) {
    cpu_state.cpu_type = type;

    // Bit 1 is always set, as are bits 12-15 (both 8088 and V20).
    cpu_state.reserved_flags = VXT_FLAG_RESERVED_0 | VXT_FLAG_RESERVED_HIGH;
}

void vxt_cpu_reset(void) {
    bool debug = registers.debug;
    registers = (vxt_registers_t){0};
    registers.debug = debug;
    registers.flags = validate_flags(0);
    registers.ip    = 0;
    registers.cs    = 0xFFFF;

    instruction.rep_prefix = 0;
    cpu_state.flush = false;
    cpu_state.halt  = false;
    cpu_state.trap  = false;
    cpu_state.div_zero = false;
    pq_clear();
}

vxt_step_t vxt_cpu_step(void) {
    cpu_state.ex_cycles = 0;
    cpu_state.bu_cycles = 0;

    // Halt state: spin doing nothing until an interrupt clears halt.
    // Charges a flat 1 cycle per step (no EU/BIU overlap while halted).
    if (cpu_state.halt) {
        cpu_state.ex_cycles = 1;
        check_interrupts();
        return (vxt_step_t){.cycles = 1};
    }

    // Phase 1: Prepare (skip phases 1-3 if continuing a REP iteration).
    // Phase 2: Prefix
    // Phase 3: Decode
    if (instruction.rep_prefix == 0) {
        decode_prepare();
        decode_prefix();
        cpu_apply_remap(&instruction.opcode_byte, &instruction.undocumented);
        decode_opcode();

        // Advance IP past the instruction bytes.
        registers.ip += (uint16_t)instruction.stream.size;
    }

    // Phase 4: Execute.
    bool div_zero = false;

    bool invalid = false;

    if (instruction.exec) {
        if (instruction.rep_prefix != 0 && registers.cx == 0) {
            // REP / REPNC / REPC with CX=0: done, consume 1 cycle.
            instruction.rep_prefix = 0;
            cpu_state.ex_cycles = 1;
        } else {
            instruction.exec();
            cpu_cycles_apply();
            div_zero = cpu_state.div_zero;
        }
    } else {
        // No exec handler (invalid opcode).
        cpu_state.ex_cycles = 3; // Same timing as NOP.
        instruction.rep_prefix = 0;
        invalid = true;
    }

    // Flag undocumented instruction execution for the debugger.
    if (instruction.undocumented)
        registers.debug = true;

    // Phase 5: REP / REPNC / REPC post-processing.
    if (instruction.rep_prefix != 0) {
        registers.cx -= 1;

        // For CMPS/SCAS, check zero flag termination condition.
        switch (instruction.opcode_byte) {
        case 0xA6: case 0xA7: case 0xAE: case 0xAF:
            if (instruction.rep_prefix == 0xF2) {
                // REPNE/REPNZ: stop if ZF=1.
                if (registers.flags & VXT_FLAG_ZERO)
                    instruction.rep_prefix = 0;
            } else if (instruction.rep_prefix == 0xF3) {
                // REP/REPE: stop if ZF=0.
                if (!(registers.flags & VXT_FLAG_ZERO))
                    instruction.rep_prefix = 0;
            }
            // REPNC: stop if CF=1.
            if (instruction.rep_prefix == 0x64 && (registers.flags & VXT_FLAG_CARRY))
                instruction.rep_prefix = 0;
            // REPC: stop if CF=0.
            if (instruction.rep_prefix == 0x65 && !(registers.flags & VXT_FLAG_CARRY))
                instruction.rep_prefix = 0;
            break;
        }
    }

    // Phase 6: Interrupt checking.
    check_interrupts();

    // Phase 7: Prefetch queue update.
    if (cpu_state.flush) {
        cpu_state.flush = false;
        pq_clear();
    } else {
        // Fill prefetch queue with idle bus cycles.
        // Budget: how many bytes the BIU can fetch while the EU was busy.
        int budget = ((int)cpu_state.ex_cycles - (int)cpu_state.bu_cycles) / VXT_CYCLES_PER_FETCH;
        for (int i = 0; i < budget; i++) {
            if (cpu_state.pq_len >= VXT_PREFETCH_QUEUE_SIZE)
                break;
            uint8_t data = read_segment_byte(SEG_CODE,
                (uint16_t)(registers.ip + cpu_state.pq_len));
            pq_push(data);
        }
    }

    // Cycle count is the greater of EU and BIU cycles.
    unsigned cycles = cpu_state.ex_cycles;
    if (cpu_state.bu_cycles > cycles)
        cycles = cpu_state.bu_cycles;

    return (vxt_step_t){
        .cycles       = cycles,
        .repeat       = (instruction.rep_prefix != 0),
        .div_zero     = div_zero,
        .undocumented = instruction.undocumented,
        .invalid      = invalid,
    };
}

vxt_registers_t *vxt_cpu_registers(void) {
    return &registers;
}

void vxt_cpu_exec_cycles(unsigned int cycles) {
    cpu_state.ex_cycles += cycles;
}
