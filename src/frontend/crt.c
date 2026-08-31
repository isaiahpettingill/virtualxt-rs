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
// DISCLAIMED.

#include "crt.h"

#include <stddef.h>  // size_t

// ── Tunables ────────────────────────────────────────────────────────────
//
// All ratios use a power-of-two denominator so the hot path stays on shifts
// and integer multiplies under -O2.

// Odd-row brightness as a fraction of the source. 230/256 ≈ 0.90
// (75% reduction from the original 154/256 ≈ 0.60).
#define SCANLINE_DIM_NUM    230u

// Phosphor decay weights used when a pixel gets darker. Brightening happens
// immediately; fading happens gradually so cursor blinks and redraws leave a
// visible afterglow. 64/256 new, 192/256 old = 25/75.
#define PERSIST_NEW_NUM     112u
#define PERSIST_OLD_NUM     144u

// Vignette corner brightness. 199/256 ≈ 0.78, reducing the vignette effect
// by 25% compared to the previous setting.
#define VIGNETTE_MIN_FACTOR 199u

// Peak additive center lift. 72/256 of the vignette excess yields about +29
// RGB steps at the screen center while borders remain black.
#define CENTER_BLACK_LIFT_NUM 72u

// Center-weighted scanline relief. The dark row is nudged slightly back
// toward the bright-row vignette factor so scanline contrast eases off near
// the middle without changing the borders.
#define CENTER_SCANLINE_RELIEF_NUM 64u

// High-line modes such as EGA 350-line text already have enough native row
// density that doubling them into 700 alternating rows aliases into thick
// bands on many displays. Keep those modes at native height and use a milder
// in-place dark-row modulation instead.
// 248/256 ≈ 0.97 (75% reduction from the original 224/256 ≈ 0.88).
#define HIGHLINE_SCANLINE_DIM_NUM 248u
#define CRT_DOUBLESCAN_MAX_HEIGHT 240u

// Subtle CRT motion to keep static screens from feeling frozen. The rolling
// luminance bar is intentionally low-frequency and vertical-only so text stays
// stable. The scanline wobble is smaller and just breathes the stripe
// contrast over time.
#define CRT_ROLL_PERIOD_FRAMES        192u
#define CRT_ROLL_BAR_HEIGHT_DIVISOR    5u
#define CRT_ROLL_AMPLITUDE_LOWLINE    16u
#define CRT_ROLL_AMPLITUDE_HIGHLINE   12u
#define CRT_WOBBLE_PERIOD_FRAMES       48u
#define CRT_WOBBLE_AMPLITUDE_LOWLINE   14u
#define CRT_WOBBLE_AMPLITUDE_HIGHLINE   9u

// Low-amplitude animated monochrome grain added after persistence so static
// screens feel less sterile without smearing into the phosphor history.
#define CRT_NOISE_AMPLITUDE_LOWLINE    4u
#define CRT_NOISE_AMPLITUDE_HIGHLINE   3u

// ── Static buffer sizing ────────────────────────────────────────────────
//
// Must match FB_MAX_WIDTH * FB_MAX_HEIGHT in core.c. Sized for the
// largest native mode currently emulated (EGA 640x350) plus the 2x
// vertical upscale performed by this filter.

#define CRT_MAX_WIDTH   720u
#define CRT_MAX_HEIGHT  700u
#define CRT_MAX_PIXELS  (CRT_MAX_WIDTH * CRT_MAX_HEIGHT)

// ── Module-static buffers ───────────────────────────────────────────────

// Previous output frame for phosphor persistence blending.
static uint32_t crt_prev[CRT_MAX_PIXELS];
static int      crt_prev_valid = 0;

// The vignette is stored as two 1D tables instead of a full-frame LUT.
// This keeps memory traffic down in the hot path: two tiny cache-friendly
// reads are cheaper than streaming another width*height array every frame.
static uint16_t crt_vignette_x[CRT_MAX_WIDTH];
static uint16_t crt_vignette_y[CRT_MAX_HEIGHT];

