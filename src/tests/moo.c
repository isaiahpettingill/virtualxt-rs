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

#include "tests/moo.h"

#include "vxt/machine.h"

#include <stdio.h>
#include <string.h>

// ── Little-endian readers ───────────────────────────────────────────────

typedef struct {
    const uint8_t *data;
    size_t         size;
    size_t         pos;
} moo_reader_t;

static bool moo_read(moo_reader_t *r, void *dst, size_t n) {
    if (r->pos + n > r->size)
        return false;
    memcpy(dst, r->data + r->pos, n);
    r->pos += n;
    return true;
}

static uint8_t moo_read_u8(moo_reader_t *r) {
    uint8_t v = 0;
    moo_read(r, &v, 1);
    return v;
}

static uint16_t moo_read_u16(moo_reader_t *r) {
    uint8_t buf[2] = {0};
    moo_read(r, buf, 2);
    return (uint16_t)buf[0] | ((uint16_t)buf[1] << 8);
}

static uint32_t moo_read_u32(moo_reader_t *r) {
    uint8_t buf[4] = {0};
    moo_read(r, buf, 4);
    return (uint32_t)buf[0] | ((uint32_t)buf[1] << 8) |
           ((uint32_t)buf[2] << 16) | ((uint32_t)buf[3] << 24);
}

static void moo_skip(moo_reader_t *r, size_t n) {
    if (r->pos + n > r->size)
        r->pos = r->size;
    else
        r->pos += n;
}

// ── Chunk header ────────────────────────────────────────────────────────

typedef struct {
    char     type[4];
    uint32_t length;
} moo_chunk_t;

static bool moo_read_chunk(moo_reader_t *r, moo_chunk_t *c) {
    if (!moo_read(r, c->type, 4))
        return false;
    c->length = moo_read_u32(r);
    return true;
}

static bool moo_chunk_is(const moo_chunk_t *c, const char *tag) {
    return memcmp(c->type, tag, 4) == 0;
}

// ── Register I/O ────────────────────────────────────────────────────────

// Register bitmask order:
// bit0=AX, 1=BX, 2=CX, 3=DX, 4=CS, 5=SS, 6=DS, 7=ES,
// 8=SP, 9=BP, 10=SI, 11=DI, 12=IP, 13=FLAGS

static void moo_read_regs(moo_reader_t *r, vxt_registers_t *regs, uint16_t mask) {
    if (mask & 0x0001) regs->ax    = moo_read_u16(r);
    if (mask & 0x0002) regs->bx    = moo_read_u16(r);
    if (mask & 0x0004) regs->cx    = moo_read_u16(r);
    if (mask & 0x0008) regs->dx    = moo_read_u16(r);
    if (mask & 0x0010) regs->cs    = moo_read_u16(r);
    if (mask & 0x0020) regs->ss    = moo_read_u16(r);
    if (mask & 0x0040) regs->ds    = moo_read_u16(r);
    if (mask & 0x0080) regs->es    = moo_read_u16(r);
    if (mask & 0x0100) regs->sp    = moo_read_u16(r);
    if (mask & 0x0200) regs->bp    = moo_read_u16(r);
    if (mask & 0x0400) regs->si    = moo_read_u16(r);
    if (mask & 0x0800) regs->di    = moo_read_u16(r);
    if (mask & 0x1000) regs->ip    = moo_read_u16(r);
    if (mask & 0x2000) regs->flags = moo_read_u16(r);
}

// ── INIT parser ─────────────────────────────────────────────────────────

static void moo_parse_init(moo_reader_t *r, uint32_t length) {
    size_t end = r->pos + length;

    while (r->pos < end) {
        moo_chunk_t ch;
        if (!moo_read_chunk(r, &ch))
            break;

        if (moo_chunk_is(&ch, "REGS")) {
            uint16_t mask = moo_read_u16(r);
            moo_read_regs(r, vxt_machine_registers(), mask);
        } else if (moo_chunk_is(&ch, "RAM ")) {
            uint32_t count = moo_read_u32(r);
            for (uint32_t i = 0; i < count; i++) {
                uint32_t addr = moo_read_u32(r);
                uint8_t  val  = moo_read_u8(r);
                vxt_bus_write(addr, val);
            }
        } else {
            moo_skip(r, ch.length);
        }
    }
}

// ── FINA validator ──────────────────────────────────────────────────────

