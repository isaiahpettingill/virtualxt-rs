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

// Reference: https://wiki.osdev.org/Serial_Ports

#include "modules/modules.h"
#include "modules/uart/uart.h"
#include "utils/utils.h"

// ── Pending interrupt bitmask ───────────────────────────────────────────

enum pending_irq {
    PENDING_RX  = 0x1,
    PENDING_TX  = 0x2,
    PENDING_MSR = 0x4,
    PENDING_LSR = 0x8,
};

// ── Interrupt Enable Register bits ──────────────────────────────────────

enum {
    IEN_ENABLE_RX  = 0x1,
    IEN_ENABLE_TX  = 0x2,
    IEN_ENABLE_LSR = 0x4,
    IEN_ENABLE_MSR = 0x8,
};

// ── Data bits tables ────────────────────────────────────────────────────

static const uint8_t data_bits_mask[4] = { 0x1F, 0x3F, 0x7F, 0xFF };

// ── Internal helpers ────────────────────────────────────────────────────

#define DLAB ((u->regs.lcr >> 7) != 0)

#define CONFIGURE(r)                                            \
    do {                                                        \
        if (u->callbacks.config)                                \
            u->callbacks.config(&u->base, &u->regs, (r),       \
                                u->callbacks.userdata);         \
    } while (0)

#define PROCESS(d)                                              \
    do {                                                        \
        if (u->callbacks.data)                                  \
            u->callbacks.data(&u->base, (d),                    \
                              u->callbacks.userdata);           \
    } while (0)

#define READY                                                   \
    do {                                                        \
        if (u->callbacks.ready)                                 \
            u->callbacks.ready(&u->base,                        \
                               u->callbacks.userdata);          \
    } while (0)

// ── I/O read (8 registers) ─────────────────────────────────────────────

static uint8_t uart_io_in(vxt_peripheral_t *self, uint16_t port) {
    vxt_uart_t *u = (vxt_uart_t *)self;

    switch (port - u->base_port) {
    case 0x0:   // Data Register / Divisor Latch Low
        if (DLAB) {
            return (uint8_t)u->regs.divisor;
        } else {
            u->has_rx_data = false;
            u->pending &= ~PENDING_RX;

            if (u->regs.ien & IEN_ENABLE_LSR) {
                u->pending |= PENDING_LSR;
                vxt_bus_interrupt(u->irq);
            }

            uint8_t data = u->rx_data;
            READY;
            return data;
        }

    case 0x1:   // Interrupt Enable / Divisor Latch High
        return DLAB ? (uint8_t)(u->regs.divisor >> 8) : u->regs.ien;

    case 0x2: { // Interrupt Identification Register (read-only)
        uint8_t ret = u->pending ? 0 : 1;  // Bit 0 = 1 means no interrupt.
        if (u->pending & PENDING_TX) {
            ret |= 0x2;
            u->pending &= ~PENDING_TX;
        } else if (u->pending & PENDING_RX) {
            ret |= 0x4;
        } else if (u->pending & PENDING_LSR) {
            ret |= 0x6;
        }

        if (u->pending)
            vxt_bus_interrupt(u->irq);
        return ret;
    }

    case 0x3:   // Line Control Register
        return u->regs.lcr;

    case 0x4:   // Modem Control Register
        return u->regs.mcr;

    case 0x5: { // Line Status Register
        uint8_t ret = u->regs.lsr | (u->has_rx_data ? 1 : 0);
        u->regs.lsr = 0x60;    // Reset to THRE + TEMT.
        u->pending &= ~PENDING_LSR;
        return ret;
    }

    case 0x6: { // Modem Status Register
        uint8_t ret = u->regs.msr & 0xF0;
        // Compute delta bits from previous MSR state.
        if ((u->regs.msr & 0x10) != (u->prev_msr & 0x10))
            ret |= 0x1;    // Delta CTS.
        if ((u->regs.msr & 0x20) != (u->prev_msr & 0x20))
            ret |= 0x2;    // Delta DSR.
        if ((u->regs.msr & 0x80) != (u->prev_msr & 0x80))
            ret |= 0x8;    // Delta DCD.

        u->prev_msr = u->regs.msr;
        u->pending &= ~PENDING_MSR;
        return ret;
    }

    default:
        return 0xFF;
    }
}

// ── I/O write (8 registers) ────────────────────────────────────────────

