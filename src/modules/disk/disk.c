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
#include "modules/guest_mem.h"
#include "modules/disk/disk.h"
#include "vxt/cpu.h"
#include "vxt/machine.h"
#include "vxt/sound_events.h"
#include "utils/utils.h"

// ── Floppy geometry table ───────────────────────────────────────────────

typedef struct {
    int64_t  size;
    uint16_t cylinders;
    uint16_t sectors;
    uint16_t heads;
} floppy_geometry_t;

static const floppy_geometry_t floppy_geometries[] = {
    {512,     40, 8,  1},
    {163840,  40, 8,  1},
    {368640,  40, 9,  2},
    {737280,  80, 9,  2},
    {1228800, 80, 15, 2},
    {1474560, 80, 18, 2},
};

static const floppy_geometry_t *find_floppy_geometry(int64_t size) {
    for (size_t i = 0; i < sizeof(floppy_geometries) / sizeof(floppy_geometries[0]); i++) {
        if (floppy_geometries[i].size == size)
            return &floppy_geometries[i];
    }
    return NULL;
}

bool vxt_disk_size_is_floppy(int64_t size) {
    return find_floppy_geometry(size) != NULL;
}

// ── INT 0x13 result helpers ─────────────────────────────────────────────

static void int13_ok(vxt_registers_t *r, uint8_t count) {
    r->al = count;
    r->ah = 0;
    r->flags &= ~(uint16_t)VXT_FLAG_CARRY;
}

static void int13_err(vxt_registers_t *r) {
    r->ah = 1;
    r->flags |= (uint16_t)VXT_FLAG_CARRY;
}

// Operation pending: BIOS polls port DISK_IO_COMMAND until AH != 0x80.
static void int13_busy(vxt_registers_t *r) {
    r->al = 0;
    r->ah = 0x80;
    r->flags &= ~(uint16_t)VXT_FLAG_CARRY;
}

// Retry the pending sector transfer. Returns VXT_DISK_NOT_READY if still
// blocked, VXT_DISK_SECTOR_SIZE on completion, anything else on error.
static int retry_pending_transfer(vxt_disk_t *disk, vxt_disk_drive_t *d, bool read) {
    if (read)
        return disk->file_api.read(d->fp, disk->pending_buffer, VXT_DISK_SECTOR_SIZE);
    return disk->file_api.write(d->fp, disk->pending_buffer, VXT_DISK_SECTOR_SIZE);
}

