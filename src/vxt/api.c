// SPDX-License-Identifier: 0BSD

#include "vxt/api.h"
#include "vxt/context.h"

#include "modules/chipset/ppi.h"
#include "modules/cga/cga.h"
#include "modules/ega/ega.h"
#include "modules/ems/ems.h"
#include "modules/hgc/hgc.h"
#include "modules/hostfs/hostfs.h"
#include "modules/joystick/joystick.h"
#include "modules/mouse/mouse.h"
#include "modules/rom/rom.h"
#ifndef NO_RTC
#include "modules/rtc/rtc.h"
#endif
#include "modules/uart/uart.h"
#include "modules/modules.h"
#include "vxt/frontend.h"
#include "utils/utils.h"

#include "../frontend/generated/egabios_rom.h"
#include "../frontend/generated/vxtbios_bin.h"
#include "../frontend/generated/vxtx_bin.h"

#define core_created (vxt_context_current()->a_core_created)
#define core_video_width (vxt_context_current()->a_core_video_width)
#define core_video_height (vxt_context_current()->a_core_video_height)
#define core_cycle_remainder (vxt_context_current()->a_core_cycle_remainder)
#define core_video_type (vxt_context_current()->a_core_video_type)
#define core_file_api (vxt_context_current()->a_core_file_api)

static void core_modeset(unsigned int width, unsigned int height) {
    core_video_width = width;
    core_video_height = height;
}

static bool create_module(const char *module, const char *instance) {
    for (unsigned int i = 0; i < vxt_module_table_count; i++) {
        if (utils_strcmp(vxt_module_table[i].name, module) == 0)
            return vxt_module_table[i].create(instance);
    }
    return false;
}

// The disk module predates the public API and has no userdata field. These
// small trampolines retain the core API's userdata while preserving its ABI.
static int core_disk_read(void *handle, void *buffer, int size) {
    return core_file_api.read ? core_file_api.read(handle, buffer, size, core_file_api.userdata) : -1;
}

static int core_disk_write(void *handle, const void *buffer, int size) {
    return core_file_api.write ? core_file_api.write(handle, buffer, size, core_file_api.userdata) : -1;
}

static int core_disk_seek(void *handle, int64_t offset, int whence) {
    return core_file_api.seek ? core_file_api.seek(handle, offset, whence, core_file_api.userdata) : -1;
}

static int64_t core_disk_tell(void *handle) {
    return core_file_api.tell ? core_file_api.tell(handle, core_file_api.userdata) : -1;
}

static int64_t core_disk_size(void *handle) {
    return core_file_api.size ? core_file_api.size(handle, core_file_api.userdata) : -1;
}

static void core_disk_close(void *handle) {
    if (core_file_api.close)
        core_file_api.close(handle, core_file_api.userdata);
}

static void core_disk_flush(void *handle) {
    if (core_file_api.flush)
        core_file_api.flush(handle, core_file_api.userdata);
}

static void core_disk_sound_event(int event, int param) {
    if (core_file_api.set_sound_event)
        core_file_api.set_sound_event(event, param, core_file_api.userdata);
}

static bool setup_bios(void) {
    vxt_rom_t *bios;
    vxt_rom_t *vxtx;

    if (!create_module("rom", "bios"))
        return false;
    bios = (vxt_rom_t *)vxt_peripheral_find_by_name("bios");
    if (!bios)
        return false;
    vxt_rom_set_data(bios, vxtbios_bin_data, vxtbios_bin_size);
    bios->rom_name = "BIOS";
    bios->rom_base = 0xFE000;

    if (!create_module("rom", "vxtx"))
        return false;
    vxtx = (vxt_rom_t *)vxt_peripheral_find_by_name("vxtx");
    if (!vxtx)
        return false;
    vxt_rom_set_data(vxtx, vxtx_bin_data, vxtx_bin_size);
    vxtx->rom_name = "Disk Extension (VXTX)";
    vxtx->rom_base = 0xFD800;
    return true;
}

static bool setup_video(vxt_video_type_t type) {
    const char *module;
    if (type == VXT_VIDEO_EGA)
        module = "ega";
    else if (type == VXT_VIDEO_HGC)
        module = "hgc";
    else
        module = "cga";

    if (!create_module(module, module))
        return false;

    if (type == VXT_VIDEO_EGA) {
        vxt_rom_t *ega_bios;
        if (!create_module("rom", "egabios"))
            return false;
        ega_bios = (vxt_rom_t *)vxt_peripheral_find_by_name("egabios");
        if (!ega_bios)
            return false;
        vxt_rom_set_data(ega_bios, egabios_rom_data, egabios_rom_size);
        ega_bios->rom_name = "EGA BIOS";
        ega_bios->rom_base = 0xC0000;
    }
    return true;
}