static unsigned vignette_w = 0;
static unsigned vignette_h = 0;
static unsigned crt_anim_phase = 0;

// ── Per-pixel primitives ────────────────────────────────────────────────

static inline uint32_t pack_rgb(uint32_t r, uint32_t g, uint32_t b) {
    return (r << 16) | (g << 8) | b;
}

// (a + 2b + c) >> 2 per channel. 9-bit intermediate fits in uint32_t.
static inline uint32_t blur3(uint32_t a, uint32_t b, uint32_t c) {
    uint32_t r = (((a >> 16) & 0xFFu) + 2u * ((b >> 16) & 0xFFu) + ((c >> 16) & 0xFFu)) >> 2;
    uint32_t g = (((a >>  8) & 0xFFu) + 2u * ((b >>  8) & 0xFFu) + ((c >>  8) & 0xFFu)) >> 2;
    uint32_t bl = ((a & 0xFFu) + 2u * (b & 0xFFu) + (c & 0xFFu)) >> 2;
    return pack_rgb(r, g, bl);
}

// Scale each channel by num/256.
static inline uint32_t scale_rgb_256(uint32_t p, uint32_t num) {
    uint32_t r = (((p >> 16) & 0xFFu) * num) >> 8;
    uint32_t g = (((p >>  8) & 0xFFu) * num) >> 8;
    uint32_t b = (( p        & 0xFFu) * num) >> 8;
    return pack_rgb(r, g, b);
}

// Add a small grayscale floor after the vignette scale so center blacks glow a
// little while border pixels can still fall back to true black.
static inline uint32_t lift_black_level(uint32_t p, uint32_t lift) {
    uint32_t r = ((p >> 16) & 0xFFu) + lift;
    uint32_t g = ((p >>  8) & 0xFFu) + lift;
    uint32_t b = ( p        & 0xFFu) + lift;
    if (r > 0xFFu) r = 0xFFu;
    if (g > 0xFFu) g = 0xFFu;
    if (b > 0xFFu) b = 0xFFu;
    return pack_rgb(r, g, b);
}

static inline uint32_t black_lift_from_vignette(uint32_t vig) {
    if (vig <= VIGNETTE_MIN_FACTOR) return 0;
    return ((vig - VIGNETTE_MIN_FACTOR) * CENTER_BLACK_LIFT_NUM) >> 8;
}

static inline uint32_t soften_scanline_factor(uint32_t dark_factor,
                                              uint32_t vig_dark,
                                              uint32_t vig_bright) {
    if (vig_bright <= VIGNETTE_MIN_FACTOR) return dark_factor;

    uint32_t relief = ((vig_bright - VIGNETTE_MIN_FACTOR) * CENTER_SCANLINE_RELIEF_NUM) >> 8;
    return dark_factor + (((vig_dark - dark_factor) * relief) >> 8);
}

static inline int crt_use_doublescan(unsigned height) {
    return (height <= CRT_DOUBLESCAN_MAX_HEIGHT);
}

static inline uint32_t triangle_wave(unsigned pos, unsigned period) {
    if (period < 2u) return 0;
    unsigned half = period / 2u;
    pos %= period;
    if (pos >= half)
        pos = period - pos;
    return (pos * 256u) / half;
}

static inline uint32_t rolling_bar_mod(unsigned y,
                                       unsigned out_height,
                                       uint32_t amplitude) {
    if (out_height == 0 || amplitude == 0) return 256u;

    unsigned bar_height = out_height / CRT_ROLL_BAR_HEIGHT_DIVISOR;
    if (bar_height < 32u) bar_height = 32u;

    unsigned center = ((crt_anim_phase % CRT_ROLL_PERIOD_FRAMES) * (out_height + bar_height)) / CRT_ROLL_PERIOD_FRAMES;
    unsigned pos = y + bar_height;
    unsigned dist = (pos > center) ? (pos - center) : (center - pos);
    if (dist >= bar_height)
        return 256u;

    uint32_t ramp = ((bar_height - dist) * 256u) / bar_height;
    return 256u + ((amplitude * ramp) >> 8);
}