typedef struct {
    bool     occurred;
    uint8_t  num;
    uint32_t flag_addr;
} moo_exception_t;

static int moo_validate(moo_reader_t *r, uint32_t length,
                        vxt_registers_t *init_regs,
                        moo_exception_t exce, uint16_t flag_mask,
                        bool verbose) {
    size_t end = r->pos + length;
    int errors = 0;

    // Parse FINA subchunks to update expected registers and check RAM.
    while (r->pos < end) {
        moo_chunk_t ch;
        if (!moo_read_chunk(r, &ch))
            break;

        if (moo_chunk_is(&ch, "REGS")) {
            uint16_t mask = moo_read_u16(r);
            moo_read_regs(r, init_regs, mask);
        } else if (moo_chunk_is(&ch, "RAM ")) {
            uint32_t count = moo_read_u32(r);
            for (uint32_t i = 0; i < count; i++) {
                uint32_t addr = moo_read_u32(r);
                uint8_t  expected = moo_read_u8(r);

                // Skip flag_addr bytes if exception occurred.
                bool skip_addr = exce.occurred &&
                    (addr == exce.flag_addr || addr == exce.flag_addr + 1);
                if (skip_addr)
                    continue;

                uint8_t actual = vxt_bus_read(addr);
                if (actual != expected) {
                    if (verbose)
                        printf("  RAM[0x%05X]: expected 0x%02X, got 0x%02X\n",
                               addr, expected, actual);
                    errors++;
                }
            }
        } else {
            moo_skip(r, ch.length);
        }
    }

    // Validate registers.
    vxt_registers_t *regs = vxt_machine_registers();

#define CHECK_REG(field, label) do { \
    if (regs->field != init_regs->field) { \
        if (verbose) \
            printf("  %s: expected 0x%04X, got 0x%04X\n", \
                   label, init_regs->field, regs->field); \
        errors++; \
    } \
} while(0)

    CHECK_REG(ax, "AX");
    CHECK_REG(bx, "BX");
    CHECK_REG(cx, "CX");
    CHECK_REG(dx, "DX");
    CHECK_REG(cs, "CS");
    CHECK_REG(ss, "SS");
    CHECK_REG(ds, "DS");
    CHECK_REG(es, "ES");
    CHECK_REG(sp, "SP");
    CHECK_REG(bp, "BP");
    CHECK_REG(si, "SI");
    CHECK_REG(di, "DI");
    CHECK_REG(ip, "IP");

#undef CHECK_REG

    // Validate FLAGS (masked).
    uint16_t a = regs->flags & flag_mask;
    uint16_t b = init_regs->flags & flag_mask;
    if (a != b) {
        if (verbose)
            printf("  FLAGS: expected 0x%04X, got 0x%04X (mask 0x%04X)\n",
                   b, a, flag_mask);
        errors++;
    }

    return errors;
}

// ── TEST chunk parser ───────────────────────────────────────────────────

typedef struct {
    char name[256];
    size_t fina_pos;
    uint32_t fina_length;
    moo_exception_t exception;
    bool     has_cycles;       // True if CYCL chunk was present.
    uint32_t expected_cycles;  // Hardware T-state count from CYCL.
} moo_test_info_t;

static void moo_parse_test(moo_reader_t *r, uint32_t length,
                           moo_test_info_t *info) {
    size_t end = r->pos + length;

    // Read test index (4 bytes, unused).
    moo_skip(r, 4);

    info->name[0] = '\0';
    info->fina_pos = 0;
    info->fina_length = 0;
    info->exception.occurred = false;
    info->has_cycles = false;
    info->expected_cycles = 0;

    while (r->pos < end) {
        moo_chunk_t ch;
        if (!moo_read_chunk(r, &ch))
            break;

        if (moo_chunk_is(&ch, "NAME")) {
            size_t len = ch.length;
            if (len >= sizeof(info->name))
                len = sizeof(info->name) - 1;
            moo_read(r, info->name, len);
            info->name[len] = '\0';
            // Skip any remaining bytes.
            if (ch.length > len)
                moo_skip(r, ch.length - len);
        } else if (moo_chunk_is(&ch, "EXCP")) {
            info->exception.occurred = true;
            info->exception.num = moo_read_u8(r);
            info->exception.flag_addr = moo_read_u32(r);
        } else if (moo_chunk_is(&ch, "INIT")) {
            moo_parse_init(r, ch.length);
        } else if (moo_chunk_is(&ch, "FINA")) {
            info->fina_pos = r->pos;
            info->fina_length = ch.length;
            moo_skip(r, ch.length);
        } else if (moo_chunk_is(&ch, "CYCL")) {
            // First 4 bytes = total T-state count (uint32 LE).
            // Remaining bytes = per-cycle bus state records (ignored).
            if (ch.length >= 4) {
                info->expected_cycles = moo_read_u32(r);
                info->has_cycles = true;
                moo_skip(r, ch.length - 4);
            } else {
                moo_skip(r, ch.length);
            }
        } else {
            moo_skip(r, ch.length);
        }
    }
}

