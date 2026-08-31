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

#ifndef FRONTEND_INI_H
#define FRONTEND_INI_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

// ── Limits ──────────────────────────────────────────────────────────────

#define INI_MAX_SECTIONS   32
#define INI_MAX_PAIRS      16  // per section
#define INI_MAX_KEY_LEN    32
#define INI_MAX_VALUE_LEN  256
#define INI_MAX_SECTION_LEN 32

// ── Types ───────────────────────────────────────────────────────────────

typedef struct {
    char key[INI_MAX_KEY_LEN];
    char value[INI_MAX_VALUE_LEN];
} ini_pair_t;

typedef struct {
    char       name[INI_MAX_SECTION_LEN];
    ini_pair_t pairs[INI_MAX_PAIRS];
    int        pair_count;
} ini_section_t;

typedef struct {
    ini_section_t sections[INI_MAX_SECTIONS];
    int           section_count;
} ini_config_t;

// ── API ─────────────────────────────────────────────────────────────────

// Parse INI text (null-terminated) into config. The source buffer is not
// modified.
void ini_parse(const char *source, size_t length, ini_config_t *config);

// Find a section by name. Returns NULL if not found.
const ini_section_t *ini_find_section(const ini_config_t *config, const char *name);

// Find a value by section and key. Returns NULL if not found.
const char *ini_find_value(const ini_config_t *config,
                           const char *section, const char *key);

#endif // FRONTEND_INI_H
