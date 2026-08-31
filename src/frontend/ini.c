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

#include "frontend/ini.h"
#include "utils/utils.h"

// ── Helpers ─────────────────────────────────────────────────────────────

static bool is_space(char c) {
    return c == ' ' || c == '\t' || c == '\r';
}

// Trim leading and trailing whitespace, copy into dst (bounded).
// Returns the trimmed length.
static size_t trim_copy(char *dst, size_t dst_size,
                        const char *src, size_t src_len) {
    // Skip leading whitespace.
    while (src_len > 0 && is_space(*src)) {
        src++;
        src_len--;
    }
    // Skip trailing whitespace.
    while (src_len > 0 && is_space(src[src_len - 1]))
        src_len--;

    // Strip surrounding quotes if present.
    if (src_len >= 2 && (src[0] == '"' || src[0] == '\'') &&
        src[src_len - 1] == src[0]) {
        src++;
        src_len -= 2;
    }

    if (src_len >= dst_size)
        src_len = dst_size - 1;
    utils_memcpy(dst, src, src_len);
    dst[src_len] = '\0';
    return src_len;
}

// Find or create a section by name. Returns NULL if full.
static ini_section_t *find_or_create_section(ini_config_t *config,
                                              const char *name, size_t name_len) {
    // Search existing sections.
    for (int i = 0; i < config->section_count; i++) {
        if (utils_strlen(config->sections[i].name) == name_len &&
            utils_memcmp(config->sections[i].name, name, name_len) == 0)
            return &config->sections[i];
    }
    // Create new section.
    if (config->section_count >= INI_MAX_SECTIONS)
        return NULL;
    ini_section_t *sec = &config->sections[config->section_count++];
    sec->pair_count = 0;
    trim_copy(sec->name, INI_MAX_SECTION_LEN, name, name_len);
    return sec;
}

// ── Public API ──────────────────────────────────────────────────────────

void ini_parse(const char *source, size_t length, ini_config_t *config) {
    config->section_count = 0;
    ini_section_t *current = NULL;

    const char *end = source + length;
    const char *line_start = source;

    while (line_start < end) {
        // Find end of line.
        const char *line_end = line_start;
        while (line_end < end && *line_end != '\n')
            line_end++;

        const char *ls = line_start;
        size_t line_len = (size_t)(line_end - ls);

        // Strip \r if present.
        if (line_len > 0 && ls[line_len - 1] == '\r')
            line_len--;

        // Skip leading whitespace.
        while (line_len > 0 && is_space(*ls)) {
            ls++;
            line_len--;
        }

        // Skip empty lines and comments.
        if (line_len == 0 || *ls == ';' || *ls == '#') {
            line_start = line_end + 1;
            continue;
        }

        // Section header: [name]
        if (*ls == '[') {
            ls++;
            line_len--;
            // Find closing bracket.
            size_t bracket = 0;
            while (bracket < line_len && ls[bracket] != ']')
                bracket++;
            current = find_or_create_section(config, ls, bracket);
            line_start = line_end + 1;
            continue;
        }

        // Key=value pair.
        if (current) {
            // Find the first '=' separator.
            size_t eq = 0;
            bool found = false;
            for (size_t i = 0; i < line_len; i++) {
                if (ls[i] == '=') {
                    eq = i;
                    found = true;
                    break;
                }
            }
            if (found && current->pair_count < INI_MAX_PAIRS) {
                ini_pair_t *pair = &current->pairs[current->pair_count++];
                trim_copy(pair->key, INI_MAX_KEY_LEN, ls, eq);
                size_t val_start = eq + 1;
                size_t val_len = (val_start < line_len) ? line_len - val_start : 0;
                trim_copy(pair->value, INI_MAX_VALUE_LEN, ls + val_start, val_len);
            }
        }

        line_start = line_end + 1;
    }
}

const ini_section_t *ini_find_section(const ini_config_t *config, const char *name) {
    for (int i = 0; i < config->section_count; i++) {
        if (utils_strcmp(config->sections[i].name, name) == 0)
            return &config->sections[i];
    }
    return NULL;
}

const char *ini_find_value(const ini_config_t *config,
                           const char *section, const char *key) {
    const ini_section_t *sec = ini_find_section(config, section);
    if (!sec)
        return NULL;
    for (int i = 0; i < sec->pair_count; i++) {
        if (utils_strcmp(sec->pairs[i].key, key) == 0)
            return sec->pairs[i].value;
    }
    return NULL;
}