bool vxt_core_create(const vxt_core_config_t *config) {
    vxt_video_config_t video_config;
    vxt_disk_file_api_t disk_api;
    unsigned int frequency;

    if (core_created || !config || !config->frame_buffer ||
        config->frame_buffer_len < VXT_CORE_MAX_PIXELS)
        return false;

    core_video_type = config->video;
    if (core_video_type > VXT_VIDEO_HGC)
        return false;

    if (!vxt_machine_create())
        return false;

    video_config = (vxt_video_config_t){
        .frame_buffer = config->frame_buffer,
        .modeset_callback = core_modeset,
    };
    vxt_set_video_config(&video_config);

    if (config->file_api)
        core_file_api = *config->file_api;
    else
        core_file_api = (vxt_core_file_api_t){0};

    if (!setup_bios() || !create_module("chipset", "chipset") ||
        !create_module("disk", "disk") || !setup_video(core_video_type))
        goto fail;

    if (config->enabled_devices & VXT_CORE_ENABLE_EMS) {
        if (!create_module("ems", "ems")) goto fail;
    }
    if (config->enabled_devices & VXT_CORE_ENABLE_RTC) {
#ifndef NO_RTC
        if (!create_module("rtc", "rtc")) goto fail;
#endif
    }
    if (config->enabled_devices & VXT_CORE_ENABLE_UART) {
        if (!create_module("uart", "uart")) goto fail;
    }
    if (config->enabled_devices & VXT_CORE_ENABLE_HOSTFS) {
        if (!create_module("hostfs", "hostfs")) goto fail;
    }
    if (config->enabled_devices & VXT_CORE_ENABLE_MOUSE) {
        if (!create_module("mouse", "mouse")) goto fail;
    }
    if (config->enabled_devices & VXT_CORE_ENABLE_JOYSTICK) {
        if (!create_module("joystick", "joystick")) goto fail;
    }

    disk_api = (vxt_disk_file_api_t){
        .read = core_disk_read,
        .write = core_disk_write,
        .seek = core_disk_seek,
        .tell = core_disk_tell,
        .close = core_disk_close,
        .size = core_disk_size,
        .flush = core_disk_flush,
        .set_sound_event = core_disk_sound_event,
    };
    vxt_disk_t *disk = (vxt_disk_t *)vxt_peripheral_find_by_name("disk");
    if (!disk)
        goto fail;
    vxt_disk_set_file_api(disk, &disk_api);

    vxt_ppi_t *ppi = (vxt_ppi_t *)vxt_peripheral_find_class(VXT_CLASS_PPI);
    if (ppi)
        vxt_ppi_set_audio_frequency(ppi, VXT_CORE_AUDIO_FREQUENCY);

    frequency = config->cpu_frequency ? config->cpu_frequency : VXT_DEFAULT_CPU_FREQUENCY;
    vxt_machine_set_frequency(frequency);
    if (!vxt_machine_init(config->cpu_type))
        goto fail;

    core_video_width = (core_video_type == VXT_VIDEO_CGA) ? 640
        : (core_video_type == VXT_VIDEO_EGA) ? 640 : 720;
    core_video_height = (core_video_type == VXT_VIDEO_CGA) ? 200 : 350;
    core_cycle_remainder = 0;
    core_created = true;
    return true;

fail:
    vxt_machine_destroy();
    vxt_set_video_config(&(vxt_video_config_t){0});
    return false;
}

void vxt_core_destroy(void) {
    if (!core_created)
        return;
    vxt_machine_destroy();
    vxt_set_video_config(&(vxt_video_config_t){0});
    core_file_api = (vxt_core_file_api_t){0};
    core_cycle_remainder = 0;
    core_created = false;
}

bool vxt_core_reset(void) {
    return core_created && vxt_machine_reset();
}

vxt_step_t vxt_core_run_cycles(unsigned int cycles) {
    if (!core_created)
        return (vxt_step_t){0};
    return vxt_machine_step(cycles);
}

