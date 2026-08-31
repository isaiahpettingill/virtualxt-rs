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

#include "modules/modules.h"
#include "modules/mouse/mouse.h"
#include "modules/uart/uart.h"
#include "vxt/frontend.h"
#include "utils/utils.h"

// ── Circular buffer helpers ─────────────────────────────────────────────

static unsigned int buf_len(const vxt_mouse_t *m) {
    return m->buf_count;
}

static void buf_clear(vxt_mouse_t *m) {
    m->buf_head  = 0;
    m->buf_tail  = 0;
    m->buf_count = 0;
}

static void buf_push(vxt_mouse_t *m, uint8_t byte) {
    if (m->buf_count >= MOUSE_MAX_BUFFER)
        return;  // Drop if full.
    m->buffer[m->buf_tail] = byte;
    m->buf_tail = (m->buf_tail + 1) % MOUSE_MAX_BUFFER;
    m->buf_count++;
}

static uint8_t buf_pop(vxt_mouse_t *m) {
    if (m->buf_count == 0)
        return 0;
    uint8_t byte = m->buffer[m->buf_head];
    m->buf_head = (m->buf_head + 1) % MOUSE_MAX_BUFFER;
    m->buf_count--;
    return byte;
}

// ── Internal helpers ────────────────────────────────────────────────────

// Try to push the next byte from the local buffer into the UART.
static void try_push_to_uart(vxt_mouse_t *m) {
    while (buf_len(m) > 0 && vxt_uart_ready(m->uart)) {
        uint8_t byte = buf_pop(m);
        vxt_uart_write(m->uart, byte);
    }
}

// Push a data byte into the local buffer, then try to flush to UART.
static void push_data(vxt_mouse_t *m, uint8_t data) {
    buf_push(m, data);
    try_push_to_uart(m);
}

// ── UART consumer callbacks ─────────────────────────────────────────────

// Called when the UART's RX holding register becomes empty.
static void mouse_uart_ready(vxt_peripheral_t *uart, void *userdata) {
    (void)uart;
    vxt_mouse_t *m = (vxt_mouse_t *)userdata;
    try_push_to_uart(m);
}

// Called when a UART register is written by the guest.
static void mouse_uart_config(vxt_peripheral_t *uart,
                               const vxt_uart_registers_t *regs,
                               int reg_index, void *userdata) {
    (void)uart;
    vxt_mouse_t *m = (vxt_mouse_t *)userdata;

    // MCR write: bit 1 (RTS) triggers mouse reset/detect.
    if (reg_index == 4 && (regs->mcr & 0x02)) {
        buf_clear(m);
        push_data(m, 'M');  // Microsoft Mouse identification byte.
    }
}

// ── Peripheral vtable callbacks ─────────────────────────────────────────

static bool mouse_install(vxt_peripheral_t *self) {
    vxt_mouse_t *m = (vxt_mouse_t *)self;

    // Find the UART peripheral matching our port address.
    int count = vxt_peripheral_count();
    m->uart = NULL;
    for (int i = 0; i < count; i++) {
        vxt_peripheral_t *p = vxt_peripheral_get(i);
        if (p && (p->class & VXT_CLASS_UART) &&
            vxt_uart_address(p) == m->uart_port) {
            m->uart = p;
            break;
        }
    }

    if (!m->uart) {
        vxt_log(VXT_LOG_ERROR, "Mouse: UART not found at port 0x%X\n",
                (unsigned)m->uart_port);
        return false;
    }

    // Attach our callbacks to the UART.
    vxt_uart_interface_t intrf = {
        .config   = mouse_uart_config,
        .data     = NULL,      // Mouse doesn't receive data from guest.
        .ready    = mouse_uart_ready,
        .userdata = m,
    };
    vxt_uart_set_callbacks(m->uart, &intrf);

    m->poll_timer = vxt_register_timer(self, MOUSE_POLL_INTERVAL_US);
    buf_clear(m);
    return true;
}

static bool mouse_reset(vxt_peripheral_t *self) {
    vxt_mouse_t *m = (vxt_mouse_t *)self;

    // Preserve timer and UART config across reset.
    vxt_timer_id_t    saved_timer     = m->poll_timer;
    uint16_t          saved_uart_port = m->uart_port;
    vxt_peripheral_t *saved_uart      = m->uart;

    vxt_peripheral_zero_state(self, sizeof(*m));

    m->poll_timer = saved_timer;
    m->uart_port  = saved_uart_port;
    m->uart       = saved_uart;

    buf_clear(m);
    return true;
}

static const char *mouse_name(vxt_peripheral_t *self) {
    (void)self;
    return "Serial Microsoft Mouse";
}

static void mouse_timer(vxt_peripheral_t *self, vxt_timer_id_t id,
                         unsigned int cycles) {
    (void)cycles;
    vxt_mouse_t *m = (vxt_mouse_t *)self;

    if (id != m->poll_timer)
        return;

    vxt_input_state_fn input_cb = vxt_get_input_state_callback();
    if (!input_cb)
        return;

    // Don't overflow the buffer -- skip this poll if too full.
    if (buf_len(m) > MOUSE_MAX_BUFFER - 3)
        return;

    // Read mouse state from the host via the input callback.
    // RETRO_DEVICE_MOUSE = 2.
    int16_t x = input_cb(0, 2, 0, 0);  // RETRO_DEVICE_ID_MOUSE_X
    int16_t y = input_cb(0, 2, 0, 1);  // RETRO_DEVICE_ID_MOUSE_Y
    int16_t l = input_cb(0, 2, 0, 2) & 1;  // RETRO_DEVICE_ID_MOUSE_LEFT
    int16_t r = input_cb(0, 2, 0, 3) & 1;  // RETRO_DEVICE_ID_MOUSE_RIGHT

    uint8_t state = (uint8_t)((l << 1) | r);
    if (state == m->button_state && x == 0 && y == 0)
        return;  // No change.
    m->button_state = state;

    // Encode Microsoft Serial Mouse 3-byte protocol:
    //   Byte 1: 01 LB RB Y7 Y6 X7 X6
    //   Byte 2: 00 X5 X4 X3 X2 X1 X0
    //   Byte 3: 00 Y5 Y4 Y3 Y2 Y1 Y0
    uint8_t upper = 0;
    if (x < 0)
        upper = 0x03;   // X sign bits (bits 1:0).
    if (y < 0)
        upper |= 0x0C;  // Y sign bits (bits 3:2).

    push_data(m, (uint8_t)(0x40 | ((state & 3) << 4) | upper));
    push_data(m, (uint8_t)(x & 0x3F));
    push_data(m, (uint8_t)(y & 0x3F));
}

// ── Constructor ─────────────────────────────────────────────────────────

vxt_mouse_t *vxt_mouse_create(void) {
    vxt_mouse_t *m = (vxt_mouse_t *)vxt_allocate_peripheral(sizeof(vxt_mouse_t));

    m->base = (vxt_peripheral_t){
        .class   = VXT_CLASS_GENERIC,
        .install = mouse_install,
        .reset   = mouse_reset,
        .name    = mouse_name,
        .timer   = mouse_timer,
    };

    m->uart_port = MOUSE_DEFAULT_UART_PORT;

    return m;
}

VXT_MODULE(mouse) {
    vxt_mouse_t *m = vxt_mouse_create();
    vxt_register_peripheral(&m->base, inst_name);
    return true;
}

