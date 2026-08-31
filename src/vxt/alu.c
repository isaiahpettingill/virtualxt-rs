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

// ALU primitives, INC/DEC helpers, and shift/rotate operations for the
// 8088 CPU emulation.

#include "cpu_internal.h"

// ── ALU primitives ──────────────────────────────────────────────────────
//
// Each function takes operands, returns result, and sets FLAGS as a side
// effect.  No cycle charging -- callers handle that.

uint8_t alu_add_b(uint8_t a, uint8_t b) {
    uint8_t res = a + b;
    set_psz_flags_b(res);
    set_flag(VXT_FLAG_OVERFLOW,  ((a ^ b ^ 0x80) & (res ^ a) & 0x80) != 0);
    set_flag(VXT_FLAG_AUXILIARY, (((a ^ b) ^ res) & 0x10) != 0);
    set_flag(VXT_FLAG_CARRY,    res < a);
    return res;
}

uint16_t alu_add_w(uint16_t a, uint16_t b) {
    uint16_t res = a + b;
    set_psz_flags_w(res);
    set_flag(VXT_FLAG_OVERFLOW,  ((a ^ b ^ 0x8000) & (res ^ a) & 0x8000) != 0);
    set_flag(VXT_FLAG_AUXILIARY, (((a ^ b) ^ res) & 0x10) != 0);
    set_flag(VXT_FLAG_CARRY,    res < a);
    return res;
}

uint8_t alu_adc_b(uint8_t a, uint8_t b) {
    bool cf  = (registers.flags & VXT_FLAG_CARRY) != 0;
    uint8_t c = cf ? 1 : 0;
    uint8_t res = a + b + c;
    set_psz_flags_b(res);
    set_flag(VXT_FLAG_OVERFLOW,  ((a ^ b ^ 0x80) & (res ^ a) & 0x80) != 0);
    set_flag(VXT_FLAG_AUXILIARY, (((a ^ b) ^ res) & 0x10) != 0);
    set_flag(VXT_FLAG_CARRY,    (res < a) || (cf && res == a));
    return res;
}

uint16_t alu_adc_w(uint16_t a, uint16_t b) {
    bool cf   = (registers.flags & VXT_FLAG_CARRY) != 0;
    uint16_t c = cf ? 1 : 0;
    uint16_t res = a + b + c;
    set_psz_flags_w(res);
    set_flag(VXT_FLAG_OVERFLOW,  ((a ^ b ^ 0x8000) & (res ^ a) & 0x8000) != 0);
    set_flag(VXT_FLAG_AUXILIARY, (((a ^ b) ^ res) & 0x10) != 0);
    set_flag(VXT_FLAG_CARRY,    (res < a) || (cf && res == a));
    return res;
}

uint8_t alu_sub_b(uint8_t a, uint8_t b) {
    uint8_t res = a - b;
    set_psz_flags_b(res);
    set_flag(VXT_FLAG_OVERFLOW,  ((a ^ b) & (res ^ a) & 0x80) != 0);
    set_flag(VXT_FLAG_AUXILIARY, (((a ^ b) ^ res) & 0x10) != 0);
    set_flag(VXT_FLAG_CARRY,    a < b);
    return res;
}

uint16_t alu_sub_w(uint16_t a, uint16_t b) {
    uint16_t res = a - b;
    set_psz_flags_w(res);
    set_flag(VXT_FLAG_OVERFLOW,  ((a ^ b) & (res ^ a) & 0x8000) != 0);
    set_flag(VXT_FLAG_AUXILIARY, (((a ^ b) ^ res) & 0x10) != 0);
    set_flag(VXT_FLAG_CARRY,    a < b);
    return res;
}

uint8_t alu_sbb_b(uint8_t a, uint8_t b) {
    bool cf  = (registers.flags & VXT_FLAG_CARRY) != 0;
    uint8_t c = cf ? 1 : 0;
    uint8_t res = a - (b + c);
    set_psz_flags_b(res);
    set_flag(VXT_FLAG_OVERFLOW,  ((a ^ b) & (res ^ a) & 0x80) != 0);
    set_flag(VXT_FLAG_AUXILIARY, (((a ^ b) ^ res) & 0x10) != 0);
    set_flag(VXT_FLAG_CARRY,    (res > a) || (cf && b == 0xFF));
    return res;
}

