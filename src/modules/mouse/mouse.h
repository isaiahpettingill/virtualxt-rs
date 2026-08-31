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

#ifndef VXT_MOUSE_H
#define VXT_MOUSE_H

#include "vxt/peripheral.h"

// ── Constants ───────────────────────────────────────────────────────────

#define MOUSE_DEFAULT_UART_PORT  0x3F8   // COM1 — must match a registered UART.
#define MOUSE_MAX_BUFFER         24      // 8 packets * 3 bytes each.
#define MOUSE_POLL_INTERVAL_US   25000   // ~40 Hz poll rate (1000000 / 40).

// ── Mouse peripheral ────────────────────────────────────────────────────

typedef struct vxt_mouse {
    vxt_peripheral_t  base;

    // UART discovery: set before install, resolved during install().
    uint16_t          uart_port;
    vxt_peripheral_t *uart;

    // Circular buffer for outgoing mouse data.
    uint8_t           buffer[MOUSE_MAX_BUFFER];
    unsigned int      buf_head;  // Read position.
    unsigned int      buf_tail;  // Write position.
    unsigned int      buf_count; // Number of bytes in buffer.

    uint8_t           button_state;
    vxt_timer_id_t    poll_timer;
} vxt_mouse_t;

// ── Public API ──────────────────────────────────────────────────────────

vxt_mouse_t *vxt_mouse_create(void);

#endif // VXT_MOUSE_H
