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

#ifndef VXT_PERIPHERAL_H
#define VXT_PERIPHERAL_H

#include "vxt/common.h"

// ── Peripheral class bitmask ────────────────────────────────────────────

#define VXT_CLASS_GENERIC  (1u << 0)
#define VXT_CLASS_DEBUGGER (1u << 1)
#define VXT_CLASS_PIC      (1u << 2)
#define VXT_CLASS_DMA      (1u << 3)
#define VXT_CLASS_PPI      (1u << 4)
#define VXT_CLASS_PIT      (1u << 5)
#define VXT_CLASS_UART     (1u << 6)
#define VXT_CLASS_VIDEO    (1u << 7)
#define VXT_CLASS_AUDIO    (1u << 8)

// ── CPU type enum ───────────────────────────────────────────────────────

typedef enum {
    VXT_CPU_8088 = 0,
    VXT_CPU_V20  = 1,
} vxt_cpu_type_t;

// ── CPU flags (bit positions in FLAGS register) ─────────────────────────

#define VXT_FLAG_CARRY      (1u << 0)
#define VXT_FLAG_RESERVED_0 (1u << 1)
#define VXT_FLAG_PARITY     (1u << 2)
#define VXT_FLAG_AUXILIARY   (1u << 4)
#define VXT_FLAG_ZERO       (1u << 6)
#define VXT_FLAG_SIGN       (1u << 7)
#define VXT_FLAG_TRAP       (1u << 8)
#define VXT_FLAG_INTERRUPT  (1u << 9)
#define VXT_FLAG_DIRECTION  (1u << 10)
#define VXT_FLAG_OVERFLOW   (1u << 11)

#define VXT_VALID_LOW_FLAGS  (VXT_FLAG_CARRY | VXT_FLAG_PARITY | VXT_FLAG_AUXILIARY | VXT_FLAG_ZERO | VXT_FLAG_SIGN)
#define VXT_VALID_HIGH_FLAGS (VXT_FLAG_TRAP | VXT_FLAG_INTERRUPT | VXT_FLAG_DIRECTION | VXT_FLAG_OVERFLOW)
#define VXT_VALID_FLAGS      (VXT_VALID_LOW_FLAGS | VXT_VALID_HIGH_FLAGS)

// ── Timer ID ────────────────────────────────────────────────────────────

typedef int vxt_timer_id_t;

// ── CPU registers ───────────────────────────────────────────────────────
//
// Uses unions so that AX can be accessed as a 16-bit word or as AL/AH
// individually. Layout assumes little-endian (x86).

typedef struct vxt_registers {
    union { uint16_t ax; struct { uint8_t al, ah; }; };
    union { uint16_t bx; struct { uint8_t bl, bh; }; };
    union { uint16_t cx; struct { uint8_t cl, ch; }; };
    union { uint16_t dx; struct { uint8_t dl, dh; }; };
    uint16_t sp, bp, si, di;
    uint16_t cs, ss, ds, es;
    uint16_t ip;
    uint16_t flags;
    bool     debug;
} vxt_registers_t;

// ── Peripheral vtable ───────────────────────────────────────────────────
//
// The vtable struct is embedded at offset 0 of every device struct.
// All callbacks receive a pointer to the vtable; implementations cast to
// their concrete type.

typedef struct vxt_peripheral {
    uint32_t class;

    bool (*install)(struct vxt_peripheral *self);
    void (*destroy)(struct vxt_peripheral *self);
    bool (*reset)(struct vxt_peripheral *self);
    bool (*config)(struct vxt_peripheral *self,
                   const char *section, const char *key, const char *value);
    const char *(*name)(struct vxt_peripheral *self);

    uint8_t (*read)(struct vxt_peripheral *self, uint32_t addr);
    void    (*write)(struct vxt_peripheral *self, uint32_t addr, uint8_t data);
    uint8_t (*io_in)(struct vxt_peripheral *self, uint16_t port);
    void    (*io_out)(struct vxt_peripheral *self, uint16_t port, uint8_t data);

    void (*timer)(struct vxt_peripheral *self, vxt_timer_id_t id, unsigned int cycles);

    // PIC-only callbacks.
    int  (*pic_next)(struct vxt_peripheral *self);
    void (*pic_irq)(struct vxt_peripheral *self, unsigned int line);

    // DMA-only callbacks.
    uint8_t (*dma_read)(struct vxt_peripheral *self, unsigned int channel);
    void    (*dma_write)(struct vxt_peripheral *self, unsigned int channel, uint8_t data);
} vxt_peripheral_t;

// ── Logging API ─────────────────────────────────────────────────────────
//
// The host sets a global log function so that modules can emit diagnostics
// without depending on a particular frontend.

#include <stdarg.h>

typedef enum {
    VXT_LOG_DEBUG = 0,
    VXT_LOG_INFO  = 1,
    VXT_LOG_WARN  = 2,
    VXT_LOG_ERROR = 3,
    VXT_LOG_PANIC = 4,
} vxt_log_level_t;

