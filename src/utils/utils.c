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

#include "utils/utils.h"

// ── Memory operations ───────────────────────────────────────────────────

void *utils_memset(void *dst, int val, size_t n) {
    unsigned char *d = (unsigned char *)dst;
    unsigned char v = (unsigned char)val;
    for (size_t i = 0; i < n; i++)
        d[i] = v;
    return dst;
}

void *utils_memcpy(void *dst, const void *src, size_t n) {
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    for (size_t i = 0; i < n; i++)
        d[i] = s[i];
    return dst;
}

int utils_memcmp(const void *a, const void *b, size_t n) {
    const unsigned char *pa = (const unsigned char *)a;
    const unsigned char *pb = (const unsigned char *)b;
    for (size_t i = 0; i < n; i++) {
        if (pa[i] != pb[i])
            return (pa[i] < pb[i]) ? -1 : 1;
    }
    return 0;
}

// ── String operations ───────────────────────────────────────────────────

size_t utils_strlen(const char *s) {
    size_t len = 0;
    while (s[len])
        len++;
    return len;
}

int utils_strcmp(const char *a, const char *b) {
    while (*a && (*a == *b)) {
        a++;
        b++;
    }
    return (int)(unsigned char)*a - (int)(unsigned char)*b;
}

size_t utils_strlcpy(char *dst, const char *src, size_t size) {
    size_t src_len = utils_strlen(src);
    if (size > 0) {
        size_t copy_len = (src_len < size - 1) ? src_len : size - 1;
        utils_memcpy(dst, src, copy_len);
        dst[copy_len] = '\0';
    }
    return src_len;
}

size_t utils_strlcat(char *dst, const char *src, size_t size) {
    size_t dst_len = utils_strlen(dst);
    size_t src_len = utils_strlen(src);
    if (dst_len >= size)
        return size + src_len;
    size_t remain = size - dst_len;
    size_t copy_len = (src_len < remain - 1) ? src_len : remain - 1;
    utils_memcpy(dst + dst_len, src, copy_len);
    dst[dst_len + copy_len] = '\0';
    return dst_len + src_len;
}

const char *utils_strstr(const char *haystack, const char *needle) {
    size_t hlen = utils_strlen(haystack);
    size_t nlen = utils_strlen(needle);
    if (nlen > hlen)
        return NULL;
    for (size_t i = 0; i <= hlen - nlen; i++) {
        size_t j = 0;
        while (j < nlen && haystack[i + j] == needle[j])
            j++;
        if (j == nlen)
            return haystack + i;
    }
    return NULL;
}

// ── Numeric parsing ─────────────────────────────────────────────────────

static int digit_value(char c, int base) {
    int v;
    if (c >= '0' && c <= '9')
        v = c - '0';
    else if (c >= 'a' && c <= 'f')
        v = 10 + c - 'a';
    else if (c >= 'A' && c <= 'F')
        v = 10 + c - 'A';
    else
        return -1;
    return (v < base) ? v : -1;
}

unsigned long utils_strtoul(const char *s, const char **endp, int base) {
    // Skip leading whitespace.
    while (*s == ' ' || *s == '\t')
        s++;

    // Auto-detect base.
    if (base == 0) {
        if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
            base = 16;
            s += 2;
        } else {
            base = 10;
        }
    } else if (base == 16 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        s += 2;
    }

    unsigned long result = 0;
    while (*s) {
        int d = digit_value(*s, base);
        if (d < 0)
            break;
        result = result * (unsigned long)base + (unsigned long)d;
        s++;
    }

    if (endp)
        *endp = s;
    return result;
}

bool utils_parse_bool(const char *value) {
    return (utils_strcmp(value, "true") == 0) ||
           (utils_strcmp(value, "1") == 0) ||
           (utils_strcmp(value, "yes") == 0) ||
           (utils_strcmp(value, "on") == 0);
}

// ── Misc ────────────────────────────────────────────────────────────────

void utils_fill_random(uint8_t *dst, size_t n, uint32_t seed) {
    for (size_t i = 0; i < n; i++) {
        seed = seed * 1103515245u + 12345u;
        dst[i] = (uint8_t)(seed >> 16);
    }
}

// ── Formatting ──────────────────────────────────────────────────────────

// Emit one character to the buffer (if space remains).
static int emit(char *buf, size_t size, size_t pos, char c) {
    if (pos < size - 1)
        buf[pos] = c;
    return 1;
}

// Emit a string of len characters, with optional field width and padding.
static size_t emit_padded(char *buf, size_t size, size_t pos,
                          const char *s, size_t len,
                          int width, char pad, bool left) {
    size_t written = 0;
    int padding = (width > (int)len) ? width - (int)len : 0;

    if (!left) {
        for (int i = 0; i < padding; i++)
            written += (size_t)emit(buf, size, pos + written, pad);
    }
    for (size_t i = 0; i < len; i++)
        written += (size_t)emit(buf, size, pos + written, s[i]);
    if (left) {
        for (int i = 0; i < padding; i++)
            written += (size_t)emit(buf, size, pos + written, ' ');
    }
    return written;
}

