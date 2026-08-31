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
// DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDERS OR CONTRIBUTORS BE LIABLE
// FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
// DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
// SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
// CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
// OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
// OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

#ifndef VXT_SOUND_EVENTS_H
#define VXT_SOUND_EVENTS_H

// Sound event IDs emitted by core peripherals and consumed by the frontend mixer.
// These are artificial sound effects (fan noise, drive sounds) separate from
// emulated audio hardware such as the PC speaker.

#define VXT_SOUND_FLOPPY_SEEK    0  // param = seek distance in tracks
#define VXT_SOUND_FLOPPY_READ    1  // param = sectors read
#define VXT_SOUND_FLOPPY_WRITE   2  // param = sectors written
#define VXT_SOUND_HDD_SEEK       3  // param = seek distance in tracks
#define VXT_SOUND_HDD_READ       4  // param = sectors read
#define VXT_SOUND_HDD_WRITE      5  // param = sectors written
#define VXT_SOUND_HOSTFS_ACCESS  6  // param = HostFS command code

#endif // VXT_SOUND_EVENTS_H
