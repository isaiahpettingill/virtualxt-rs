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

#ifndef VXT_DEBUG_SERVER_H
#define VXT_DEBUG_SERVER_H

#include "vxt/machine.h"

#ifdef DEBUG_SERVER

#include <threads.h>

#define VXT_DEBUG_PORT_DEFAULT 12088

typedef struct {
    uint32_t addr;
    bool active;
} vxt_debug_breakpoint_t;

typedef struct {
    uint32_t addr;
    uint32_t length;
    uint8_t access;
    bool active;
} vxt_debug_watch_t;

typedef struct {
    uint8_t type;
    uint16_t value;
    bool active;
} vxt_debug_event_watch_t;

typedef struct {
    uint32_t step;
    uint32_t linear;
    uint16_t cs;
    uint16_t ip;
    uint8_t bytes[4];
} vxt_debug_trace_entry_t;

typedef struct {
    vxt_peripheral_t base;

    uint16_t port;
    int listen_fd;
    int client_fd;
    thrd_t server_thread;
    mtx_t lock;

    bool thread_running;
    bool stop_thread;
    bool connected;
    bool engaged;
    bool halted;
    bool run_requested;
    bool stop_notified;

    char command_queue[32][4096];
    unsigned int command_read;
    unsigned int command_write;

    vxt_debug_breakpoint_t breakpoints[64];
    vxt_debug_watch_t watches[16];
    vxt_debug_event_watch_t event_watches[16];

    vxt_debug_trace_entry_t trace[4096];
    uint32_t trace_head;
    uint32_t step_counter;

    vxt_debug_event_t last_event;
    bool last_event_pending;

    char session_id[17]; // 16 hex chars + NUL

    uint32_t    *frame_buffer;  // pointer to external XRGB8888 framebuffer
    unsigned int fb_width;      // current framebuffer width in pixels
    unsigned int fb_height;     // current framebuffer height in pixels
} vxt_debug_server_t;

vxt_debug_server_t *vxt_debug_server_create(uint16_t port);
bool vxt_debug_server_poll(vxt_debug_server_t *srv, unsigned int cycle_budget);
bool vxt_debug_server_active(vxt_debug_server_t *srv);
bool vxt_debug_server_halted(vxt_debug_server_t *srv);
bool vxt_debug_server_toggle_pause(vxt_debug_server_t *srv);
void vxt_debug_server_set_framebuffer(vxt_debug_server_t *srv, uint32_t *fb,
                                      unsigned int width, unsigned int height);

#else

typedef struct {
    vxt_peripheral_t base;
} vxt_debug_server_t;

static inline vxt_debug_server_t *vxt_debug_server_create(uint16_t port) {
    (void)port;
    return (vxt_debug_server_t *)vxt_allocate_peripheral(sizeof(vxt_debug_server_t));
}

static inline bool vxt_debug_server_poll(vxt_debug_server_t *srv, unsigned int cycle_budget) {
    (void)srv;
    (void)cycle_budget;
    return false;
}

static inline bool vxt_debug_server_active(vxt_debug_server_t *srv) {
    (void)srv;
    return false;
}

static inline bool vxt_debug_server_halted(vxt_debug_server_t *srv) {
    (void)srv;
    return false;
}

static inline bool vxt_debug_server_toggle_pause(vxt_debug_server_t *srv) {
    (void)srv;
    return false;
}

static inline void vxt_debug_server_set_framebuffer(vxt_debug_server_t *srv,
                                                     uint32_t *fb,
                                                     unsigned int width,
                                                     unsigned int height) {
    (void)srv; (void)fb; (void)width; (void)height;
}

#endif

#endif
