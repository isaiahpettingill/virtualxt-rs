// SPDX-License-Identifier: 0BSD
// Internal per-machine storage. Mutable emulation state must live here or in a peripheral.
#ifndef VXT_CONTEXT_H
#define VXT_CONTEXT_H
#include "vxt/api.h"
#include "vxt/frontend.h"
#include "vxt/cpu_internal.h"
#ifdef VXT_CONTEXT_THREADS
#define VXT_CONTEXT_TLS _Thread_local
#else
#define VXT_CONTEXT_TLS
#endif
#ifndef VXT_PERIPHERAL_ARENA_SIZE
#define VXT_PERIPHERAL_ARENA_SIZE (8 * 1024 * 1024)
#endif
typedef struct {
    vxt_registers_t regs;
    cpu_instruction_t decode;
    cpu_state_t execution;
    _Alignas(16) uint8_t arena[VXT_PERIPHERAL_ARENA_SIZE];
    vxt_file_loader_t p_file_loader;
    vxt_log_func_t p_log_func;
    vxt_video_config_t p_video_config;
    vxt_input_state_fn p_input_state_cb;
    size_t p_peripheral_arena_offset;
    vxt_debug_event_hook_t p_debug_event_hook;
    void * p_debug_event_userdata;
    struct {
    vxt_peripheral_t *peripherals[VXT_MAX_PERIPHERALS];
    const char       *inst_names[VXT_MAX_PERIPHERALS];
    int               count;

    uint8_t memory_map[0x10000]; // 16-byte pages, 1 MB
    uint8_t io_map[0x10000];     // per-port, 64K ports

    vxt_peripheral_t *pic;

    struct {
        double       interval; // in seconds
        unsigned int ticks;    // accumulated cycles
        int          pidx;     // owning peripheral index
    } timers[VXT_MAX_TIMERS];
    int timer_count;

    unsigned int cpu_frequency;
    } manager;
    bool a_core_created;
    unsigned int a_core_video_width;
    unsigned int a_core_video_height;
    uint64_t a_core_cycle_remainder;
    vxt_video_type_t a_core_video_type;
    vxt_core_file_api_t a_core_file_api;
} vxt_context_t;
extern VXT_CONTEXT_TLS vxt_context_t *vxt_active_context;
vxt_context_t *vxt_context_default(void);
static inline vxt_context_t *vxt_context_current(void) {
    return vxt_active_context ? vxt_active_context : vxt_context_default();
}
#endif
