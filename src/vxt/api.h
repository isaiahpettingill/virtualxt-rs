// SPDX-License-Identifier: 0BSD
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

#ifndef VXT_API_H
#define VXT_API_H

#include "vxt/machine.h"
#include "modules/disk/disk.h"

#define VXT_CORE_MAX_WIDTH  720
#define VXT_CORE_MAX_HEIGHT 700
#define VXT_CORE_MAX_PIXELS (VXT_CORE_MAX_WIDTH * VXT_CORE_MAX_HEIGHT)
#define VXT_CORE_AUDIO_FREQUENCY 44100

typedef enum {
    VXT_VIDEO_CGA = 0,
    VXT_VIDEO_EGA = 1,
    VXT_VIDEO_HGC = 2,
} vxt_video_type_t;

// Optional devices enabled by vxt_core_create(). The chipset, disk controller,
// BIOS, VXTX ROM, and selected video adapter are always installed.
#define VXT_CORE_ENABLE_EMS       (1u << 0)
#define VXT_CORE_ENABLE_RTC       (1u << 1)
#define VXT_CORE_ENABLE_UART      (1u << 2)
#define VXT_CORE_ENABLE_HOSTFS    (1u << 3)
#define VXT_CORE_ENABLE_MOUSE     (1u << 4)
#define VXT_CORE_ENABLE_JOYSTICK  (1u << 5)

// Host file operations used by the disk controller. The handle is owned by the
// host and is passed back unchanged for every operation. open is not required
// when images are mounted with vxt_core_mount_disk().
typedef struct {
    int      (*read)(void *handle, void *buffer, int size, void *userdata);
    int      (*write)(void *handle, const void *buffer, int size, void *userdata);
    int      (*seek)(void *handle, int64_t offset, int whence, void *userdata);
    int64_t  (*tell)(void *handle, void *userdata);
    int64_t  (*size)(void *handle, void *userdata);
    void     (*close)(void *handle, void *userdata);
    void     (*flush)(void *handle, void *userdata);
    void     (*set_sound_event)(int event, int param, void *userdata);
    void     *userdata;
} vxt_core_file_api_t;

typedef struct {
    vxt_cpu_type_t cpu_type;
    unsigned int   cpu_frequency;
    vxt_video_type_t video;
    uint32_t      *frame_buffer;
    size_t         frame_buffer_len;
    unsigned int   enabled_devices;
    const vxt_core_file_api_t *file_api;
} vxt_core_config_t;

// Create and initialize a standard Turbo PC/XT machine. The framebuffer must
// contain at least VXT_CORE_MAX_PIXELS XRGB8888 pixels. Calls operate on the
// selected context. A default context preserves the legacy frontend API.
// Allocate aligned caller-owned storage, initialize it, then select it before
// using the C API. Enter returns the previous context; restore it after calls.
// NULL selects the process-wide legacy default (not safe for concurrent use).
// Never use one context concurrently or free
// storage before destroying its machine and restoring the previous selection.
size_t vxt_core_context_size(void);
size_t vxt_core_context_alignment(void);
void vxt_core_context_init(void *storage);
void *vxt_core_context_enter(void *context);
bool vxt_core_create(const vxt_core_config_t *config);
void vxt_core_destroy(void);
bool vxt_core_reset(void);

// Execute emulator time. vxt_core_run_for() converts microseconds to CPU
// cycles while retaining the fractional cycle remainder between calls.
vxt_step_t vxt_core_run_cycles(unsigned int cycles);
vxt_step_t vxt_core_run_for(uint64_t microseconds);

// Video output is written directly into the caller-owned framebuffer.
// Dimensions change when the guest changes video mode.
void         vxt_core_set_framebuffer(uint32_t *frame_buffer);
unsigned int vxt_core_video_width(void);
unsigned int vxt_core_video_height(void);

// XT keyboard scan code set 1. Bit 7 indicates key release.
bool vxt_core_push_key(uint8_t scancode);
bool vxt_core_set_time(int64_t epoch_seconds);

// Mount an already-open host file as drive 0..255. The core takes ownership of
// the handle and invokes file_api.close() when the drive is unmounted/destroyed.
bool vxt_core_mount_disk(int drive, void *handle);
bool vxt_core_unmount_disk(int drive);

// Generic access useful to frontends, debuggers, and tests.
uint8_t          vxt_core_read_memory(uint32_t address);
void             vxt_core_write_memory(uint32_t address, uint8_t value);
vxt_registers_t *vxt_core_registers(void);
int16_t          vxt_core_generate_audio_sample(void);
bool             vxt_core_configure(const char *section, const char *key,
                                    const char *value);

#endif // VXT_API_H
