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

#ifndef VXT_DMA_H
#define VXT_DMA_H

#include "vxt/peripheral.h"

// DMA peripheral: Intel 8237 Direct Memory Access Controller.
// 4 channels, I/O ports 0x00-0x0F (registers) and 0x80-0x8F (page).

typedef struct {
    bool     masked;
    bool     auto_init;
    bool     request;
    uint8_t  operation;   // 0=verify, 1=write, 2=read, 3=illegal
    uint8_t  mode;        // 0=demand, 1=single, 2=block, 3=cascade
    uint32_t count;
    uint32_t reload_count;
    uint32_t addr;
    uint32_t reload_addr;
    uint32_t addr_step;   // 1 for increment, 0xFFFFFFFF for decrement
    uint32_t page;
} vxt_dma_channel_t;

typedef struct {
    vxt_peripheral_t  base;        // must be at offset 0
    bool              flip;        // byte flip-flop for 16-bit access
    bool              m2m;         // memory-to-memory enable
    vxt_dma_channel_t channels[4];
} vxt_dma_t;

// Allocate and initialize a DMA peripheral.
vxt_dma_t *vxt_dma_create(void);

#endif // VXT_DMA_H
