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

// Cycle-count lookup tables for 8088 and NEC V20.
//
// The base tables give the execution-unit cycle cost for each primary opcode.
// A value of 0 means "dynamic -- handled by the exec handler".
// Group tables (F6, F7, FE, FF) give per-reg cycle overrides.
//
// These tables replace hardcoded cycle constants scattered through exec
// handlers.  Handlers that have purely dynamic costs (e.g. shifts by CL,
// conditional branches, string ops with REP) keep their runtime additions;
// everything static moves here.
//
// Sources: Intel 8088 timings (Pastraiser), NEC V20 datasheet, MartyPC
// blog posts, and direct measurement against MOO test CYCL chunks.

#include "cpu_cycles.h"
#include "cpu_internal.h"

// ── Helpers ─────────────────────────────────────────────────────────────

// clang-format off

// ── 8088 base cycle table ───────────────────────────────────────────────

const uint16_t cpu_cycles_base_8088[256] = {
    // 0x00-0x0F
    // 0x00 ADD eb,rb   0x01 ADD ew,rw   0x02 ADD rb,eb   0x03 ADD rw,ew
    // 0x04 ADD AL,ib   0x05 ADD AX,iw   0x06 PUSH ES     0x07 POP ES
    // 0x08 OR  eb,rb   0x09 OR  ew,rw   0x0A OR  rb,eb   0x0B OR  rw,ew
    // 0x0C OR  AL,ib   0x0D OR  AX,iw   0x0E PUSH CS     0x0F POP CS
    3,  3,  3,  3,   4,  4,  14, 12,   3,  3,  3,  3,   4,  4,  14, 12,

    // 0x10-0x1F
    // 0x10 ADC eb,rb   0x11 ADC ew,rw   0x12 ADC rb,eb   0x13 ADC rw,ew
    // 0x14 ADC AL,ib   0x15 ADC AX,iw   0x16 PUSH SS     0x17 POP SS
    // 0x18 SBB eb,rb   0x19 SBB ew,rw   0x1A SBB rb,eb   0x1B SBB rw,ew
    // 0x1C SBB AL,ib   0x1D SBB AX,iw   0x1E PUSH DS     0x1F POP DS
    3,  3,  3,  3,   4,  4,  14, 12,   3,  3,  3,  3,   4,  4,  14, 12,

    // 0x20-0x2F
    // 0x20 AND eb,rb   0x21 AND ew,rw   0x22 AND rb,eb   0x23 AND rw,ew
    // 0x24 AND AL,ib   0x25 AND AX,iw   0x26 SEG=ES      0x27 DAA
    // 0x28 SUB eb,rb   0x29 SUB ew,rw   0x2A SUB rb,eb   0x2B SUB rw,ew
    // 0x2C SUB AL,ib   0x2D SUB AX,iw   0x2E SEG=CS      0x2F DAS
    3,  3,  3,  3,   4,  4,   0,  4,   3,  3,  3,  3,   4,  4,   0,  4,

    // 0x30-0x3F
    // 0x30 XOR eb,rb   0x31 XOR ew,rw   0x32 XOR rb,eb   0x33 XOR rw,ew
    // 0x34 XOR AL,ib   0x35 XOR AX,iw   0x36 SEG=SS      0x37 AAA
    // 0x38 CMP eb,rb   0x39 CMP ew,rw   0x3A CMP rb,eb   0x3B CMP rw,ew
    // 0x3C CMP AL,ib   0x3D CMP AX,iw   0x3E SEG=DS      0x3F AAS
    3,  3,  3,  3,   4,  4,   0,  8,   3,  3,  3,  3,   4,  4,   0,  8,

    // 0x40-0x4F  INC/DEC r16
    3,  3,  3,  3,   3,  3,  3,  3,   3,  3,  3,  3,   3,  3,  3,  3,

    // 0x50-0x5F  PUSH/POP r16 (0x54 PUSH SP, 0x5C POP SP are special)
    15, 15, 15, 15,  15, 15, 15, 15,  12, 12, 12, 12,  12, 12, 12, 12,

    // 0x60-0x6F  186/V20 instructions
    // 0x60 PUSHA     0x61 POPA      0x62 BOUND     0x63-0x67 (invalid/REPNC/REPC)
    // 0x68 PUSH iw   0x69 IMUL      0x6A PUSH ib   0x6B IMUL
    // 0x6C INSB      0x6D INSW      0x6E OUTSB     0x6F OUTSW
    36, 51,  0,  0,   0,  0,  15,  0,  15, 21,  14, 21,  14, 14, 14, 14,

    // 0x70-0x7F  Jcc (base; taken penalty added by handler)
    4,  4,  4,  4,   4,  4,  4,  4,   4,  4,  4,  4,   4,  4,  4,  4,

    // 0x80-0x8F
    // 0x80 GRP1 eb,ib   0x81 GRP1 ew,iw   0x82 GRP1 eb,ib (undoc)  0x83 GRP1 ew,ib
    // 0x84 TEST eb,rb    0x85 TEST ew,rw    0x86 XCHG eb,rb         0x87 XCHG ew,rw
    // 0x88 MOV eb,rb     0x89 MOV ew,rw     0x8A MOV rb,eb          0x8B MOV rw,ew
    // 0x8C MOV ew,SR     0x8D LEA           0x8E MOV SR,ew          0x8F POP m16
    4,  4,  4,  4,   3,  3,  4,  4,   2,  2,  2,  2,   2,  2,  2, 12,

    // 0x90-0x9F
    // 0x90 NOP           0x91-0x97 XCHG AX,r16
    // 0x98 CBW           0x99 CWD           0x9A CALL far           0x9B WAIT
    // 0x9C PUSHF         0x9D POPF          0x9E SAHF             0x9F LAHF
    3,  3,  3,  3,   3,  3,  3,  3,   2,  5, 36,  4,  14, 12,  4,  4,

    // 0xA0-0xAF
    // 0xA0 MOV AL,moffs  0xA1 MOV AX,moffs  0xA2 MOV moffs,AL  0xA3 MOV moffs,AX
    // 0xA4 MOVSB         0xA5 MOVSW         0xA6 CMPSB         0xA7 CMPSW
    // 0xA8 TEST AL,ib    0xA9 TEST AX,iw    0xAA STOSB         0xAB STOSW
    // 0xAC LODSB         0xAD LODSW         0xAE SCASB         0xAF SCASW
    14, 14, 14, 14,  18, 26, 22, 22,   4,  4, 11, 15,  12, 12, 15, 15,

    // 0xB0-0xBF  MOV r,imm
    4,  4,  4,  4,   4,  4,  4,  4,   4,  4,  4,  4,   4,  4,  4,  4,

    // 0xC0-0xCF
    // 0xC0 SHL eb,ib     0xC1 SHL ew,ib     0xC2 RET near imm  0xC3 RET near
    // 0xC4 LES           0xC5 LDS           0xC6 MOV eb,ib     0xC7 MOV ew,iw
    // 0xC8 ENTER         0xC9 LEAVE         0xCA RET far       0xCB RET far
    // 0xCC INT3          0xCD INT ib        0xCE INTO          0xCF IRET
    5,  5, 24, 20,  24, 24,  4,  4,   0,  8, 33, 34,  72, 71,  4, 44,

    // 0xD0-0xDF
    // 0xD0 SHL eb,1      0xD1 SHL ew,1      0xD2 SHL eb,CL     0xD3 SHL ew,CL
    // 0xD4 AAM           0xD5 AAD           0xD6 SALC          0xD7 XLAT
    // 0xD8-0xDF ESC (FPU)
    2,  2,  8,  8,  83, 60,  3, 11,   2,  2,  2,  2,   2,  2,  2,  2,

    // 0xE0-0xEF
    // 0xE0 LOOPNZ        0xE1 LOOPZ         0xE2 LOOP          0xE3 JCXZ
    // 0xE4 IN AL,ib      0xE5 IN AX,ib      0xE6 OUT ib,AL    0xE7 OUT ib,AX
    // 0xE8 CALL near     0xE9 JMP near      0xEA JMP far       0xEB JMP short
    // 0xEC IN AL,DX      0xED IN AX,DX      0xEE OUT DX,AL     0xEF OUT DX,AX
    5,  6,  5,  6,  14, 14, 14, 14,  23, 15, 15, 15,  12, 12, 12, 12,

    // 0xF0-0xFF
    // 0xF0 LOCK          0xF1 LOCK (undoc)  0xF2 REPNE        0xF3 REP
    // 0xF4 HLT           0xF5 CMC           0xF6 GRP3 eb      0xF7 GRP3 ew
    // 0xF8 CLC           0xF9 STC           0xFA CLI          0xFB STI
    // 0xFC CLD           0xFD STD           0xFE GRP4 eb      0xFF GRP4 ew
    0,  0,  0,  0,   2,  2,  0,  0,   2,  2,  2,  2,   2,  2,  0,  0,
};

