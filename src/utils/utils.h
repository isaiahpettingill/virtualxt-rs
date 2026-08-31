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

#ifndef UTILS_H
#define UTILS_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdarg.h>

// ── Memory operations ───────────────────────────────────────────────────

// Fill n bytes of dst with the value val (cast to unsigned char).
void *utils_memset(void *dst, int val, size_t n);

// Copy n bytes from src to dst. Regions must not overlap.
void *utils_memcpy(void *dst, const void *src, size_t n);

// Compare n bytes of a and b. Returns 0 if equal, negative if a < b,
// positive if a > b (byte-by-byte unsigned comparison).
int utils_memcmp(const void *a, const void *b, size_t n);

// ── String operations ───────────────────────────────────────────────────

// Return the length of the null-terminated string s.
size_t utils_strlen(const char *s);

// Compare two null-terminated strings. Returns 0 if equal, negative if
// a < b, positive if a > b (byte-by-byte unsigned comparison).
int utils_strcmp(const char *a, const char *b);

// Copy src into dst, guaranteeing null-termination within size bytes.
// Returns the length of src (BSD strlcpy semantics).
size_t utils_strlcpy(char *dst, const char *src, size_t size);

// Append src to dst, guaranteeing null-termination within size bytes.
// Returns strlen(dst) + strlen(src) (BSD strlcat semantics).
size_t utils_strlcat(char *dst, const char *src, size_t size);

// Return a pointer to the first occurrence of needle in haystack, or
// NULL if not found (strstr semantics).
const char *utils_strstr(const char *haystack, const char *needle);

// ── Numeric parsing ─────────────────────────────────────────────────────

// Parse an unsigned long from the string s in the given base (0, 10, or 16).
// Base 0 auto-detects: "0x" prefix selects base 16, otherwise base 10.
// If endp is non-NULL, *endp is set to the first unconsumed character.
unsigned long utils_strtoul(const char *s, const char **endp, int base);

// Parse a boolean value: "true", "1", "yes", or "on" yield true,
// anything else yields false.
bool utils_parse_bool(const char *value);

// ── Misc ────────────────────────────────────────────────────────────────

// Fill dst with n bytes of pseudo-random data from an LCG PRNG seeded
// with seed. Used to model uninitialized memory at power-on.
void utils_fill_random(uint8_t *dst, size_t n, uint32_t seed);

// ── Formatting ──────────────────────────────────────────────────────────

// Format a string into buf (at most size bytes, always null-terminated).
// Supports: %%, %c, %s, %d, %u, %x, %X, %p, %l{d,u,x,X} (long variants),
// field width, zero-padding, and left-justify (-). Returns the number of
// characters that would have been written (excluding null), like vsnprintf.
int utils_vsnprintf(char *buf, size_t size, const char *fmt, va_list ap);

#endif // UTILS_H