uint16_t alu_sbb_w(uint16_t a, uint16_t b) {
    bool cf   = (registers.flags & VXT_FLAG_CARRY) != 0;
    uint16_t c = cf ? 1 : 0;
    uint16_t res = a - (b + c);
    set_psz_flags_w(res);
    set_flag(VXT_FLAG_OVERFLOW,  ((a ^ b) & (res ^ a) & 0x8000) != 0);
    set_flag(VXT_FLAG_AUXILIARY, (((a ^ b) ^ res) & 0x10) != 0);
    set_flag(VXT_FLAG_CARRY,    (res > a) || (cf && b == 0xFFFF));
    return res;
}

uint8_t alu_and_b(uint8_t a, uint8_t b) {
    uint8_t res = a & b;
    set_psz_flags_b(res);
    set_flag(VXT_FLAG_OVERFLOW, false);
    set_flag(VXT_FLAG_CARRY,   false);
    return res;
}

uint16_t alu_and_w(uint16_t a, uint16_t b) {
    uint16_t res = a & b;
    set_psz_flags_w(res);
    set_flag(VXT_FLAG_OVERFLOW, false);
    set_flag(VXT_FLAG_CARRY,   false);
    return res;
}

uint8_t alu_or_b(uint8_t a, uint8_t b) {
    uint8_t res = a | b;
    set_psz_flags_b(res);
    set_flag(VXT_FLAG_OVERFLOW, false);
    set_flag(VXT_FLAG_CARRY,   false);
    return res;
}

uint16_t alu_or_w(uint16_t a, uint16_t b) {
    uint16_t res = a | b;
    set_psz_flags_w(res);
    set_flag(VXT_FLAG_OVERFLOW, false);
    set_flag(VXT_FLAG_CARRY,   false);
    return res;
}

uint8_t alu_xor_b(uint8_t a, uint8_t b) {
    uint8_t res = a ^ b;
    set_psz_flags_b(res);
    set_flag(VXT_FLAG_OVERFLOW, false);
    set_flag(VXT_FLAG_CARRY,   false);
    return res;
}

uint16_t alu_xor_w(uint16_t a, uint16_t b) {
    uint16_t res = a ^ b;
    set_psz_flags_w(res);
    set_flag(VXT_FLAG_OVERFLOW, false);
    set_flag(VXT_FLAG_CARRY,   false);
    return res;
}

// ── 186 IMUL helper ─────────────────────────────────────────────────────
//
// Signed multiply for 186 IMUL rw,ew,imm.  Sets CF/OF based on whether
// the result fits in 16 bits (i.e. DX would be the sign-extension of AX).
// PSZ are technically undefined on V20 IMUL but we set them for test
// compatibility with the V20 test suite.

uint16_t alu_imul_186_w(uint16_t a, uint16_t b) {
    int32_t result = (int32_t)(int16_t)a * (int32_t)(int16_t)b;
    uint16_t lo = (uint16_t)result;
    uint16_t hi = (uint16_t)((uint32_t)result >> 16);

    bool sign_ext = (hi != ((lo & 0x8000) ? 0xFFFF : 0x0000));
    set_flag(VXT_FLAG_CARRY, sign_ext);
    set_flag(VXT_FLAG_OVERFLOW, sign_ext);
    set_psz_flags_w(lo);

    return lo;
}

// ── INC / DEC helpers ───────────────────────────────────────────────────
//
// Set PSZ + AF + OF but do NOT touch CF.  Charge 3 exec_cycles internally
// (callers add additional cycles as needed).

uint8_t alu_inc_b(uint8_t a) {
    uint8_t res = a + 1;
    set_psz_flags_b(res);
    set_flag(VXT_FLAG_AUXILIARY, (res & 0xF) == 0);
    set_flag(VXT_FLAG_OVERFLOW,  res == 0x80);
    return res;
}