static int execute_operation(vxt_disk_t *disk, uint8_t dsk, bool read,
    uint32_t addr, uint16_t cylinders, uint16_t sectors, uint16_t heads,
    uint8_t count)
{
    if (!sectors)
        return 0;

    vxt_disk_drive_t *dev = &disk->drives[dsk];
    bool timing_enabled = dev->is_hd ? disk->harddrive_timing : disk->floppy_timing;

    // Emit seek sound if head position changed.
    int seek_delay = 0;
    if (disk->file_api.set_sound_event) {
        if (dev->current_cylinder != cylinders || dev->current_head != heads) {
            int track_distance = (int)cylinders - (int)dev->current_cylinder;
            if (track_distance < 0) track_distance = -track_distance;
            // Normalize to percentage of drive's total cylinders.
            int normalized = 0;
            if (dev->cylinders > 0)
                normalized = track_distance * 100 / (int)dev->cylinders;
            if (normalized > 100) normalized = 100;
            if (normalized < 1 && track_distance > 0) normalized = 1;
            int event = dev->is_hd ? VXT_SOUND_HDD_SEEK : VXT_SOUND_FLOPPY_SEEK;
            disk->file_api.set_sound_event(event, normalized);
            dev->current_cylinder = cylinders;
            dev->current_head = heads;
            // Proportional seek penalty based on drive type.
            seek_delay = dev->is_hd
                ? (track_distance * VXT_DISK_HDD_SEEK_DELAY)
                : (track_distance * VXT_DISK_FLOPPY_SEEK_DELAY);
        }
    }

    if (timing_enabled && seek_delay > 0)
        vxt_cpu_exec_cycles((unsigned long long)seek_delay);

    int64_t lba = ((int64_t)cylinders * (int64_t)dev->heads +
                   (int64_t)heads) * (int64_t)dev->sectors +
                  (int64_t)sectors - 1;

    if (disk->file_api.seek(dev->fp, lba * VXT_DISK_SECTOR_SIZE, 0) != 0)
        return 0;

    int num = 0;
    while (num < count) {
        uint32_t offset = addr + (uint32_t)num * VXT_DISK_SECTOR_SIZE;

        if (read) {
            int result = disk->file_api.read(dev->fp, disk->pending_buffer,
                VXT_DISK_SECTOR_SIZE);
            if (result == VXT_DISK_NOT_READY) {
                disk->pending.active = true;
                disk->pending.dsk = dsk;
                disk->pending.read = read;
                disk->pending.addr = addr;
                disk->pending.count = count;
                disk->pending.completed = (uint8_t)num;
                disk->pending.lba = lba + num;
                return VXT_DISK_NOT_READY;
            }
            if (result != VXT_DISK_SECTOR_SIZE)
                break;
            guest_write_bytes(offset, disk->pending_buffer, VXT_DISK_SECTOR_SIZE);
        } else {
            guest_read_bytes(offset, disk->pending_buffer, VXT_DISK_SECTOR_SIZE);
            int result = disk->file_api.write(dev->fp, disk->pending_buffer,
                VXT_DISK_SECTOR_SIZE);
            if (result == VXT_DISK_NOT_READY) {
                disk->pending.active = true;
                disk->pending.dsk = dsk;
                disk->pending.read = read;
                disk->pending.addr = addr;
                disk->pending.count = count;
                disk->pending.completed = (uint8_t)num;
                disk->pending.lba = lba + num;
                return VXT_DISK_NOT_READY;
            }
            if (result != VXT_DISK_SECTOR_SIZE)
                break;
        }
        num++;
        if (timing_enabled) {
            int sector_delay = dev->is_hd
                ? VXT_DISK_HDD_SECTOR_DELAY
                : VXT_DISK_FLOPPY_SECTOR_DELAY;
            vxt_cpu_exec_cycles((unsigned long long)sector_delay);
        }
    }

    if (disk->file_api.flush)
        disk->file_api.flush(dev->fp);

    if (disk->file_api.set_sound_event && num > 0) {
        int event = dev->is_hd
            ? (read ? VXT_SOUND_HDD_READ : VXT_SOUND_HDD_WRITE)
            : (read ? VXT_SOUND_FLOPPY_READ : VXT_SOUND_FLOPPY_WRITE);
        disk->file_api.set_sound_event(event, (int)num);
    }

    return num;
}

static uint8_t advance_pending_sector(vxt_disk_t *disk, vxt_disk_drive_t *d,
    vxt_disk_pending_t *p)
{
    vxt_registers_t *r = vxt_machine_registers();

    while (true) {
        if (p->read) {
            uint32_t offset = p->addr +
                (uint32_t)p->completed * VXT_DISK_SECTOR_SIZE;
            guest_write_bytes(offset, disk->pending_buffer, VXT_DISK_SECTOR_SIZE);
        }

        p->completed++;

        if (p->completed >= p->count) {
            p->active = false;
            if (disk->file_api.flush)
                disk->file_api.flush(d->fp);
            if (disk->file_api.set_sound_event && p->completed > 0) {
                int event = d->is_hd
                    ? (p->read ? VXT_SOUND_HDD_READ : VXT_SOUND_HDD_WRITE)
                    : (p->read ? VXT_SOUND_FLOPPY_READ : VXT_SOUND_FLOPPY_WRITE);
                disk->file_api.set_sound_event(event, (int)p->completed);
            }
            int13_ok(r, p->completed);
            return 0x00;
        }

        uint32_t next_addr = p->addr +
            (uint32_t)p->completed * VXT_DISK_SECTOR_SIZE;
        p->lba++;
        if (disk->file_api.seek(d->fp, p->lba * VXT_DISK_SECTOR_SIZE, 0) != 0) {
            p->active = false;
            int13_err(r);
            return 0xFF;
        }

        int result;
        if (p->read) {
            result = disk->file_api.read(d->fp, disk->pending_buffer,
                VXT_DISK_SECTOR_SIZE);
        } else {
            guest_read_bytes(next_addr, disk->pending_buffer, VXT_DISK_SECTOR_SIZE);
            result = disk->file_api.write(d->fp, disk->pending_buffer,
                VXT_DISK_SECTOR_SIZE);
        }

        if (result == VXT_DISK_NOT_READY)
            return 0x80;

        if (result != VXT_DISK_SECTOR_SIZE) {
            p->active = false;
            int13_err(r);
            return 0xFF;
        }
    }
}