static inline uint32_t scanline_wobble(unsigned amplitude) {
    uint32_t tri = triangle_wave(crt_anim_phase % CRT_WOBBLE_PERIOD_FRAMES,
                                 CRT_WOBBLE_PERIOD_FRAMES);
    return 256u - amplitude + ((2u * amplitude * tri) >> 8);
}

static inline uint32_t apply_factor_mod(uint32_t factor, uint32_t mod) {
    uint32_t scaled = (factor * mod) >> 8;
    return (scaled > 256u) ? 256u : scaled;
}

static inline uint32_t add_signed_gray(uint32_t p, int32_t delta) {
    int32_t r = (int32_t)((p >> 16) & 0xFFu) + delta;
    int32_t g = (int32_t)((p >>  8) & 0xFFu) + delta;
    int32_t b = (int32_t)( p        & 0xFFu) + delta;

    if (r < 0) r = 0; else if (r > 255) r = 255;
    if (g < 0) g = 0; else if (g > 255) g = 255;
    if (b < 0) b = 0; else if (b > 255) b = 255;
    return pack_rgb((uint32_t)r, (uint32_t)g, (uint32_t)b);
}

static inline uint32_t hash32(uint32_t v) {
    v ^= v >> 16;
    v *= 0x7FEB352Du;
    v ^= v >> 15;
    v *= 0x846CA68Bu;
    v ^= v >> 16;
    return v;
}

static inline uint32_t add_noise(uint32_t p,
                                 unsigned x,
                                 unsigned y,
                                 uint32_t amplitude) {
    if (amplitude == 0u) return p;

    uint32_t lum = (((p >> 16) & 0xFFu) + ((p >> 8) & 0xFFu) + (p & 0xFFu)) / 3u;
    uint32_t strength = amplitude;
    if (lum > 208u) strength = 0u;
    else if (lum > 144u) strength = (strength > 0u) ? (strength - 1u) : 0u;
    if (strength == 0u) return p;

    uint32_t seed = x * 0x1F123BB5u ^ y * 0x9E3779B9u ^ crt_anim_phase * 0x85EBCA6Bu;
    int32_t delta = (int32_t)(hash32(seed) & 0x7u) - 3;
    delta = (delta * (int32_t)strength) / 3;
    return add_signed_gray(p, delta);
}

static inline uint32_t persist_channel(uint32_t current, uint32_t history) {
    if (current >= history)
        return current;
    return ((current * PERSIST_NEW_NUM) + (history * PERSIST_OLD_NUM)) >> 8;
}

// Apply a decay-style persistence curve and immediately cache the result for
// the next frame. Bright pixels rise immediately, while fading pixels decay
// over multiple frames for a more visible CRT afterglow.
static inline uint32_t store_with_persistence(uint32_t current,
                                              uint32_t *history) {
    uint32_t out = current;
    if (crt_prev_valid) {
        uint32_t prev = *history;
        uint32_t r = persist_channel((current >> 16) & 0xFFu, (prev >> 16) & 0xFFu);
        uint32_t g = persist_channel((current >>  8) & 0xFFu, (prev >>  8) & 0xFFu);
        uint32_t b = persist_channel( current        & 0xFFu,  prev        & 0xFFu);
        out = pack_rgb(r, g, b);
    }
    *history = out;
    return out;
}

// ── Vignette LUT rebuild ────────────────────────────────────────────────
//
// A separable vignette is a deliberate performance tradeoff. It is not a
// mathematically perfect radial falloff, but it looks convincing in motion
// and avoids touching another full-screen LUT every frame.

