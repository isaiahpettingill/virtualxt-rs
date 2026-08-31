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

#ifndef VXT_PIC_H
#define VXT_PIC_H

#include "vxt/peripheral.h"

// PIC peripheral: Intel 8259 Programmable Interrupt Controller.
// Handles IRQ priority arbitration, masking, and EOI.
// I/O ports 0x20-0x21.

typedef struct {
    vxt_peripheral_t base;        // must be at offset 0
    uint8_t          mask_reg;    // IMR -- interrupt mask register
    uint8_t          request_reg; // IRR -- interrupt request register
    uint8_t          service_reg; // ISR -- in-service register
    uint8_t          icw_step;    // ICW state machine position (0-4)
    uint8_t          read_mode;   // OCW3 read mode (0=IRR, 2=ISR)
    uint8_t          icw[5];      // ICW1-ICW4 storage
} vxt_pic_t;

// Allocate and initialize a PIC peripheral.
vxt_pic_t *vxt_pic_create(void);

#endif // VXT_PIC_H