uint8_t alu_dec_b(uint8_t a) {
    uint8_t res = a - 1;
    set_psz_flags_b(res);
    set_flag(VXT_FLAG_AUXILIARY, (res & 0xF) == 0xF);
    set_flag(VXT_FLAG_OVERFLOW,  res == 0x7F);
    return res;
}

uint16_t alu_inc_w(uint16_t a) {
    uint16_t res = a + 1;
    set_psz_flags_w(res);
    set_flag(VXT_FLAG_AUXILIARY, (res & 0xF) == 0);
    set_flag(VXT_FLAG_OVERFLOW,  res == 0x8000);
    return res;
}

uint16_t alu_dec_w(uint16_t a) {
    uint16_t res = a - 1;
    set_psz_flags_w(res);
    set_flag(VXT_FLAG_AUXILIARY, (res & 0xF) == 0xF);
    set_flag(VXT_FLAG_OVERFLOW,  res == 0x7FFF);
    return res;
}

// ── Shift / rotate helpers ──────────────────────────────────────────────
//
// Each takes (value, count), returns result, and sets FLAGS.
// Count of 0 is a no-op.  No cycle charging.

static void flags_overflow_left(uint16_t s) {
    // OF = CF XOR MSB_of_result.  s is the MSB (0 or 1).
    set_flag(VXT_FLAG_OVERFLOW, ((registers.flags & VXT_FLAG_CARRY) ^ s) != 0);
}

static void flags_overflow_right(uint16_t s) {
    // s contains two MSBs: bit1 = MSB, bit0 = next-MSB.
    // OF = MSB XOR next-MSB.
    set_flag(VXT_FLAG_OVERFLOW, ((s >> 1) ^ (s & 1)) != 0);
}

uint8_t alu_rol_b(uint8_t v, uint8_t count) {
    if (count == 0) return v;
    uint8_t r = v;
    for (uint8_t i = 0; i < count; i++) {
        uint8_t s = r & 0x80;
        set_flag(VXT_FLAG_CARRY, s != 0);
        r = (r << 1) | (s >> 7);
    }
    flags_overflow_left((uint16_t)(r >> 7));
    return r;
}

uint16_t alu_rol_w(uint16_t v, uint8_t count) {
    if (count == 0) return v;
    uint16_t r = v;
    for (uint8_t i = 0; i < count; i++) {
        uint16_t s = r & 0x8000;
        set_flag(VXT_FLAG_CARRY, s != 0);
        r = (r << 1) | (s >> 15);
    }
    flags_overflow_left(r >> 15);
    return r;
}

uint8_t alu_ror_b(uint8_t v, uint8_t count) {
    if (count == 0) return v;
    uint8_t r = v;
    for (uint8_t i = 0; i < count; i++) {
        uint8_t s = r & 1;
        set_flag(VXT_FLAG_CARRY, s != 0);
        r = (r >> 1) | (s << 7);
    }
    flags_overflow_right((uint16_t)(r >> 6));
    return r;
}

uint16_t alu_ror_w(uint16_t v, uint8_t count) {
    if (count == 0) return v;
    uint16_t r = v;
    for (uint8_t i = 0; i < count; i++) {
        uint16_t s = r & 1;
        set_flag(VXT_FLAG_CARRY, s != 0);
        r = (r >> 1) | (s << 15);
    }
    flags_overflow_right(r >> 14);
    return r;
}

uint8_t alu_rcl_b(uint8_t v, uint8_t count) {
    if (count == 0) return v;
    uint8_t r = v;
    for (uint8_t i = 0; i < count; i++) {
        uint8_t s = r & 0x80;
        r <<= 1;
        if (registers.flags & VXT_FLAG_CARRY)
            r |= 1;
        set_flag(VXT_FLAG_CARRY, s != 0);
    }
    flags_overflow_left((uint16_t)(r >> 7));
    return r;
}

