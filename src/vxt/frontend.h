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
// DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDERS OR CONTRIBUTORS BE LIABLE
// FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
// DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
// SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
// CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
// OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
// OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

#ifndef VXT_FRONTEND_H
#define VXT_FRONTEND_H

#include <stdint.h>
#include <stddef.h>

// ── Video configuration ─────────────────────────────────────────────────
//
// Passed from the frontend to video adapters during machine setup.
// Set once via vxt_set_video_config() before vxt_machine_init(); adapters
// read it during their install() callback.

typedef struct {
    uint32_t *frame_buffer;        // External XRGB8888 framebuffer pointer
    void (*modeset_callback)(unsigned int width, unsigned int height);
} vxt_video_config_t;

// Set the global video configuration. Must be called before machine init.
void vxt_set_video_config(const vxt_video_config_t *cfg);

// Get the global video configuration. Returns NULL if not set.
const vxt_video_config_t *vxt_get_video_config(void);

// ── Input state callback ────────────────────────────────────────────────
//
// Matches the common host input-state callback shape:
//   int16_t (*)(unsigned port, unsigned device, unsigned index, unsigned id)
// Modules that need host input (mouse, joystick) read this during install().

typedef int16_t (*vxt_input_state_fn)(unsigned port, unsigned device,
                                      unsigned index, unsigned id);

// Set the global input state callback. Must be called before machine init.
void vxt_set_input_state_callback(vxt_input_state_fn cb);

// Get the global input state callback. Returns NULL if not set.
vxt_input_state_fn vxt_get_input_state_callback(void);

// ── File-loader API ─────────────────────────────────────────────────────
//
// The frontend sets a global file-loader so that freestanding modules can
// load files (e.g. ROM images, disk images) without libc.

typedef struct vxt_file_loader {
    // Load a file by path. Returns a pointer to the data and sets *size.
    // Returns NULL on failure. The returned pointer is valid until released.
    const uint8_t *(*load)(const char *path, size_t *size, void *userdata);

    // Release a previously loaded file buffer.
    void (*release)(const uint8_t *data, void *userdata);

    void *userdata;
} vxt_file_loader_t;

// Set the global file-loader. Must be called before any module config
// that requires file access.
void vxt_set_file_loader(const vxt_file_loader_t *loader);

// Load a file via the global file-loader. Returns NULL on failure.
const uint8_t *vxt_load_file(const char *path, size_t *size);

// Release a file buffer obtained via vxt_load_file().
void vxt_release_file(const uint8_t *data);

#endif // VXT_FRONTEND_H