static void uart_io_out(vxt_peripheral_t *self, uint16_t port, uint8_t data) {
    vxt_uart_t *u = (vxt_uart_t *)self;

    switch (port - u->base_port) {
    case 0x0:   // Data Register / Divisor Latch Low
        if (DLAB) {
            u->regs.divisor = (u->regs.divisor & 0xFF00) | data;
            CONFIGURE(0);
            return;
        }

        u->tx_data = data_bits_mask[u->regs.lcr & 3] & data;

        // MCR bit 4 = loopback mode.
        if (u->regs.mcr & 0x10) {
            vxt_uart_write(&u->base, u->tx_data);
            return;
        }

        if (u->regs.ien & IEN_ENABLE_TX) {
            u->pending |= PENDING_TX;
            vxt_bus_interrupt(u->irq);
        }

        if (u->regs.ien & IEN_ENABLE_LSR) {
            u->pending |= PENDING_LSR;
            vxt_bus_interrupt(u->irq);
        }

        PROCESS(u->tx_data);
        return;

    case 0x1:   // Interrupt Enable / Divisor Latch High
        if (DLAB) {
            u->regs.divisor = (u->regs.divisor & 0xFF) | ((uint16_t)data << 8);
            CONFIGURE(0);
        } else {
            u->regs.ien = data;
            CONFIGURE(1);
        }
        return;

    case 0x3:   // Line Control Register
        u->regs.lcr = data;
        CONFIGURE(3);
        return;

    case 0x4:   // Modem Control Register
        u->regs.mcr = data;
        CONFIGURE(4);
        return;
    }
}

// ── Peripheral vtable callbacks ─────────────────────────────────────────

static bool uart_install(vxt_peripheral_t *self) {
    vxt_uart_t *u = (vxt_uart_t *)self;
    vxt_register_io_range(self, u->base_port, u->base_port + 7);
    return true;
}

static bool uart_reset(vxt_peripheral_t *self) {
    vxt_uart_t *u = (vxt_uart_t *)self;

    // Preserve callbacks and port/IRQ config across reset.
    vxt_uart_interface_t saved_callbacks  = u->callbacks;
    uint16_t             saved_base_port = u->base_port;
    unsigned int         saved_irq       = u->irq;

    vxt_peripheral_zero_state(self, sizeof(*u));

    u->callbacks = saved_callbacks;
    u->base_port = saved_base_port;
    u->irq       = saved_irq;

    // 8250 power-on defaults.
    u->regs.divisor = 12;   // 9600 baud (115200 / 12).
    u->regs.msr     = 0x30; // CTS + DSR asserted.
    u->regs.lsr     = 0x60; // THRE + TEMT (transmitter idle).

    return true;
}

static const char *uart_name(vxt_peripheral_t *self) {
    (void)self;
    return "UART (National Semiconductor 8250)";
}

// ── Constructor ─────────────────────────────────────────────────────────

vxt_uart_t *vxt_uart_create(uint16_t base_port, unsigned int irq) {
    vxt_uart_t *u = (vxt_uart_t *)vxt_allocate_peripheral(sizeof(vxt_uart_t));

    u->base = (vxt_peripheral_t){
        .class   = VXT_CLASS_UART,
        .install = uart_install,
        .reset   = uart_reset,
        .name    = uart_name,
        .io_in   = uart_io_in,
        .io_out  = uart_io_out,
    };

    u->base_port = base_port;
    u->irq       = irq;

    // Applies the 8250 power-on register defaults.
    uart_reset(&u->base);

    return u;
}

// ── Public API ──────────────────────────────────────────────────────────

void vxt_uart_set_callbacks(vxt_peripheral_t *p,
                            const vxt_uart_interface_t *intrf) {
    vxt_uart_t *u = (vxt_uart_t *)p;
    if (intrf)
        u->callbacks = *intrf;
    else
        utils_memset(&u->callbacks, 0, sizeof(u->callbacks));
}

void vxt_uart_write(vxt_peripheral_t *p, uint8_t data) {
    vxt_uart_t *u = (vxt_uart_t *)p;
    u->rx_data     = data;
    u->has_rx_data = true;

    if (u->regs.ien & IEN_ENABLE_RX) {
        u->pending |= PENDING_RX;
        vxt_bus_interrupt(u->irq);
    }
}

bool vxt_uart_ready(vxt_peripheral_t *p) {
    return !((vxt_uart_t *)p)->has_rx_data;
}

uint16_t vxt_uart_address(vxt_peripheral_t *p) {
    return ((vxt_uart_t *)p)->base_port;
}

VXT_MODULE(uart) {
    // Default: COM1 at 0x3F8, IRQ 4.
    vxt_uart_t *u = vxt_uart_create(0x3F8, 4);
    vxt_register_peripheral(&u->base, inst_name);
    return true;
}
