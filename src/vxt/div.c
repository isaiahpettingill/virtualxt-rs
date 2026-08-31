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

// CORD shift-and-subtract division algorithm and DIV/IDIV instruction
// handlers for the 8088 CPU emulation.

#include "cpu_internal.h"

// EU cycle cost per operation (charged once per completed/terminated
// instruction, including divide-error paths).
#define DIV_EB_CYCLES   80
#define IDIV_EB_CYCLES  101
#define DIV_EW_CYCLES   144
#define IDIV_EW_CYCLES  165

// ── CORD division algorithm ─────────────────────────────────────────────
//
// The 8088 uses a shift-and-subtract restoring division algorithm called
// CORD in the microcode.  It operates on three temporaries:
//   tmpa = dividend high (becomes remainder)
//   tmpb = divisor (constant)
//   tmpc = dividend low (becomes quotient, complemented)
//
// The algorithm uses alu_sub which modifies all 6 arithmetic flags as a
// side effect.  When a divide error (INT 0) fires, trigger_interrupt()
// pushes the *current* FLAGS register to the stack.  The tests validate
// pushed FLAGS exactly, so we must use the real ALU sub to get correct
// intermediate flag state.
//
// The RCL (rotate-left-through-carry) shifts track carry locally --
// they do NOT go through the FLAGS register.
//
// Reference: MartyPC cpu_808x/muldiv.rs (CORD routine, lines 188-194).

// Lightweight RCL-by-1: rotate value left through carry.
// Returns {result, new_carry} via a small struct.

typedef struct { uint8_t  val; bool carry; } rcl8_t;
typedef struct { uint16_t val; bool carry; } rcl16_t;

static rcl8_t rcl1_b(uint8_t v, bool carry_in) {
    bool new_carry = (v & 0x80) != 0;
    uint8_t result = (uint8_t)(v << 1) | (carry_in ? 1 : 0);
    return (rcl8_t){ result, new_carry };
}

static rcl16_t rcl1_w(uint16_t v, bool carry_in) {
    bool new_carry = (v & 0x8000) != 0;
    uint16_t result = (uint16_t)(v << 1) | (carry_in ? 1 : 0);
    return (rcl16_t){ result, new_carry };
}

// Define the CORD routine for one operand width.  The two instantiations
// below share this single implementation:
//   Inputs:  tmpa (dividend high), tmpb (divisor), tmpc (dividend low).
//   Outputs: on success, *out_q = ~tmpc (raw quotient, caller complements),
//            *out_r = tmpa (remainder), *out_carry = final carry (POSTIDIV).
//            Returns true on success, false on divide error (INT 0 needed).
#define CORD_DEFINE(name, type, rcl_type, rcl1, alu_sub, iterations)      \
static bool name(type tmpa, type tmpb, type tmpc,                         \
                 type *out_q, type *out_r, bool *out_carry) {             \
    /* 188: SUBT tmpa -- trial subtraction to check for overflow.        \
       Sets all 6 flags via alu_sub. */                                  \
    alu_sub(tmpa, tmpb);                                                  \
    bool carry = (registers.flags & VXT_FLAG_CARRY) != 0;                 \
                                                                          \
    /* 18a: NCY INT0 -- no borrow (tmpa >= tmpb) -> divide error. */     \
    if (!carry)                                                           \
        return false;                                                     \
                                                                          \
    rcl_type rc;                                                          \
    unsigned counter = iterations;                                        \
    while (counter > 0) {                                                 \
        /* 18c: RCLY tmpc */                                              \
        rc = rcl1(tmpc, carry);                                           \
        tmpc = rc.val;                                                    \
        carry = rc.carry;                                                 \
                                                                          \
        /* 18d: RCLY tmpa (shift dividend high left through carry) */     \
        rc = rcl1(tmpa, carry);                                           \
        tmpa = rc.val;                                                    \
        carry = rc.carry;                                                 \
                                                                          \
        /* 18e: check carry from RCL tmpa */                              \
        if (carry) {                                                      \
            /* 195-196: RCY, unconditional SUBT tmpa */                   \
            carry = false;                                                \
            tmpa = (type)(tmpa - tmpb);                                   \
        } else {                                                          \
            /* 18f: trial subtract with flag update.  This is the         \
               critical flag-setting sub inside the loop. */              \
            (void)alu_sub(tmpa, tmpb);                                    \
            carry = (registers.flags & VXT_FLAG_CARRY) != 0;              \
                                                                          \
            /* 190: NCY 14 -- commit the subtract only if no borrow;      \
               on borrow the trial result is discarded. */                \
            if (!carry)                                                   \
                tmpa = (type)(tmpa - tmpb);                               \
        }                                                                 \
        counter--;                                                        \
    }                                                                     \
                                                                          \
    /* 192-193: first RCL shift, result stored to tmpc. */                \
    rc = rcl1(tmpc, carry);                                               \
    tmpc = rc.val;                                                        \
    carry = rc.carry;                                                     \
                                                                          \
    /* 194: second RCL shift, result NOT stored (SIGMA->no dest),         \
       only carry updated. */                                             \
    carry = rcl1(tmpc, carry).carry;                                      \
                                                                          \
    set_flag(VXT_FLAG_CARRY, carry);                                      \
                                                                          \
    *out_q = tmpc;                                                        \
    *out_r = tmpa;                                                        \
    *out_carry = carry;                                                   \
    return true;                                                          \
}

