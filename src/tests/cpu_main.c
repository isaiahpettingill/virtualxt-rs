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
#include "vxt/peripheral.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *load_file(const char *path, size_t *out_size) {
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        fprintf(stderr, "Cannot open: %s\n", path);
        return NULL;
    }

    fseek(fp, 0, SEEK_END);
    long len = ftell(fp);
    fseek(fp, 0, SEEK_SET);

    if (len <= 0) {
        fprintf(stderr, "Empty or invalid file: %s\n", path);
        fclose(fp);
        return NULL;
    }

    uint8_t *buf = (uint8_t *)malloc((size_t)len);
    if (!buf) {
        fprintf(stderr, "Out of memory\n");
        fclose(fp);
        return NULL;
    }

    if (fread(buf, 1, (size_t)len, fp) != (size_t)len) {
        fprintf(stderr, "Read error: %s\n", path);
        free(buf);
        fclose(fp);
        return NULL;
    }

    fclose(fp);
    *out_size = (size_t)len;
    return buf;
}

int main(int argc, char **argv) {
    int arg_idx = 1;
    vxt_cpu_type_t cpu_type = VXT_CPU_8088;

    if (argc > 1 && strcmp(argv[1], "--v20") == 0) {
        cpu_type = VXT_CPU_V20;
        arg_idx = 2;
    }

    if (arg_idx >= argc) {
        fprintf(stderr, "Usage: %s [--v20] <file.MOO> [flag_mask]\n", argv[0]);
        return 1;
    }

    const char *path = argv[arg_idx];

    // Default flag mask: low flags only.
    uint16_t flag_mask = (uint16_t)VXT_VALID_LOW_FLAGS;
    if (arg_idx + 1 < argc) {
        unsigned long val = strtoul(argv[arg_idx + 1], NULL, 0);
        flag_mask = (uint16_t)(val & 0xFFFF);
    }

    size_t size = 0;
    uint8_t *data = load_file(path, &size);
    if (!data)
        return 1;

    bool verbose = true;
    moo_result_t res = moo_run_tests(data, size, flag_mask, verbose, cpu_type);

    free(data);

    const char *status = (res.fail > 0) ? "FAIL" : "PASS";
    printf("%s  %s  (pass: %d  fail: %d  skip: %d  total: %d)\n",
           status, path, res.pass, res.fail, res.skip, res.total);

    // Print cycle calibration if CYCL data was present.
    if (res.cycle_tests > 0 && res.cycle_expected > 0) {
        double accuracy = 100.0 * (1.0 - (double)res.cycle_delta / (double)res.cycle_expected);
        printf("  cycles: %.1f%%\n", accuracy);
    }

    return (res.fail > 0) ? 1 : 0;
}