static void rebuild_vignette_luts(unsigned width, unsigned height) {
    if (width == 0 || height == 0) return;

    const unsigned cx = width / 2u;
    const unsigned cy = height / 2u;
    const uint64_t max_dx2 = (uint64_t)((width  > 1u) ? cx : 1u) * (uint64_t)((width  > 1u) ? cx : 1u);
    const uint64_t max_dy2 = (uint64_t)((height > 1u) ? cy : 1u) * (uint64_t)((height > 1u) ? cy : 1u);
    const uint32_t drop = 256u - VIGNETTE_MIN_FACTOR;

    for (unsigned x = 0; x < width; x++) {
        int dx = (int)x - (int)cx;
        uint64_t dx2 = (uint64_t)(dx * dx);
        uint32_t t_q16 = (uint32_t)((dx2 << 16) / max_dx2);
        if (t_q16 > 65536u) t_q16 = 65536u;
        crt_vignette_x[x] = (uint16_t)(256u - (drop * t_q16) / 65536u);
    }

    for (unsigned y = 0; y < height; y++) {
        int dy = (int)y - (int)cy;
        uint64_t dy2 = (uint64_t)(dy * dy);
        uint32_t t_q16 = (uint32_t)((dy2 << 16) / max_dy2);
        if (t_q16 > 65536u) t_q16 = 65536u;
        crt_vignette_y[y] = (uint16_t)(256u - (drop * t_q16) / 65536u);
    }

    vignette_w = width;
    vignette_h = height;
}

static void ensure_vignette_luts(unsigned width, unsigned height) {
    if (vignette_w != width || vignette_h != height)
        rebuild_vignette_luts(width, height);
}

// ── Main filter pass ────────────────────────────────────────────────────

static void apply_filter(const uint32_t *src,
                         unsigned width,
                         unsigned height,
                         uint32_t *dst) {
    const unsigned out_pitch = width;
    const unsigned last_x = width - 1u;
    const uint32_t wobble = scanline_wobble(CRT_WOBBLE_AMPLITUDE_LOWLINE);
    const uint32_t scanline_dim = apply_factor_mod(SCANLINE_DIM_NUM, wobble);

    for (unsigned y = 0; y < height; y++) {
        const uint32_t *src_row = src + (size_t)y * width;
        uint32_t *bright = dst + (size_t)(2u * y) * out_pitch;
        uint32_t *dark   = dst + (size_t)(2u * y + 1u) * out_pitch;
        uint32_t *prev_br = crt_prev + (size_t)(2u * y) * out_pitch;
        uint32_t *prev_dk = crt_prev + (size_t)(2u * y + 1u) * out_pitch;
        uint32_t row_mod_bright = rolling_bar_mod(2u * y, height * 2u, CRT_ROLL_AMPLITUDE_LOWLINE);
        uint32_t row_mod_dark   = rolling_bar_mod(2u * y + 1u, height * 2u, CRT_ROLL_AMPLITUDE_LOWLINE);
        const uint32_t vig_y_bright = apply_factor_mod(crt_vignette_y[2u * y], row_mod_bright);
        const uint32_t vig_y_dark   = apply_factor_mod(crt_vignette_y[2u * y + 1u], row_mod_dark);
        // Rolling window: after the first pixel, each step loads only one new
        // source pixel instead of re-reading left/center/right from memory.
        uint32_t left   = src_row[0];
        uint32_t center = src_row[0];
        uint32_t right  = src_row[width > 1u ? 1u : 0u];

        for (unsigned x = 0; x < width; x++) {
            uint32_t vig_x = crt_vignette_x[x];
            uint32_t vig_bright = (vig_x * vig_y_bright) >> 8;
            uint32_t vig_dark   = (vig_x * vig_y_dark) >> 8;
            uint32_t dark_factor = (scanline_dim * vig_dark) >> 8;
            dark_factor = soften_scanline_factor(dark_factor, vig_dark, vig_bright);
            uint32_t black_lift_bright = black_lift_from_vignette(vig_bright);
            uint32_t black_lift_dark   = black_lift_from_vignette(vig_dark);

            uint32_t softened = blur3(left, center, right);
            uint32_t bright_px = lift_black_level(scale_rgb_256(softened, vig_bright), black_lift_bright);
            uint32_t dark_px   = lift_black_level(scale_rgb_256(softened, dark_factor), black_lift_dark);

            bright[x] = add_noise(store_with_persistence(bright_px, &prev_br[x]),
                                  x, 2u * y, CRT_NOISE_AMPLITUDE_LOWLINE);
            dark[x]   = add_noise(store_with_persistence(dark_px, &prev_dk[x]),
                                  x, 2u * y + 1u, CRT_NOISE_AMPLITUDE_LOWLINE);

            left = center;
            center = right;
            if (x + 2u < width)
                right = src_row[x + 2u];
            else
                right = src_row[last_x];
        }
    }

    crt_prev_valid = 1;
}