static void execute_and_set(vxt_disk_t *disk, bool read) {
    vxt_registers_t *r = vxt_machine_registers();
    vxt_disk_drive_t *d = &disk->drives[r->dl];

    if (!d->fp) {
        int13_err(r);
    } else {
        int result = execute_operation(disk, r->dl, read,
            vxt_linear_address(r->es, r->bx),
            (uint16_t)r->ch + (uint16_t)(r->cl / 64) * 256,
            (uint16_t)(r->cl & 0x3F),
            (uint16_t)r->dh, r->al);
        if (result == VXT_DISK_NOT_READY)
            int13_busy(r);
        else if (result < 0)
            int13_err(r);
        else
            int13_ok(r, (uint8_t)result);
    }
}

static void bootstrap(vxt_disk_t *disk) {
    vxt_disk_drive_t *d = &disk->drives[disk->boot_drive];
    vxt_registers_t *r = vxt_machine_registers();

    if (!d->fp) {
        r->flags |= (uint16_t)VXT_FLAG_CARRY;
        return;
    }

    r->dl = disk->boot_drive;
    int result = execute_operation(disk, disk->boot_drive, true,
        VXT_DISK_BOOT_ADDRESS, 0, 1, 0, 1);
    if (result == VXT_DISK_NOT_READY)
        int13_busy(r);
    else if (result < 0)
        int13_err(r);
    else
        int13_ok(r, (uint8_t)result);
}

// ── Peripheral callbacks ────────────────────────────────────────────────

static bool disk_install(vxt_peripheral_t *self) {
    vxt_register_io_range(self, DISK_IO_BOOTSTRAP, DISK_IO_RESULT_HI);
    return true;
}

static void disk_destroy(vxt_peripheral_t *self) {
    vxt_disk_t *disk = (vxt_disk_t *)self;
    disk->pending.active = false;
    for (int i = 0; i < 0x100; i++) {
        if (disk->drives[i].fp) {
            if (disk->file_api.close)
                disk->file_api.close(disk->drives[i].fp);
            disk->drives[i].fp = NULL;
        }
    }
}

static bool disk_reset(vxt_peripheral_t *self) {
    vxt_disk_t *disk = (vxt_disk_t *)self;
    disk->pending.active = false;
    for (int i = 0; i < 0x100; i++) {
        disk->drives[i].status = 0;
        disk->drives[i].error = false;
    }
    return true;
}

static const char *disk_name(vxt_peripheral_t *self) {
    (void)self;
    return "Disk Controller";
}

static uint8_t disk_io_in(vxt_peripheral_t *self, uint16_t port) {
    vxt_disk_t *disk = (vxt_disk_t *)self;
    vxt_registers_t *r = vxt_machine_registers();
    switch (port) {
    case DISK_IO_BOOTSTRAP:
        return (disk->boot_drive >= 0x80) ? 0 : 0xFF;
    case DISK_IO_COMMAND:
    {
        vxt_disk_drive_t *d = &disk->drives[r->dl];
        if (disk->pending.active && disk->pending.dsk == r->dl) {
            vxt_disk_pending_t *p = &disk->pending;
            int result = retry_pending_transfer(disk, d, p->read);
            if (result == VXT_DISK_NOT_READY)
                return 0x80;
            if (result != VXT_DISK_SECTOR_SIZE) {
                p->active = false;
                int13_err(r);
                return 0xFF;
            }
            return advance_pending_sector(disk, d, p);
        }
        return 0x00;
    }
    case DISK_IO_RESULT_LO:
        return r->al;
    case DISK_IO_RESULT_HI:
        return r->ah;
    default:
        return 0xFF;
    }
}