uint16_t alu_rcl_w(uint16_t v, uint8_t count) {
    if (count == 0) return v;
    uint16_t r = v;
    for (uint8_t i = 0; i < count; i++) {
        uint16_t s = r & 0x8000;
        r <<= 1;
        if (registers.flags & VXT_FLAG_CARRY)
            r |= 1;
        set_flag(VXT_FLAG_CARRY, s != 0);
    }
    flags_overflow_left(r >> 15);
    return r;
}

uint8_t alu_rcr_b(uint8_t v, uint8_t count) {
    if (count == 0) return v;
    uint8_t r = v;
    for (uint8_t i = 0; i < count; i++) {
        uint8_t s = r & 1;
        r >>= 1;
        if (registers.flags & VXT_FLAG_CARRY)
            r |= 0x80;
        set_flag(VXT_FLAG_CARRY, s != 0);
    }
    flags_overflow_right((uint16_t)(r >> 6));
    return r;
}

uint16_t alu_rcr_w(uint16_t v, uint8_t count) {
    if (count == 0) return v;
    uint16_t r = v;
    for (uint8_t i = 0; i < count; i++) {
        uint16_t s = r & 1;
        r >>= 1;
        if (registers.flags & VXT_FLAG_CARRY)
            r |= 0x8000;
        set_flag(VXT_FLAG_CARRY, s != 0);
    }
    flags_overflow_right(r >> 14);
    return r;
}

uint8_t alu_shl_b(uint8_t v, uint8_t count) {
    if (count == 0) return v;
    uint8_t r = v;
    for (uint8_t i = 0; i < count; i++) {
        set_flag(VXT_FLAG_CARRY, (r & 0x80) != 0);
        r <<= 1;
    }
    set_flag(VXT_FLAG_OVERFLOW, (r >> 7) != (uint8_t)(registers.flags & VXT_FLAG_CARRY));
    set_psz_flags_b(r);
    return r;
}

uint16_t alu_shl_w(uint16_t v, uint8_t count) {
    if (count == 0) return v;
    uint16_t r = v;
    for (uint8_t i = 0; i < count; i++) {
        set_flag(VXT_FLAG_CARRY, (r & 0x8000) != 0);
        r <<= 1;
    }
    set_flag(VXT_FLAG_OVERFLOW, (r >> 15) != (registers.flags & VXT_FLAG_CARRY));
    set_psz_flags_w(r);
    return r;
}

uint8_t alu_shr_b(uint8_t v, uint8_t count) {
    if (count == 0) return v;
    uint8_t r = v;
    for (uint8_t i = 0; i < count; i++) {
        set_flag(VXT_FLAG_CARRY, (r & 1) != 0);
        r >>= 1;
    }
    set_flag(VXT_FLAG_OVERFLOW, count == 1 && (v & 0x80) != 0);
    set_psz_flags_b(r);
    return r;
}

uint16_t alu_shr_w(uint16_t v, uint8_t count) {
    if (count == 0) return v;
    uint16_t r = v;
    for (uint8_t i = 0; i < count; i++) {
        set_flag(VXT_FLAG_CARRY, (r & 1) != 0);
        r >>= 1;
    }
    set_flag(VXT_FLAG_OVERFLOW, count == 1 && (v & 0x8000) != 0);
    set_psz_flags_w(r);
    return r;
}

uint8_t alu_sar_b(uint8_t v, uint8_t count) {
    if (count == 0) return v;
    uint8_t r = v;
    for (uint8_t i = 0; i < count; i++) {
        uint8_t s = r & 0x80;
        set_flag(VXT_FLAG_CARRY, (r & 1) != 0);
        r = (r >> 1) | s;
    }
    set_flag(VXT_FLAG_OVERFLOW, false);
    set_psz_flags_b(r);
    return r;
}

uint16_t alu_sar_w(uint16_t v, uint8_t count) {
    if (count == 0) return v;
    uint16_t r = v;
    for (uint8_t i = 0; i < count; i++) {
        uint16_t s = r & 0x8000;
        set_flag(VXT_FLAG_CARRY, (r & 1) != 0);
        r = (r >> 1) | s;
    }
    set_flag(VXT_FLAG_OVERFLOW, false);
    set_psz_flags_w(r);
    return r;
}