// ── V20 base cycle table ────────────────────────────────────────────────
//
// V20 is generally faster than the 8088.  String operations in particular
// benefit from the V20's "fast string" microcode.  Where exact V20 timings
// are not documented the 8088 value is kept as a conservative placeholder.

const uint16_t cpu_cycles_base_v20[256] = {
    // 0x00-0x0F
    3,  3,  3,  3,   4,  4,  14, 12,   3,  3,  3,  3,   4,  4,  14, 12,

    // 0x10-0x1F
    3,  3,  3,  3,   4,  4,  14, 12,   3,  3,  3,  3,   4,  4,  14, 12,

    // 0x20-0x2F
    3,  3,  3,  3,   4,  4,   0,  4,   3,  3,  3,  3,   4,  4,   0,  4,

    // 0x30-0x3F
    3,  3,  3,  3,   4,  4,   0,  8,   3,  3,  3,  3,   4,  4,   0,  8,

    // 0x40-0x4F  INC/DEC r16
    3,  3,  3,  3,   3,  3,  3,  3,   3,  3,  3,  3,   3,  3,  3,  3,

    // 0x50-0x5F  PUSH/POP r16
    15, 15, 15, 15,  15, 15, 15, 15,  12, 12, 12, 12,  12, 12, 12, 12,

    // 0x60-0x6F  186/V20 instructions
    // V20 microcode is significantly faster for stack and string I/O.
    24, 36,  0,  0,   0,  0,  10,  0,  10, 18,   8, 14,   8, 14,  8, 14,

    // 0x70-0x7F  Jcc
    4,  4,  4,  4,   4,  4,  4,  4,   4,  4,  4,  4,   4,  4,  4,  4,

    // 0x80-0x8F
    4,  4,  4,  4,   3,  3,  4,  4,   2,  2,  2,  2,   2,  2,  2, 12,

    // 0x90-0x9F
    3,  3,  3,  3,   3,  3,  3,  3,   2,  5, 36,  4,  14, 12,  4,  4,

    // 0xA0-0xAF  V20 fast-string ops (significantly faster)
    14, 14, 14, 14,  12, 16, 14, 16,   4,  4,  8, 10,   8, 10, 10, 12,

    // 0xB0-0xBF  MOV r,imm
    4,  4,  4,  4,   4,  4,  4,  4,   4,  4,  4,  4,   4,  4,  4,  4,

    // 0xC0-0xCF
    5,  5, 24, 20,  24, 24,  4,  4,   0,  8, 33, 34,  72, 71,  4,  44,

    // 0xD0-0xDF
    // V20: shift by CL is faster (reg=8+3n, mem=16+EA+3n).
    2,  2,  8,  8,  83, 60, 27, 11,   2,  2,  2,  2,   2,  2,  2,  2,

    // 0xE0-0xEF
    5,  6,  5,  6,  14, 14, 14, 14,  23, 15, 15, 15,  12, 12, 12, 12,

    // 0xF0-0xFF
    0,  0,  0,  0,   2,  2,  0,  0,   2,  2,  2,  2,   2,  2,  0,  0,
};