static void disk_io_out(vxt_peripheral_t *self, uint16_t port, uint8_t data) {
    (void)data;
    vxt_disk_t *disk = (vxt_disk_t *)self;
    if (port == DISK_IO_BOOTSTRAP) {
        bootstrap(disk);
        return;
    }
    if (port != DISK_IO_COMMAND)
        return;

    vxt_registers_t *r = vxt_machine_registers();
    vxt_disk_drive_t *d = &disk->drives[r->dl];

    switch (r->ah) {
    case 0x0:
        r->ah = 0;
        r->flags &= ~(uint16_t)VXT_FLAG_CARRY;
        break;
    case 0x1:
        r->ah = d->status;
        r->flags = d->error ?
            (r->flags | (uint16_t)VXT_FLAG_CARRY) :
            (r->flags & ~(uint16_t)VXT_FLAG_CARRY);
        return;
    case 0x2:
        execute_and_set(disk, true);
        break;
    case 0x3:
        execute_and_set(disk, false);
        break;
    case 0x4: case 0x5: case 0x6: case 0x7:
        r->ah = 0;
        r->flags &= ~(uint16_t)VXT_FLAG_CARRY;
        break;
    case 0x8:
        if (!d->fp) {
            r->ah = 0xAA;
            r->flags |= (uint16_t)VXT_FLAG_CARRY;
        } else {
            r->ax = 0;
            r->flags &= ~(uint16_t)VXT_FLAG_CARRY;
            r->ch = (uint8_t)((d->cylinders - 1) & 0xFF);
            r->cl = (uint8_t)((((d->cylinders - 1) >> 2) & 0xC0) |
                              (d->sectors & 0x3F));
            r->dh = (uint8_t)(d->heads - 1);
            if (r->dl < 0x80) {
                r->bl = 4;
                r->dl = 2;
            } else {
                r->dl = disk->num_hd;
            }
        }
        break;
    case 0x18:
        r->ah = 1;
        /* fall through */
    default:
        r->flags |= (uint16_t)VXT_FLAG_CARRY;
        break;
    }

    d->status = r->ah;
    d->error = (r->flags & VXT_FLAG_CARRY) != 0;

    if (d->is_hd)
        vxt_bus_write(vxt_linear_address(0x40, 0x74), r->ah);
}

// ── Helper: mount disk by path using the disk's file API ────────────────

static bool disk_mount_path(vxt_disk_t *disk, int drive_num, const char *path) {
    if (!disk->file_api.open)
        return false;

    // Try read-write first, then read-only.
    void *fp = disk->file_api.open(path,
        VXT_DISK_FILE_READ_WRITE | VXT_DISK_FILE_UPDATE_EXISTING);
    if (!fp)
        fp = disk->file_api.open(path, VXT_DISK_FILE_READ);
    if (!fp)
        return false;

    // Auto-detect: if drive_num is 0xFF, pick floppy (0) or HD (0x80) based on
    // file size.
    if (drive_num == 0xFF) {
        int64_t fsize = disk->file_api.size ? disk->file_api.size(fp) : -1;
        drive_num = vxt_disk_size_is_floppy(fsize) ? 0 : 0x80;
    }

    return vxt_disk_mount(disk, drive_num, fp);
}

