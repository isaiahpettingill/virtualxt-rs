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

#ifndef CRT_H
#define CRT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Software CRT post-processing filter.
//
// The filter adapts to the source line count. Low-line modes use a 2x
// vertical upscale with pronounced scanlines; taller modes stay at native
// height with a milder in-place scanline treatment to avoid banding after
// host-side resampling.
//
// Pixel format is XRGB8888 (one uint32_t per pixel, 0x00RRGGBB, native
// endianness). Input and output pitches equal the width.
//
// The filter keeps module-static buffers for persistence and a pair of small
// vignette lookup tables. The LUTs are rebuilt on demand when the input
// dimensions change.
//
// crt_filter_reset() must be called whenever the filter transitions
// from disabled to enabled, or when the source resolution changes, to avoid
// ghosts and stale LUT entries.
//
// Not thread-safe.

// Implementation functions (always available).
void crt_filter_reset_impl(void);
unsigned crt_filter_output_height_impl(unsigned height);
void crt_filter_apply_impl(const uint32_t *src,
                           unsigned width,
                           unsigned height,
                           uint32_t *dst);

#ifndef CRT_FILTER_EXTERNAL
// Default trampolines — compiled into the libretro core for normal builds.
// When CRT_FILTER_EXTERNAL is defined, the platform kernel provides these.

// Drop the persistence history and mark the internal LUTs stale so
// they will be rebuilt on the next apply() call.
void crt_filter_reset(void);

// Return the filtered output height for a source frame of `height` rows.
unsigned crt_filter_output_height(unsigned height);

// Apply the CRT filter.
//   src    : source pixels, width*height, row-major, XRGB8888.
//   width  : source width in pixels; must not exceed FB_MAX_WIDTH (see
//            core.c). The filter clamps internally as a safeguard.
//   height : source height in pixels; output has crt_filter_output_height()
//            rows.
//   dst    : destination buffer, must hold at least
//            width*crt_filter_output_height(height) pixels.
//            Must not alias src.
void crt_filter_apply(const uint32_t *src,
                      unsigned width,
                      unsigned height,
                      uint32_t *dst);
#else
// External trampolines — provided by the platform kernel.
extern void crt_filter_reset(void);
extern unsigned crt_filter_output_height(unsigned height);
extern void crt_filter_apply(const uint32_t *src,
                             unsigned width,
                             unsigned height,
                             uint32_t *dst);
#endif

#ifdef __cplusplus
}
#endif

#endif // CRT_H