CORD_DEFINE(cord8,  uint8_t,  rcl8_t,  rcl1_b, alu_sub_b, 8)
CORD_DEFINE(cord16, uint16_t, rcl16_t, rcl1_w, alu_sub_w, 16)

// ── PREIDIV/POSTIDIV co-routines ────────────────────────────────────────
//
// These mirror the microcode NEGATE routine that makes operands positive
// before unsigned division, and the sign fixup applied to the results.
// width_mask is 0xFF for 8-bit and 0xFFFF for 16-bit operands; the most
// significant bit is therefore (width_mask >> 1) + 1.

// NEGATE: negate tmpc and tmpa (dividend), negate tmpb (divisor) if
// negative.  skip=true enters at line 7 (only negate tmpb if negative).
static void cord_negate(uint16_t *tmpa, uint16_t *tmpb, uint16_t *tmpc,
                        bool *negate_flag, bool skip, uint16_t width_mask) {
    if (!skip) {
        // NEG tmpc (produces carry unless input is 0).
        bool neg_carry = (*tmpc != 0);
        *tmpc = (uint16_t)(-(int)*tmpc) & width_mask;

        if (neg_carry) {
            // tmpc was nonzero -> complement tmpa (one's complement).
            *tmpa = ~(*tmpa) & width_mask;
        } else {
            // tmpc was zero -> NEG tmpa (two's complement).
            *tmpa = (uint16_t)(-(int)*tmpa) & width_mask;
        }
        *negate_flag = !(*negate_flag);
    }

    // Line 7: check tmpb MSB (LRCY tmpb); negate it if negative.
    if (*tmpb & ((width_mask >> 1) + 1)) {
        *tmpb = (uint16_t)(-(int)*tmpb) & width_mask;
        *negate_flag = !(*negate_flag);
    }
}

// On a POSTIDIV divide error, V20 pushes FLAGS with PSZ computed from the
// unsigned quotient and CF/AF/OF cleared (verified against
// hardware-captured F6.7/F7.7 MOO data).  8088 pushes FLAGS unchanged.
static void v20_divide_error_flags(uint16_t raw_tmpc, uint16_t width_mask,
                                   bool wide) {
    if (cpu_state.cpu_type != VXT_CPU_V20)
        return;
    uint16_t quotient = ~raw_tmpc & width_mask;
    registers.flags &= ~(VXT_FLAG_CARRY | VXT_FLAG_AUXILIARY |
                         VXT_FLAG_OVERFLOW);
    if (wide)
        set_psz_flags_w(quotient);
    else
        set_psz_flags_b((uint8_t)quotient);
}

// POSTIDIV 1c6-1cc: fix remainder/quotient signs, clear CF and OF, and
// apply the 8088 REP invert-quotient quirk.  Returns the signed quotient;
// *remainder is updated in place.
static uint16_t postidiv_fix_signs(uint16_t raw_tmpc, uint16_t *remainder,
                                   bool negate, bool orig_dividend_neg,
                                   uint16_t width_mask) {
    // 1c6-1c8: remainder takes the original dividend's sign.
    if (orig_dividend_neg)
        *remainder = (uint16_t)(-(int)*remainder) & width_mask;

    // 1c9-1cb: quotient sign from the negate flag:
    //   negate:  raw_tmpc + 1 = -(~raw_tmpc) = negated unsigned quotient
    //   else:    ~raw_tmpc = unsigned quotient (same as unsigned DIV)
    uint16_t sigma = negate ? (raw_tmpc + 1) & width_mask
                            : ~raw_tmpc & width_mask;

    // 1cc: CCOF RTN -- clear CF and OF.
    registers.flags &= ~(VXT_FLAG_CARRY | VXT_FLAG_OVERFLOW);

    // REP prefix quirk: invert quotient (8088 only; V20 ignores REP on IDIV).
    if (cpu_state.invert_quotient && cpu_state.cpu_type != VXT_CPU_V20)
        sigma = (uint16_t)(-(int)sigma) & width_mask;

    return sigma;
}