static void apply_filter_highline(const uint32_t *src,
                                  unsigned width,
                                  unsigned height,
                                  uint32_t *dst) {
    const unsigned last_x = width - 1u;
    const uint32_t wobble = scanline_wobble(CRT_WOBBLE_AMPLITUDE_HIGHLINE);

    for (unsigned y = 0; y < height; y++) {
        const uint32_t *src_row = src + (size_t)y * width;
        uint32_t *out_row = dst + (size_t)y * width;
        uint32_t *prev_row = crt_prev + (size_t)y * width;
        uint32_t row_mod = rolling_bar_mod(y, height, CRT_ROLL_AMPLITUDE_HIGHLINE);
        const uint32_t vig_y = apply_factor_mod(crt_vignette_y[y], row_mod);
        const uint32_t scanline_dim = (y & 1u)
            ? apply_factor_mod(HIGHLINE_SCANLINE_DIM_NUM, wobble)
            : 256u;

        uint32_t left   = src_row[0];
        uint32_t center = src_row[0];
        uint32_t right  = src_row[width > 1u ? 1u : 0u];

        for (unsigned x = 0; x < width; x++) {
            uint32_t vig = (crt_vignette_x[x] * vig_y) >> 8;
            uint32_t factor = (scanline_dim * vig) >> 8;
            uint32_t black_lift = black_lift_from_vignette(vig);
            uint32_t softened = blur3(left, center, right);
            uint32_t out_px = lift_black_level(scale_rgb_256(softened, factor), black_lift);

            out_row[x] = add_noise(store_with_persistence(out_px, &prev_row[x]),
                                   x, y, CRT_NOISE_AMPLITUDE_HIGHLINE);

            left = center;
            center = right;
            if (x + 2u < width)
                right = src_row[x + 2u];
            else
                right = src_row[last_x];
        }
    }

    crt_prev_valid = 1;
}

// ── Public API ──────────────────────────────────────────────────────────

void crt_filter_reset_impl(void) {
    crt_prev_valid = 0;
    vignette_w = 0;
    vignette_h = 0;
    crt_anim_phase = 0;
}

unsigned crt_filter_output_height_impl(unsigned height) {
    if (crt_use_doublescan(height))
        return height * 2u;
    return height;
}

void crt_filter_apply_impl(const uint32_t *src,
                           unsigned width,
                           unsigned height,
                           uint32_t *dst) {
    if (width == 0 || height == 0) return;

    // Defensive clamp: frontend sizes dst for CRT_MAX_PIXELS so this should
    // never trip, but keeping the guard here makes the filter self-contained.
    if (width > CRT_MAX_WIDTH)        width  = CRT_MAX_WIDTH;
    if (height > CRT_MAX_HEIGHT / 2u) height = CRT_MAX_HEIGHT / 2u;

    unsigned out_height = crt_filter_output_height_impl(height);
    ensure_vignette_luts(width, out_height);
    if (crt_use_doublescan(height))
        apply_filter(src, width, height, dst);
    else
        apply_filter_highline(src, width, height, dst);
    crt_anim_phase++;
}

#ifndef CRT_FILTER_EXTERNAL
void crt_filter_reset(void) {
    crt_filter_reset_impl();
}

unsigned crt_filter_output_height(unsigned height) {
    return crt_filter_output_height_impl(height);
}

void crt_filter_apply(const uint32_t *src,
                      unsigned width,
                      unsigned height,
                      uint32_t *dst) {
    crt_filter_apply_impl(src, width, height, dst);
}
#endif
