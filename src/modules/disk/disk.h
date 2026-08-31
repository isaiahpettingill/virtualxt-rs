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

#ifndef VXT_DISK_H
#define VXT_DISK_H

#include "vxt/peripheral.h"

#define VXT_DISK_SECTOR_SIZE 512
#define VXT_DISK_BOOT_ADDRESS 0x7C00

// I/O port assignments (see docs/SPEC.md).
#define DISK_IO_BOOTSTRAP  0xB0  // out: bootstrap; in: 0 = hard disk boot, 0xFF = floppy
#define DISK_IO_COMMAND    0xB1  // out: dispatch INT 0x13; in: poll/drive status
#define DISK_IO_RESULT_LO  0xB2  // in: AL result
#define DISK_IO_RESULT_HI  0xB3  // in: AH result

// Proportional seek delay per track (in CPU cycles).
#define VXT_DISK_FLOPPY_SEEK_DELAY 10000
#define VXT_DISK_HDD_SEEK_DELAY    2000

// Per-sector transfer delay (in CPU cycles).
#define VXT_DISK_FLOPPY_SECTOR_DELAY 8000
#define VXT_DISK_HDD_SECTOR_DELAY    800

// Portable host file access mode flags.
#define VXT_DISK_FILE_READ           (1u << 0)
#define VXT_DISK_FILE_WRITE          (1u << 1)
#define VXT_DISK_FILE_READ_WRITE     (VXT_DISK_FILE_READ | VXT_DISK_FILE_WRITE)
#define VXT_DISK_FILE_UPDATE_EXISTING (1u << 2)

// Special return value from read/write callbacks indicating that the frontend
// has started an asynchronous operation and the BIOS should poll for completion.
#define VXT_DISK_NOT_READY  -2

typedef struct {
    void     *fp;
    int64_t   size;
    bool      is_hd;
    uint16_t  cylinders;
    uint16_t  sectors;
    uint16_t  heads;
    uint16_t  current_cylinder;
    uint16_t  current_head;
    uint8_t   status;
    bool      error;
} vxt_disk_drive_t;

typedef struct {
    void    *(*open)(const char *path, unsigned mode);
    int      (*read)(void *fp, void *buf, int size);
    int      (*write)(void *fp, const void *buf, int size);
    int      (*seek)(void *fp, int64_t offset, int whence);
    int64_t  (*tell)(void *fp);
    void     (*close)(void *fp);
    int64_t  (*size)(void *fp);
    void     (*flush)(void *fp);
    void     (*set_sound_event)(int event, int param);
} vxt_disk_file_api_t;

typedef struct {
    bool      active;
    uint8_t   dsk;
    bool      read;
    uint32_t  addr;
    uint8_t   count;
    uint8_t   completed;
    int64_t   lba;
} vxt_disk_pending_t;

typedef struct {
    vxt_peripheral_t    base;
    uint8_t             boot_drive;
    uint8_t             num_hd;
    bool                floppy_timing;
    bool                harddrive_timing;
    vxt_disk_drive_t    drives[0x100];
    vxt_disk_file_api_t file_api;
    vxt_disk_pending_t  pending;
    uint8_t             pending_buffer[VXT_DISK_SECTOR_SIZE];
} vxt_disk_t;

vxt_disk_t *vxt_disk_create(const vxt_disk_file_api_t *api);
void  vxt_disk_set_file_api(vxt_disk_t *disk, const vxt_disk_file_api_t *api);
void  vxt_disk_set_boot_drive(vxt_disk_t *disk, int num);
bool  vxt_disk_mount(vxt_disk_t *disk, int num, void *fp);
bool  vxt_disk_unmount(vxt_disk_t *disk, int num);

// Returns true if the image size matches a known floppy geometry.
bool  vxt_disk_size_is_floppy(int64_t size);

#endif // VXT_DISK_H