// ── DIV/IDIV exec functions ─────────────────────────────────────────────
//
// hi/lo name the register fields holding dividend-high/remainder and
// dividend-low/quotient (ah/al for byte, dx/ax for word).

#define EXEC_DIV_DEFINE(name, load_e, cord_fn, alu_sub, hi, lo, type, cycles) \
void name(void) {                                                             \
    type src = load_e();                                                      \
    if (src == 0) {                                                           \
        /* Division by zero: trigger INT 0 immediately.  Flags still         \
           reflect the initial CORD subtract. */                             \
        alu_sub(registers.hi, 0);                                             \
        cpu_state.ex_cycles += cycles;                                        \
        trigger_interrupt(0);                                                 \
        return;                                                               \
    }                                                                         \
                                                                              \
    type out_q, out_r;                                                        \
    bool carry;                                                               \
    if (!cord_fn(registers.hi, src, registers.lo, &out_q, &out_r, &carry)) {  \
        /* Divide overflow */                                                 \
        cpu_state.ex_cycles += cycles;                                        \
        trigger_interrupt(0);                                                 \
        return;                                                               \
    }                                                                         \
                                                                              \
    registers.lo = (type)~out_q;  /* COM1 tmpc -> quotient */                 \
    registers.hi = out_r;         /* remainder */                             \
    cpu_state.ex_cycles += cycles;                                            \
}

EXEC_DIV_DEFINE(exec_f6_div_eb, load_eb, cord8,  alu_sub_b, ah, al, uint8_t,  DIV_EB_CYCLES)
EXEC_DIV_DEFINE(exec_f7_div_ew, load_ew, cord16, alu_sub_w, dx, ax, uint16_t, DIV_EW_CYCLES)

#define EXEC_IDIV_DEFINE(name, load_e, cord_fn, hi, lo, type, wide, width_mask, cycles) \
void name(void) {                                                             \
    type src = load_e();                                                      \
    uint16_t tmpa = registers.hi;   /* dividend high */                       \
    uint16_t tmpb = src;              /* divisor */                           \
    uint16_t tmpc = registers.lo;     /* dividend low */                      \
    bool negate = false;                                                      \
                                                                              \
    /* PREIDIV: if the dividend is negative, negate it first (full           \
       NEGATE); otherwise only negate a negative divisor (skip). */          \
    bool dividend_neg = (tmpa & ((width_mask >> 1) + 1)) != 0;                \
    cord_negate(&tmpa, &tmpb, &tmpc, &negate, !dividend_neg, width_mask);     \
                                                                              \
    type out_q, out_r;                                                        \
    bool carry;                                                               \
    if (!cord_fn((type)tmpa, (type)tmpb, (type)tmpc, &out_q, &out_r, &carry)) { \
        cpu_state.ex_cycles += cycles;                                        \
        trigger_interrupt(0);                                                 \
        return;                                                               \
    }                                                                         \
                                                                              \
    uint16_t remainder = out_r;                                               \
    uint16_t raw_tmpc = out_q;    /* raw CORD output (quotient is ~raw) */    \
                                                                              \
    /* POSTIDIV 1c4: NCY INT0 -- no carry from CORD -> divide error. */      \
    if (!carry) {                                                             \
        v20_divide_error_flags(raw_tmpc, width_mask, wide);                   \
        cpu_state.ex_cycles += cycles;                                        \
        trigger_interrupt(0);                                                 \
        return;                                                               \
    }                                                                         \
                                                                              \
    /* 1c5: LRCY tmpb -- the original dividend high register is still        \
       unchanged (CORD only modified locals); check its MSB. */              \
    bool orig_dividend_neg = (registers.hi & ((width_mask >> 1) + 1)) != 0;   \
    uint16_t sigma = postidiv_fix_signs(raw_tmpc, &remainder, negate,         \
                                        orig_dividend_neg, width_mask);       \
    registers.lo = (type)sigma;                                               \
    registers.hi = (type)remainder;                                           \
    cpu_state.ex_cycles += cycles;                                            \
}

EXEC_IDIV_DEFINE(exec_f6_idiv_eb, load_eb, cord8,  ah, al, uint8_t,  false, 0xFF,   IDIV_EB_CYCLES)
EXEC_IDIV_DEFINE(exec_f7_idiv_ew, load_ew, cord16, dx, ax, uint16_t, true,  0xFFFF, IDIV_EW_CYCLES)