// ── Group instruction tables ────────────────────────────────────────────
//
// F6/F7/FE/FF are indexed by instruction.reg (0-7).
// 0 = dynamic / handled by the exec handler (DIV/IDIV, etc.).

// F6 group (byte unary)
const uint16_t cpu_cycles_f6[8] = {
    5,   // 0/1: TEST eb,ib
    5,   // (duplicate for reg 1)
    3,   // 2: NOT eb
    3,   // 3: NEG eb
    70,  // 4: MUL eb
    80,  // 5: IMUL eb
    0,   // 6: DIV eb  (dynamic)
    0,   // 7: IDIV eb (dynamic)
};

// F7 group (word unary)
const uint16_t cpu_cycles_f7[8] = {
    5,   // 0/1: TEST ew,iw
    5,   // (duplicate for reg 1)
    3,   // 2: NOT ew
    3,   // 3: NEG ew
    118, // 4: MUL ew
    128, // 5: IMUL ew
    0,   // 6: DIV ew  (dynamic)
    0,   // 7: IDIV ew (dynamic)
};

// FE group (byte INC/DEC + undocumented aliases)
const uint16_t cpu_cycles_fe[8] = {
    3,   // 0: INC eb
    3,   // 1: DEC eb
    0,   // 2: CALL near (alias of FF.2)
    0,   // 3: CALL far  (alias of FF.3)
    0,   // 4: JMP near  (alias of FF.4)
    0,   // 5: JMP far   (alias of FF.5)
    0,   // 6: PUSH m16  (alias of FF.6)
    0,   // 7: PUSH m16  (alias of FF.7)
};

// FF group (word INC/DEC / CALL / JMP / PUSH)
const uint16_t cpu_cycles_ff[8] = {
    3,   // 0: INC ew
    3,   // 1: DEC ew
    16,  // 2: CALL near
    53,  // 3: CALL far
    11,  // 4: JMP near
    24,  // 5: JMP far
    15,  // 6: PUSH m16
    15,  // 7: PUSH m16
};

// clang-format on

// ── Apply function ──────────────────────────────────────────────────────

void cpu_cycles_apply(void) {
    const uint16_t *base_table = (cpu_state.cpu_type == VXT_CPU_V20)
                                     ? cpu_cycles_base_v20
                                     : cpu_cycles_base_8088;

    uint16_t cycles = base_table[instruction.opcode_byte];

    // Group instruction overrides.
    switch (instruction.opcode_byte) {
    case 0xF6:
        cycles = cpu_cycles_f6[instruction.reg];
        break;
    case 0xF7:
        cycles = cpu_cycles_f7[instruction.reg];
        break;
    case 0xFE:
        cycles = cpu_cycles_fe[instruction.reg];
        break;
    case 0xFF:
        cycles = cpu_cycles_ff[instruction.reg];
        break;
    }

    if (cycles != 0)
        cpu_state.ex_cycles += cycles;
}