// Format an unsigned value into a local buffer and return its length.
// out must be at least 21 bytes (enough for 2^64 in decimal).
static size_t fmt_unsigned(char *out, unsigned long val, int base, bool upper) {
    static const char digits_lower[] = "0123456789abcdef";
    static const char digits_upper[] = "0123456789ABCDEF";
    const char *digits = upper ? digits_upper : digits_lower;

    if (val == 0) {
        out[0] = '0';
        return 1;
    }

    char tmp[21];
    size_t n = 0;
    while (val) {
        tmp[n++] = digits[val % (unsigned long)base];
        val /= (unsigned long)base;
    }
    // Reverse into out.
    for (size_t i = 0; i < n; i++)
        out[i] = tmp[n - 1 - i];
    return n;
}

int utils_vsnprintf(char *buf, size_t size, const char *fmt, va_list ap) {
    if (!buf || size == 0)
        return 0;

    size_t pos = 0;

    while (*fmt) {
        if (*fmt != '%') {
            pos += (size_t)emit(buf, size, pos, *fmt);
            fmt++;
            continue;
        }
        fmt++; // skip '%'

        // Flags.
        bool left = false;
        bool zero_pad = false;
        while (*fmt == '-' || *fmt == '0') {
            if (*fmt == '-') left = true;
            if (*fmt == '0') zero_pad = true;
            fmt++;
        }
        if (left) zero_pad = false; // left-justify overrides zero-pad.

        // Width.
        int width = 0;
        while (*fmt >= '0' && *fmt <= '9') {
            width = width * 10 + (*fmt - '0');
            fmt++;
        }

        // Precision (e.g., %.12s).
        int precision = -1;
        if (*fmt == '.') {
            fmt++;
            precision = 0;
            while (*fmt >= '0' && *fmt <= '9') {
                precision = precision * 10 + (*fmt - '0');
                fmt++;
            }
        }

        // Length modifier.
        bool is_long = false;
        if (*fmt == 'l') {
            is_long = true;
            fmt++;
        }

        char pad = zero_pad ? '0' : ' ';
        char num_buf[21];

        switch (*fmt) {
        case '\0':
            // Trailing '%' at end of format string.
            goto done;

        case '%':
            pos += (size_t)emit(buf, size, pos, '%');
            break;

        case 'c': {
            char c = (char)va_arg(ap, int);
            pos += emit_padded(buf, size, pos, &c, 1, width, ' ', left);
            break;
        }

        case 's': {
            const char *s = va_arg(ap, const char *);
            if (!s) s = "(null)";
            size_t len = utils_strlen(s);
            if (precision >= 0 && (size_t)precision < len)
                len = (size_t)precision;
            pos += emit_padded(buf, size, pos, s, len, width, ' ', left);
            break;
        }

        case 'd': {
            long val = is_long ? va_arg(ap, long) : (long)va_arg(ap, int);
            bool neg = (val < 0);
            unsigned long uval = neg ? (unsigned long)(-(val + 1)) + 1 : (unsigned long)val;
            size_t n = fmt_unsigned(num_buf + 1, uval, 10, false);
            if (neg) {
                num_buf[0] = '-';
                pos += emit_padded(buf, size, pos, num_buf, n + 1, width, pad, left);
            } else {
                pos += emit_padded(buf, size, pos, num_buf + 1, n, width, pad, left);
            }
            break;
        }

        case 'u': {
            unsigned long val = is_long ? va_arg(ap, unsigned long) : (unsigned long)va_arg(ap, unsigned int);
            size_t n = fmt_unsigned(num_buf, val, 10, false);
            pos += emit_padded(buf, size, pos, num_buf, n, width, pad, left);
            break;
        }

        case 'x':
        case 'X': {
            bool upper = (*fmt == 'X');
            unsigned long val = is_long ? va_arg(ap, unsigned long) : (unsigned long)va_arg(ap, unsigned int);
            size_t n = fmt_unsigned(num_buf, val, 16, upper);
            pos += emit_padded(buf, size, pos, num_buf, n, width, pad, left);
            break;
        }

        case 'p': {
            void *ptr = va_arg(ap, void *);
            unsigned long val = (unsigned long)(uintptr_t)ptr;
            // "0x" prefix.
            pos += (size_t)emit(buf, size, pos, '0');
            pos += (size_t)emit(buf, size, pos, 'x');
            size_t n = fmt_unsigned(num_buf, val, 16, false);
            pos += emit_padded(buf, size, pos, num_buf, n, width > 2 ? width - 2 : 0, '0', left);
            break;
        }

        default:
            // Unknown specifier -- emit literally.
            pos += (size_t)emit(buf, size, pos, '%');
            pos += (size_t)emit(buf, size, pos, *fmt);
            break;
        }
        fmt++;
    }

done:
    // Always null-terminate.
    if (pos < size)
        buf[pos] = '\0';
    else
        buf[size - 1] = '\0';

    return (int)pos;
}
