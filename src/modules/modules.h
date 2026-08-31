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

#ifndef VXT_MODULES_H
#define VXT_MODULES_H

#include "vxt/peripheral.h"

// Module create function macro.
// Use as a definition:   VXT_MODULE(rom) { ... }
#define VXT_MODULE(name) bool vxt_##name##_module_create(const char *inst_name)

// X-macro manifest: each module adds one line here.
// Adding a new static module means adding one line to MODULE_LIST.
#define MODULE_LIST_ALWAYS(M) \
    M(rom) \
    M(chipset) \
    M(disk) \
    M(cga) \
    M(ega) \
    M(hgc) \
    M(uart) \
    M(hostfs) \
    M(mouse) \
    M(joystick) \
    M(ems)

#ifndef NO_RTC
#define MODULE_LIST(M) MODULE_LIST_ALWAYS(M) M(rtc)
#else
#define MODULE_LIST(M) MODULE_LIST_ALWAYS(M)
#endif

// Forward declarations.
#define _VXT_MODULE_DECL(name) VXT_MODULE(name);
MODULE_LIST(_VXT_MODULE_DECL)
#undef _VXT_MODULE_DECL

// Lookup table type and declaration.
typedef struct {
    const char *name;
    bool (*create)(const char *inst_name);
} vxt_module_entry_t;

extern const vxt_module_entry_t vxt_module_table[];
extern const unsigned int vxt_module_table_count;

#endif // VXT_MODULES_H