// Config callback: handles INI keys for the disk controller.
// Section must be "disk".
static bool disk_config(vxt_peripheral_t *self, const char *section,
                        const char *key, const char *value) {
    vxt_disk_t *disk = (vxt_disk_t *)self;

    if (utils_strcmp(section, "disk") != 0)
        return false;

    if (utils_strcmp(key, "umount") == 0) {
        unsigned long num = utils_strtoul(value, NULL, 0);
        if (num >= 0x80)
            return false;  // Can't unmount hard drive.
        vxt_disk_unmount(disk, (int)num);
        return true;
    }

    if (utils_strcmp(key, "boot") == 0) {
        unsigned long boot = utils_strtoul(value, NULL, 0);
        vxt_disk_set_boot_drive(disk, (int)boot);
        return true;
    }

    if (utils_strcmp(key, "floppy_timing") == 0) {
        disk->floppy_timing = utils_parse_bool(value);
        return true;
    }

    if (utils_strcmp(key, "harddrive_timing") == 0) {
        disk->harddrive_timing = utils_parse_bool(value);
        return true;
    }

    if (utils_strcmp(key, "auto") == 0) {
        return disk_mount_path(disk, 0xFF, value);
    }

    if (utils_strcmp(key, "A") == 0) {
        return disk_mount_path(disk, 0, value);
    }

    if (utils_strcmp(key, "C") == 0) {
        return disk_mount_path(disk, 0x80, value);
    }

    return false;
}

// ── Public API ──────────────────────────────────────────────────────────

vxt_disk_t *vxt_disk_create(const vxt_disk_file_api_t *api) {
    vxt_disk_t *disk = (vxt_disk_t *)vxt_allocate_peripheral(sizeof(vxt_disk_t));
    if (api)
        disk->file_api = *api;
    disk->floppy_timing = true;
    disk->harddrive_timing = true;
    disk->base = (vxt_peripheral_t){
        .class   = VXT_CLASS_GENERIC,
        .install = disk_install,
        .destroy = disk_destroy,
        .reset   = disk_reset,
        .config  = disk_config,
        .name    = disk_name,
        .io_in   = disk_io_in,
        .io_out  = disk_io_out,
    };
    return disk;
}

void vxt_disk_set_file_api(vxt_disk_t *disk, const vxt_disk_file_api_t *api) {
    if (disk && api)
        disk->file_api = *api;
}

void vxt_disk_set_boot_drive(vxt_disk_t *disk, int num) {
    disk->boot_drive = (uint8_t)(num & 0xFF);
}

bool vxt_disk_mount(vxt_disk_t *disk, int num, void *fp) {
    if (!fp)
        return disk->drives[num & 0xFF].fp != NULL;

    if (disk->file_api.seek(fp, 0, 2) != 0)
        return false;
    int64_t size = disk->file_api.tell(fp);
    if (size < 0)
        return false;
    if (disk->file_api.seek(fp, 0, 0) != 0)
        return false;

    num &= 0xFF;
    if (disk->drives[num].fp)
        vxt_disk_unmount(disk, num);

    vxt_disk_drive_t *d = &disk->drives[num];

    const floppy_geometry_t *geom = find_floppy_geometry(size);
    if (geom) {
        d->cylinders = geom->cylinders;
        d->sectors   = geom->sectors;
        d->heads     = geom->heads;
        d->is_hd     = false;
    } else {
        d->sectors = 63;
        d->heads = 16;
        d->cylinders = (uint16_t)(size / (63 * 16 * VXT_DISK_SECTOR_SIZE));
        d->is_hd = true;
        disk->num_hd++;
    }

    d->fp = fp;
    d->size = size;
    d->status = 0;
    d->error = false;
    d->current_cylinder = 0;
    d->current_head = 0;
    return true;
}

bool vxt_disk_unmount(vxt_disk_t *disk, int num) {
    num &= 0xFF;
    vxt_disk_drive_t *d = &disk->drives[num];
    bool has_disk = d->fp != NULL;
    if (d->fp) {
        if (disk->file_api.close)
            disk->file_api.close(d->fp);
    }
    if (d->is_hd && disk->num_hd > 0)
        disk->num_hd--;
    *d = (vxt_disk_drive_t){0};
    return has_disk;
}

VXT_MODULE(disk) {
    vxt_disk_t *disk = vxt_disk_create(NULL);
    vxt_register_peripheral(&disk->base, inst_name);
    return true;
}