vxt_step_t vxt_core_run_for(uint64_t microseconds) {
    uint64_t total;
    uint64_t cycles;
    if (!core_created)
        return (vxt_step_t){0};
    total = microseconds * (uint64_t)vxt_machine_frequency() + core_cycle_remainder;
    cycles = total / 1000000;
    core_cycle_remainder = total % 1000000;
    return vxt_machine_step((unsigned int)cycles);
}

void vxt_core_set_framebuffer(uint32_t *frame_buffer) {
    vxt_video_config_t config;
    if (!frame_buffer)
        return;
    config = (vxt_video_config_t){
        .frame_buffer = frame_buffer,
        .modeset_callback = core_modeset,
    };
    vxt_set_video_config(&config);

    vxt_peripheral_t *p = vxt_peripheral_find_by_name(
        core_video_type == VXT_VIDEO_CGA ? "cga" :
        core_video_type == VXT_VIDEO_EGA ? "ega" : "hgc");
    if (p) {
        if (core_video_type == VXT_VIDEO_CGA)
            ((vxt_cga_t *)p)->frame_buffer = frame_buffer;
        else if (core_video_type == VXT_VIDEO_EGA)
            ((vxt_ega_t *)p)->frame_buffer = frame_buffer;
        else
            ((vxt_hgc_t *)p)->frame_buffer = frame_buffer;
    }
}

unsigned int vxt_core_video_width(void) { return core_video_width; }
unsigned int vxt_core_video_height(void) { return core_video_height; }

bool vxt_core_push_key(uint8_t scancode) {
    vxt_peripheral_t *p;
    if (!core_created)
        return false;
    p = vxt_peripheral_find_class(VXT_CLASS_PPI);
    if (!p)
        return false;
    vxt_ppi_push_event((vxt_ppi_t *)p, scancode);
    return true;
}

bool vxt_core_set_time(int64_t epoch_seconds) {
#ifndef NO_RTC
    vxt_rtc_t *rtc;
    if (!core_created)
        return false;
    rtc = (vxt_rtc_t *)vxt_peripheral_find_by_name("rtc");
    if (!rtc)
        return false;
    vxt_rtc_set_time(rtc, epoch_seconds);
    return true;
#else
    (void)epoch_seconds;
    return false;
#endif
}

bool vxt_core_mount_disk(int drive, void *handle) {
    vxt_disk_t *disk;
    if (!core_created || !handle)
        return false;
    disk = (vxt_disk_t *)vxt_peripheral_find_by_name("disk");
    return disk && vxt_disk_mount(disk, drive, handle);
}

bool vxt_core_unmount_disk(int drive) {
    vxt_disk_t *disk;
    if (!core_created)
        return false;
    disk = (vxt_disk_t *)vxt_peripheral_find_by_name("disk");
    return disk && vxt_disk_unmount(disk, drive);
}

uint8_t vxt_core_read_memory(uint32_t address) { return vxt_bus_read(address); }
void vxt_core_write_memory(uint32_t address, uint8_t value) { vxt_bus_write(address, value); }
vxt_registers_t *vxt_core_registers(void) { return vxt_machine_registers(); }

int16_t vxt_core_generate_audio_sample(void) {
    vxt_peripheral_t *p = vxt_peripheral_find_class(VXT_CLASS_PPI);
    return p ? vxt_ppi_generate_sample((vxt_ppi_t *)p) : 0;
}

bool vxt_core_configure(const char *section, const char *key, const char *value) {
    return core_created && vxt_machine_configure(section, key, value);
}

// Caller-owned storage keeps the core usable without a heap in bare-metal hosts.
// Legacy C frontends share one default; explicit contexts are independently owned.
// Keep only the selection pointer in TLS, not an 8 MiB arena on every host thread.
static vxt_context_t default_context;
VXT_CONTEXT_TLS vxt_context_t *vxt_active_context = NULL;
vxt_context_t *vxt_context_default(void) { return &default_context; }
size_t vxt_core_context_size(void) { return sizeof(vxt_context_t); }
size_t vxt_core_context_alignment(void) { return _Alignof(vxt_context_t); }
void vxt_core_context_init(void *storage) {
    utils_memset(storage, 0, sizeof(vxt_context_t));
    vxt_context_t *context = (vxt_context_t *)storage;
    context->a_core_video_width = 640;
    context->a_core_video_height = 200;
}
void *vxt_core_context_enter(void *context) {
    vxt_context_t *previous = vxt_active_context;
    vxt_active_context = (vxt_context_t *)context;
    return previous;
}
