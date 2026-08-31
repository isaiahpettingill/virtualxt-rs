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

#ifndef VXT_UART_H
#define VXT_UART_H

#include "vxt/peripheral.h"

// ── 8250 UART register state ────────────────────────────────────────────
//
// Passed to consumers through the config callback so they can inspect
// register values (e.g. baud rate divisor, line control) to configure
// their external transport accordingly.

typedef struct vxt_uart_registers {
    uint16_t divisor;   // Baud Rate Divisor (written via DLAB).
    uint8_t  ien;       // Interrupt Enable Register.
    uint8_t  lcr;       // Line Control Register.
    uint8_t  mcr;       // Modem Control Register.
    uint8_t  lsr;       // Line Status Register.
    uint8_t  msr;       // Modem Status Register.
} vxt_uart_registers_t;

// ── UART consumer callback interface ────────────────────────────────────
//
// Consumers (e.g. serial mouse, serial passthrough) attach to a
// UART instance by providing this callback table. The UART core calls
// these at the appropriate moments:
//
//   config -- A UART register was written by the guest. reg_index
//             identifies which register (0 = divisor, 1 = IEN,
//             3 = LCR, 4 = MCR). Consumers can inspect the full
//             register set to reconfigure their transport.
//
//   data   -- The guest transmitted a byte (wrote to the data register).
//             The consumer should handle it (e.g. forward to a serial
//             port, assemble into a packet).
//
//   ready  -- The UART's RX holding register is now empty (the guest
//             read the previous byte). The consumer can push another
//             byte via vxt_uart_write().

typedef struct vxt_uart_interface {
    void (*config)(vxt_peripheral_t *uart,
                   const vxt_uart_registers_t *regs,
                   int reg_index, void *userdata);
    void (*data)(vxt_peripheral_t *uart,
                 uint8_t byte, void *userdata);
    void (*ready)(vxt_peripheral_t *uart,
                  void *userdata);
    void *userdata;
} vxt_uart_interface_t;

// ── UART peripheral ─────────────────────────────────────────────────────

typedef struct vxt_uart {
    vxt_peripheral_t     base;

    vxt_uart_registers_t regs;
    vxt_uart_interface_t callbacks;

    uint16_t     base_port;
    unsigned int irq;

    uint8_t      pending;       // Pending interrupt bitmask.
    uint8_t      prev_msr;      // Previous MSR value (for delta bits).

    bool         has_rx_data;
    uint8_t      rx_data;
    uint8_t      tx_data;
} vxt_uart_t;

// ── Public API ──────────────────────────────────────────────────────────

// Create a UART peripheral at the given base I/O port with the given IRQ.
vxt_uart_t *vxt_uart_create(uint16_t base_port, unsigned int irq);

// Attach consumer callbacks. Replaces any previously set callbacks.
void vxt_uart_set_callbacks(vxt_peripheral_t *p,
                            const vxt_uart_interface_t *intrf);

// Push a byte into the UART's RX holding register (as if received from
// an external device). Fires an RX interrupt if IEN permits.
void vxt_uart_write(vxt_peripheral_t *p, uint8_t data);

// Returns true if the RX holding register is empty (safe to push a byte).
bool vxt_uart_ready(vxt_peripheral_t *p);

// Get the UART's base I/O port address.
uint16_t vxt_uart_address(vxt_peripheral_t *p);

#endif // VXT_UART_H