// ── Public entry point ──────────────────────────────────────────────────

moo_result_t moo_run_tests(const uint8_t *data, size_t size,
                           uint16_t flag_mask, bool verbose,
                           vxt_cpu_type_t cpu_type) {
    moo_result_t result = {0};
    moo_reader_t reader = {.data = data, .size = size, .pos = 0};

    // Read file header ("MOO " chunk).
    moo_chunk_t file_chunk;
    if (!moo_read_chunk(&reader, &file_chunk))
        return result;
    if (!moo_chunk_is(&file_chunk, "MOO ")) {
        fprintf(stderr, "Not a MOO file\n");
        return result;
    }

    uint8_t version = moo_read_u8(&reader);
    if (version != MOO_VERSION) {
        fprintf(stderr, "Unsupported MOO version: %d\n", version);
        return result;
    }
    moo_skip(&reader, 3); // reserved
    uint32_t test_count = moo_read_u32(&reader);
    moo_skip(&reader, 4); // cpu_name

    (void)test_count;

    // Mask to lower 12 bits (only status flags are compared).
    flag_mask &= 0x0FFF;

    // Create machine once.
    if (!vxt_machine_create()) {
        fprintf(stderr, "Failed to create machine\n");
        return result;
    }

    if (!vxt_machine_init(cpu_type)) {
        fprintf(stderr, "Failed to initialize machine\n");
        vxt_machine_destroy();
        return result;
    }

    // Iterate TEST chunks.
    while (reader.pos < reader.size) {
        moo_chunk_t chunk;
        if (!moo_read_chunk(&reader, &chunk))
            break;

        if (!moo_chunk_is(&chunk, "TEST")) {
            moo_skip(&reader, chunk.length);
            continue;
        }

        result.total++;

        // Reset machine for each test.
        vxt_machine_reset();

        // Parse test (applies INIT, records FINA position).
        moo_test_info_t info;
        moo_parse_test(&reader, chunk.length, &info);

        // Snapshot registers after INIT (before execution modifies state).
        vxt_registers_t init_regs = *vxt_machine_registers();

        // Execute and accumulate emulated cycles.
        unsigned int actual_cycles = 0;
        bool invalid = false;
        for (;;) {
            vxt_step_t step = vxt_machine_step(1);
            actual_cycles += step.cycles;
            if (step.invalid) {
                invalid = true;
                break;
            }
            if (!step.repeat)
                break;
        }

        // Skip tests that encountered an invalid instruction (e.g., V20-only
        // extended opcodes that are not valid on the 8088).
        if (invalid) {
            result.skip++;
            continue;
        }

        // Cycle calibration: compare with CYCL data if present.
        if (info.has_cycles) {
            uint32_t expected = info.expected_cycles;
            result.cycle_tests++;
            result.cycle_expected += expected;
            result.cycle_actual   += actual_cycles;
            int64_t delta = (int64_t)actual_cycles - (int64_t)expected;
            result.cycle_delta += (delta < 0) ? -delta : delta;
            if (actual_cycles == expected)
                result.cycle_exact++;
        }

        // Validate FINA.
        if (info.fina_pos == 0) {
            // No FINA chunk -- can't validate.
            result.skip++;
            continue;
        }

        moo_reader_t fina_reader = {
            .data = data,
            .size = size,
            .pos  = info.fina_pos,
        };

        int errs = moo_validate(&fina_reader, info.fina_length,
                                &init_regs, info.exception,
                                flag_mask, verbose);
        if (errs == 0) {
            result.pass++;
        } else {
            if (verbose) {
                printf("  FAIL test %d: %s (%d errors)\n",
                       result.total, info.name, errs);
            }
            result.fail++;
        }
    }

    vxt_machine_destroy();
    return result;
}