// Callback receives a va_list so the variadic-to-va_list forwarding
// happens once in vxt_log(), and the backend can use vsnprintf.
typedef void (*vxt_log_func_t)(vxt_log_level_t level, const char *fmt, va_list ap);

// Set the global log function. Must be called before any module logging.
void vxt_set_log_func(vxt_log_func_t func);

// Log a message at the given level. No-op if no log function is set.
void vxt_log(vxt_log_level_t level, const char *fmt, ...);

// ── Peripheral manager API ──────────────────────────────────────────────

// Register a peripheral. 'name' is an optional instance name (may be NULL).
// Returns its index (0..MAX_PERIPHERALS-1), or -1 on failure.
// The pointer must remain valid until vxt_peripheral_destroy_all().
int vxt_register_peripheral(vxt_peripheral_t *p, const char *name);

// Find a peripheral by instance name. Returns NULL if not found.
vxt_peripheral_t *vxt_peripheral_find_by_name(const char *name);

// Register memory address range [from, to] for peripheral p.
// Both addresses must be 16-byte aligned.
void vxt_register_memory_range(vxt_peripheral_t *p, uint32_t from, uint32_t to);

// Register I/O port range [from, to] for peripheral p.
void vxt_register_io_range(vxt_peripheral_t *p, uint16_t from, uint16_t to);

// Register a timer for peripheral p with interval in microseconds.
// An interval of 0 fires every update.
vxt_timer_id_t vxt_register_timer(vxt_peripheral_t *p, unsigned int interval_us);

// Change the interval of an already-registered timer.
void vxt_set_timer_interval(vxt_peripheral_t *p, vxt_timer_id_t id, unsigned int interval_us);

// Bus dispatch functions.
uint8_t vxt_bus_read(uint32_t addr);
void    vxt_bus_write(uint32_t addr, uint8_t data);
uint8_t vxt_bus_io_in(uint16_t port);
void    vxt_bus_io_out(uint16_t port, uint8_t data);

// Optional debug event hook. The debugger uses this to observe machine-visible
// events without coupling the CPU and bus to a hosted implementation.
typedef enum {
    VXT_DEBUG_EVENT_INTERRUPT,
    VXT_DEBUG_EVENT_SEGMENT_LOAD,
    VXT_DEBUG_EVENT_IO_IN,
    VXT_DEBUG_EVENT_IO_OUT,
} vxt_debug_event_type_t;

typedef struct {
    vxt_debug_event_type_t type;
    uint16_t value;
    uint16_t aux;
} vxt_debug_event_t;

typedef void (*vxt_debug_event_hook_t)(vxt_debug_event_t event, void *userdata);

void vxt_set_debug_event_hook(vxt_debug_event_hook_t hook, void *userdata);
void vxt_bus_debug_event(vxt_debug_event_t event);

// Route an IRQ through the PIC.
void vxt_bus_interrupt(unsigned int irq);

// Query the PIC for the next pending interrupt vector. Returns -1 if none.
int vxt_bus_pic_next(void);

// Get peripheral count and access by index.
int vxt_peripheral_count(void);
vxt_peripheral_t *vxt_peripheral_get(int index);

// Find the first peripheral matching a class bitmask. Returns NULL if none.
vxt_peripheral_t *vxt_peripheral_find_class(uint32_t class_mask);

// Update all timers by the given cycle count using the current machine frequency.
void vxt_update_timers(unsigned int cycles);

// Allocate memory for a peripheral from the peripheral arena.
// Returns a zero-initialized, 16-byte-aligned block.
// Panics if the arena is exhausted.
void *vxt_allocate_peripheral(size_t size);

// Zero a peripheral's state, preserving the vtable. Modules call this
// from their reset handler, then restore any fields that must survive
// a reset (config, timer IDs, callbacks).
void vxt_peripheral_zero_state(vxt_peripheral_t *p, size_t struct_size);

// Reset the peripheral manager state (called during machine create).
void vxt_peripheral_manager_reset(void);

// Destroy all peripherals (called during machine destroy).
void vxt_peripheral_destroy_all(void);

// Install all peripherals. Returns false on failure.
bool vxt_peripheral_install_all(void);

// Reset all peripherals. Returns false on failure.
bool vxt_peripheral_reset_all(void);

// Get the peripheral index for a given peripheral pointer. Returns -1 if not found.
int vxt_peripheral_index(const vxt_peripheral_t *p);

// Set / get the CPU frequency (Hz). Used by peripherals (e.g. PIT) that need
// to convert between CPU cycles and real-time intervals.
void         vxt_bus_set_frequency(unsigned int freq);
unsigned int vxt_bus_frequency(void);

// Print a startup status block: CPU type, peripherals, IO map, memory map.
void vxt_peripheral_print_status(vxt_cpu_type_t cpu_type);

#endif // VXT_PERIPHERAL_H
