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

#include "libretro.h"
#include "vxt/machine.h"
#include "modules/chipset/pic.h"
#include "modules/chipset/pit.h"
#include "modules/chipset/dma.h"
#include "modules/chipset/ppi.h"
#include "modules/disk/disk.h"
#include "modules/cga/cga.h"
#include "modules/ega/ega.h"
#include "modules/hgc/hgc.h"
#include "modules/rom/rom.h"
#include "modules/hostfs/hostfs.h"
#include "modules/mouse/mouse.h"
#include "modules/joystick/joystick.h"
#include "modules/uart/uart.h"
#include "modules/ems/ems.h"
#ifndef NO_RTC
#include "modules/rtc/rtc.h"
#endif
#ifdef DEBUG_SERVER
#include "modules/debug/debug_server.h"
#include <stdio.h>
#endif
#include "modules/modules.h"
#include "utils/utils.h"
#include "frontend/ini.h"
#include "frontend/crt.h"
#include "frontend/audio_mixer.h"
#ifndef NO_SAMPLES
#include "generated/audio_samples.h"
#endif
#include "vxt/frontend.h"

// ── Embedded BIOS data (generated from bios/ directory) ─────────────────


#include "generated/vxtbios_bin.h"
#include "generated/vxtx_bin.h"
#include "generated/egabios_rom.h"
#ifndef NO_DEFAULT_DISK
#include "generated/freedos_hd_img.h"
#endif

// ── Version ─────────────────────────────────────────────────────────────

#ifndef VXT_VERSION
#define VXT_VERSION "0.0.1"
#endif

// ── Weak time() symbol ──────────────────────────────────────────────────
//
// The core library is freestanding, but when loaded as a shared library by
// RetroArch (or any libc-linked host), the dynamic linker resolves this
// weak reference to libc's time(). If unresolved, it stays NULL and the
// RTC is simply not instantiated at runtime.
//
// We use `long` (not time_t) because time_t may not exist in a freestanding
// environment, and `long` matches the ABI on both 32-bit and 64-bit platforms.

#ifndef NO_RTC
__attribute__((weak)) extern long time(long *);
#endif

// ── Constants ───────────────────────────────────────────────────────────

// Maximum native framebuffer dimensions.
//
// Native caps for the currently emulated adapters:
//   CGA : 640x200
//   EGA : 640x350  (width clamped [160,640], height clamped [100,350])
//   HGC : 720x350  (text), 720x348 (graphics)
//
// 720x350 is the largest native width; 700 is the doubled height budget for
// the CRT filter. If VGA (640x480 gfx, 720x400 text) is implemented in the
// future, FB_MAX_HEIGHT will need to grow to accommodate it.
#define FB_MAX_WIDTH    720
#define FB_MAX_HEIGHT   700
#define AUDIO_FREQUENCY 44100
#define MAX_DISK_IMAGES 16
#define PATH_MAX_LEN    4096
#define INI_MAX_SIZE    32768
#define TARGET_FPS      60
#define XT_BREAK_BIT    0x80

#define STR_IMPL(x) #x
#define STR(x) STR_IMPL(x)

// Audio samples generated per frame (44100 / 60 = 735).
#define AUDIO_SAMPLES_PER_FRAME (AUDIO_FREQUENCY / TARGET_FPS)

// Frame time reference: 1/60th of a second in microseconds.
#define FRAME_TIME_REF (1000000 / TARGET_FPS)

// CPU frequencies.
#define CPU_FREQ_477 4770000
#define CPU_FREQ_10M 10000000

// ── Libretro callbacks ──────────────────────────────────────────────────

static retro_environment_t        env_cb          = NULL;
static retro_video_refresh_t      video_cb        = NULL;
static retro_audio_sample_batch_t audio_batch_cb  = NULL;
static retro_input_poll_t         input_poll_cb   = NULL;
static retro_input_state_t        input_state_cb  = NULL;

// ── Logging ─────────────────────────────────────────────────────────────

static retro_log_printf_t log_cb = NULL;

#define LOG_INFO(...)  do { if (log_cb) log_cb(RETRO_LOG_INFO,  "[VirtualXT] " __VA_ARGS__); } while (0)
#define LOG_WARN(...)  do { if (log_cb) log_cb(RETRO_LOG_WARN,  "[VirtualXT] " __VA_ARGS__); } while (0)
#define LOG_ERROR(...) do { if (log_cb) log_cb(RETRO_LOG_ERROR, "[VirtualXT] " __VA_ARGS__); } while (0)
#define LOG_DEBUG(...) do { if (log_cb) log_cb(RETRO_LOG_DEBUG, "[VirtualXT] " __VA_ARGS__); } while (0)

static void vxt_log_adapter(vxt_log_level_t level, const char *fmt, va_list ap) {
    if (!log_cb) return;
    static const enum retro_log_level map[] = {
        RETRO_LOG_DEBUG, RETRO_LOG_INFO, RETRO_LOG_WARN, RETRO_LOG_ERROR, RETRO_LOG_ERROR,
    };
    char buf[512];
    static const char prefix[]       = "[VirtualXT] ";
    static const char panic_prefix[] = "[VirtualXT] PANIC: ";
    const char *pfx     = (level == VXT_LOG_PANIC) ? panic_prefix : prefix;
    size_t      pfx_len = (level == VXT_LOG_PANIC) ? (sizeof(panic_prefix) - 1) : (sizeof(prefix) - 1);
    utils_strlcpy(buf, pfx, sizeof(buf));
    size_t body_cap = sizeof(buf) - pfx_len;
    int written = utils_vsnprintf(buf + pfx_len, body_cap, fmt, ap);
    if ((size_t)written >= body_cap)
        utils_strlcpy(buf + sizeof(buf) - 4, "...", 4);
    log_cb(map[level], "%s", buf);
}

// ── Frame state ─────────────────────────────────────────────────────────

static int64_t  delta_time_us = 0;
static uint32_t framebuffer[FB_MAX_WIDTH * FB_MAX_HEIGHT] = {0};
// Post-processed framebuffer, filled by crt_filter_apply() when the CRT
// filter is enabled. Kept separate so the raw framebuffer can be submitted
// unchanged when the filter is off.
static uint32_t framebuffer_post[FB_MAX_WIDTH * FB_MAX_HEIGHT] = {0};
static unsigned fb_width  = 640;
static unsigned fb_height = 200;

static bool machine_created = false;
static int  undoc_cooldown  = 0;  // Throttle for undocumented-instruction warning.
static bool apply_safe_opts = false;


// ── Peripheral pointer variables ────────────────────────────────────────
// Peripherals referenced after creation (for API calls).

static vxt_ppi_t          *ppi          = NULL;
#ifndef NO_RTC
static vxt_rtc_t          *rtc_instance = NULL;
#endif
#ifdef DEBUG_SERVER
static vxt_debug_server_t *debug_server = NULL;
#endif

static struct retro_vfs_interface *vfs_iface = NULL;
static retro_set_led_state_t led_set_state = NULL;

// ── Forward declarations (used by setup functions) ───────────────────────

static bool str_ends_with(const char *str, const char *suffix);
static void video_modeset(unsigned int width, unsigned int height);
static void show_message(const char *msg, unsigned duration_seconds);
static void *disk_file_open(const char *path, unsigned mode);
static int   disk_file_read(void *fp, void *buf, int size);
static int   disk_file_write(void *fp, const void *buf, int size);
static int   disk_file_seek(void *fp, int64_t offset, int whence);
static int64_t disk_file_tell(void *fp);
static void disk_file_close(void *fp);
static int64_t disk_file_size(void *fp);
static void disk_file_flush(void *fp);
static void disk_set_sound_event(int event, int param);
#ifndef NO_DEFAULT_DISK
static bool write_default_disk_image(char *out_path, size_t out_size, bool reset);
#endif

// HostFS VFS wrapper forward declarations.
static void    *hostfs_vfs_open(const char *path, unsigned mode, unsigned hints);
static void     hostfs_vfs_close(void *fh);
static int64_t  hostfs_vfs_read(void *fh, void *buf, uint64_t len);
static int64_t  hostfs_vfs_write(void *fh, const void *buf, uint64_t len);
static int64_t  hostfs_vfs_seek(void *fh, int64_t offset, int whence);
static int64_t  hostfs_vfs_size(void *fh);
static int      hostfs_vfs_remove(const char *path);
static int      hostfs_vfs_rename(const char *old_path, const char *new_path);
static int      hostfs_vfs_stat(const char *path, int32_t *size);
static int      hostfs_vfs_mkdir(const char *dir);
static void    *hostfs_vfs_opendir(const char *dir, bool include_hidden);
static bool     hostfs_vfs_readdir(void *dirh);
static const char *hostfs_vfs_dirent_get_name(void *dirh);
static bool     hostfs_vfs_dirent_is_dir(void *dirh);
static int      hostfs_vfs_closedir(void *dirh);

// Forward-declare statics referenced by setup functions.
// (Definitions appear later in the file alongside their original sections.)
static bool     opt_boot_hd     = false;
static unsigned opt_cpu_freq    = CPU_FREQ_477;
static vxt_cpu_type_t opt_cpu_type = VXT_CPU_V20;
static bool     opt_enable_hostfs = true;
static bool     opt_enable_ems  = true;
static bool     opt_enable_joystick     = true;
static bool     opt_enable_serial_mouse = true;
static bool     opt_reset_disk  = true;
static bool     opt_show_game_focus = true;
static bool     opt_crt         = true;
static enum { VIDEO_CGA, VIDEO_EGA, VIDEO_HGC } opt_video = VIDEO_CGA;
#ifndef NO_RTC
static bool opt_enable_rtc = true;
#endif
static bool opt_pc_noise = true;
static int  opt_noise_volume = 100;
static char     hostfs_root_path[PATH_MAX_LEN] = {0};  // Derived from .exe/.com content path.
static char     hostfs_launch_path[PATH_MAX_LEN] = {0}; // .exe/.com path for auto-launch.
static char     disk_image_paths[MAX_DISK_IMAGES][PATH_MAX_LEN] = {0};
static unsigned num_disk_images  = 0;
static unsigned disk_image_index = 0;
static bool     disk_ejected     = false;
static const char *save_directory = NULL;

// ── File-loader implementation (wraps libretro VFS) ─────────────────────

static const uint8_t *vfs_file_load(const char *path, size_t *size, void *userdata) {
    (void)userdata;
    if (!vfs_iface || !path) return NULL;

    struct retro_vfs_file_handle *fh =
        vfs_iface->open(path, RETRO_VFS_FILE_ACCESS_READ, 0);
    if (!fh) {
        LOG_ERROR("vfs_file_load: open failed: %s\n", path);
        return NULL;
    }

    int64_t fsize = vfs_iface->size(fh);
    if (fsize <= 0) {
        vfs_iface->close(fh);
        LOG_ERROR("vfs_file_load: invalid size for %s\n", path);
        return NULL;
    }

    // Allocate from the peripheral arena (bump allocator, machine-lifetime).
    // ROM images are small (BIOS=8K, vxtx=2K, EGA BIOS<=64K); no concern.
    uint8_t *buf = (uint8_t *)vxt_allocate_peripheral((size_t)fsize);
    int64_t nread = vfs_iface->read(fh, buf, (uint64_t)fsize);
    vfs_iface->close(fh);

    if (nread != fsize) {
        LOG_ERROR("vfs_file_load: short read %s (%lld of %lld)\n",
                  path, (long long)nread, (long long)fsize);
        return NULL;
    }

    if (size) *size = (size_t)fsize;
    LOG_INFO("vfs_file_load: loaded %s (%lld bytes)\n", path, (long long)fsize);
    return buf;
}

static void vfs_file_release(const uint8_t *data, void *userdata) {
    (void)data;
    (void)userdata;
    // No-op: arena lifetime = machine lifetime.
}

// ── Module constructor implementations ──────────────────────────────────

// ── instantiate / configure wrappers ────────────────────────────────────

static bool instantiate(const char *mod_name, const char *inst_name) {
    // If inst_name is NULL or empty, use mod_name as the section name.
    if (!inst_name || inst_name[0] == '\0')
        inst_name = mod_name;

    for (unsigned i = 0; i < vxt_module_table_count; i++) {
        if (utils_strcmp(vxt_module_table[i].name, mod_name) == 0)
            return vxt_module_table[i].create(inst_name);
    }

    LOG_ERROR("Unknown module: %s\n", mod_name);
    return false;
}

static bool configure(const char *section, const char *key, const char *value) {
    return vxt_machine_configure(section, key, value);
}

// ── Peripheral wiring helpers ───────────────────────────────────────────

static void wire_disk_file_api(vxt_disk_t *disk) {
    if (!disk)
        return;
    vxt_disk_file_api_t file_api = {
        .open    = disk_file_open,
        .read    = disk_file_read,
        .write   = disk_file_write,
        .seek    = disk_file_seek,
        .tell    = disk_file_tell,
        .close   = disk_file_close,
        .size    = disk_file_size,
        .flush           = disk_file_flush,
        .set_sound_event = disk_set_sound_event,
    };
    vxt_disk_set_file_api(disk, &file_api);
}

static void wire_hostfs_vfs(vxt_hostfs_t *hfs) {
    if (!hfs)
        return;
    vxt_hostfs_vfs_t hostfs_vfs = {
        .open            = hostfs_vfs_open,
        .close           = hostfs_vfs_close,
        .read            = hostfs_vfs_read,
        .write           = hostfs_vfs_write,
        .seek            = hostfs_vfs_seek,
        .size            = hostfs_vfs_size,
        .remove          = hostfs_vfs_remove,
        .rename          = hostfs_vfs_rename,
        .stat            = hostfs_vfs_stat,
        .mkdir           = hostfs_vfs_mkdir,
        .opendir         = hostfs_vfs_opendir,
        .readdir         = hostfs_vfs_readdir,
        .dirent_get_name = hostfs_vfs_dirent_get_name,
        .dirent_is_dir   = hostfs_vfs_dirent_is_dir,
        .closedir        = hostfs_vfs_closedir,
        .set_sound_event = disk_set_sound_event,
    };
    vxt_hostfs_set_vfs(hfs, &hostfs_vfs);
}

// ── setup_default_machine ───────────────────────────────────────────────
//
// Creates a standard PC/XT machine using the instantiate/configure pattern.
// This replaces the old hardcoded peripheral setup in retro_load_game().

static bool setup_default_machine(const struct retro_game_info *info) {
    // ── BIOS ROM ────────────────────────────────────────────────────
    if (!instantiate("rom", "bios"))
        return false;
    configure("bios", "name", "BIOS");
    configure("bios", "base", "0xFE000");

    // Set BIOS data via typed API (binary data can't go through string config).
    vxt_rom_t *bios = (vxt_rom_t *)vxt_peripheral_find_by_name("bios");
    if (bios)
        vxt_rom_set_data(bios, vxtbios_bin_data, vxtbios_bin_size);

    // ── Disk extension ROM ──────────────────────────────────────────
    if (!instantiate("rom", "vxtx"))
        return false;
    configure("vxtx", "name", "Disk Extension (VXTX)");
    configure("vxtx", "base", "0xFD800");
    vxt_rom_t *vxtx = (vxt_rom_t *)vxt_peripheral_find_by_name("vxtx");
    if (vxtx)
        vxt_rom_set_data(vxtx, vxtx_bin_data, vxtx_bin_size);

    // ── Chipset (PIC, PIT, DMA, PPI) ────────────────────────────────
    if (!instantiate("chipset", "chipset"))
        return false;
    configure("chipset", "set_audio_frequency", STR(AUDIO_FREQUENCY));

    // ── Disk controller ─────────────────────────────────────────────
    if (!instantiate("disk", "disk"))
        return false;

    vxt_disk_t *disk = (vxt_disk_t *)vxt_peripheral_find_by_name("disk");
    wire_disk_file_api(disk);

    bool have_content = (info && info->path && info->path[0] != '\0');
#ifndef NO_DEFAULT_DISK
    bool mounted_img = false;
#endif

    if (have_content && str_ends_with(info->path, ".img")) {
        configure("disk", "auto", info->path);
#ifndef NO_DEFAULT_DISK
        mounted_img = true;
#endif

        // Add to disk image list for disk control interface.
        utils_strlcpy(disk_image_paths[0], info->path, PATH_MAX_LEN);
        num_disk_images = 1;

        // Set boot drive from the mount the disk module auto-detected.
        if (disk) {
            bool is_floppy = vxt_disk_mount(disk, 0, NULL);
            bool is_hd     = vxt_disk_mount(disk, 0x80, NULL);
            if (is_floppy || is_hd) {
                configure("disk", "boot", is_floppy ? "0" : "0x80");
                LOG_INFO("Mounted %s as drive %s (%lld bytes)\n",
                         info->path, is_floppy ? "A:" : "C:",
                         (long long)disk->drives[is_floppy ? 0 : 0x80].size);
            }
        }
    }

    // If no disk image was mounted, use the default FreeDOS image.
#ifndef NO_DEFAULT_DISK
    if (!mounted_img) {
        char default_path[PATH_MAX_LEN];
        if (write_default_disk_image(default_path, sizeof(default_path), opt_reset_disk)) {
            configure("disk", "auto", default_path);
            configure("disk", "boot", "0x80");
            LOG_INFO("Mounted default FreeDOS disk image.\n");
        }
    }
#endif

    // Apply boot priority from options.
    if (opt_boot_hd)
        configure("disk", "boot", "0x80");

    // ── Video adapter ────────────────────────────────────────────────
    if (opt_video == VIDEO_EGA) {
        if (!instantiate("ega", "ega"))
            return false;

        if (!instantiate("rom", "egabios"))
            return false;
        configure("egabios", "name", "EGA BIOS");
        configure("egabios", "base", "0xC0000");
        vxt_rom_t *ega_bios = (vxt_rom_t *)vxt_peripheral_find_by_name("egabios");
        if (ega_bios)
            vxt_rom_set_data(ega_bios, egabios_rom_data, egabios_rom_size);
    } else if (opt_video == VIDEO_HGC) {
        if (!instantiate("hgc", "hgc"))
            return false;
    } else {
        if (!instantiate("cga", "cga"))
            return false;
    }

    // ── UART instances ──────────────────────────────────────────────
    // UARTs must be registered BEFORE their consumers (mouse) so
    // that consumers can discover them by class+address during install().
    if (!instantiate("uart", "uart"))
        return false;

    // ── Serial mouse (COM1) ─────────────────────────────────────────
    if (opt_enable_serial_mouse) {
        if (!instantiate("mouse", "mouse"))
            return false;
    }

    // ── Gameport joystick(s) ────────────────────────────────────────
    if (opt_enable_joystick) {
        if (!instantiate("joystick", "joystick"))
            return false;
    }

    // ── HostFS (host filesystem, direct I/O) ────────────────────────
    // Uses ports 0xB4-0xB5 with a shared mailbox protocol.
    if (opt_enable_hostfs && vfs_iface) {
        if (!instantiate("hostfs", "hostfs"))
            return false;

        vxt_hostfs_t *hfs = (vxt_hostfs_t *)vxt_peripheral_find_by_name("hostfs");
        wire_hostfs_vfs(hfs);

        if (hostfs_root_path[0] != '\0')
            configure("hostfs", "root", hostfs_root_path);
        if (hostfs_launch_path[0] != '\0')
            configure("hostfs", "launch", hostfs_launch_path);
    }

    // ── EMS (expanded memory) ───────────────────────────────────────
    if (opt_enable_ems)
        if (!instantiate("ems", "ems"))
            return false;

    // ── RTC (real-time clock) ───────────────────────────────────────
#ifndef NO_RTC
    if (opt_enable_rtc && time != NULL) {
        if (!instantiate("rtc", "rtc"))
            return false;
        LOG_INFO("RTC enabled (time() resolved)\n");
    } else if (opt_enable_rtc) {
        LOG_WARN("RTC requested but time() not available; skipping.\n");
    }
#endif

    return true;
}

// ── setup_machine_from_ini ──────────────────────────────────────────────
//
// Loads an INI configuration file, iterates sections, instantiates modules,
// and configures them with key-value pairs from the INI.

static bool setup_machine_from_ini(const char *ini_path) {
    if (!vfs_iface || !ini_path)
        return false;

    // Load INI file via VFS.
    struct retro_vfs_file_handle *fh =
        vfs_iface->open(ini_path, RETRO_VFS_FILE_ACCESS_READ, 0);
    if (!fh) {
        LOG_ERROR("Could not open INI file: %s\n", ini_path);
        return false;
    }

    int64_t file_size = vfs_iface->size(fh);
    if (file_size <= 0 || file_size > INI_MAX_SIZE) {
        LOG_ERROR("Invalid INI file size (%lld): %s\n",
                  (long long)file_size, ini_path);
        vfs_iface->close(fh);
        return false;
    }

    // Read INI into a static buffer.
    static char ini_buf[INI_MAX_SIZE + 1];
    int64_t nread = vfs_iface->read(fh, ini_buf, (uint64_t)file_size);
    vfs_iface->close(fh);

    if (nread != file_size) {
        LOG_ERROR("Failed to read INI file: %s\n", ini_path);
        return false;
    }
    ini_buf[file_size] = '\0';

    // Parse INI.
    static ini_config_t config;
    ini_parse(ini_buf, (size_t)file_size, &config);

    // Check version.
    const char *version = ini_find_value(&config, "virtualxt", "version");
    if (!version) {
        LOG_ERROR("INI missing [virtualxt] version key\n");
        return false;
    }
    // We don't enforce strict version matching for now, just log it.
    LOG_INFO("INI config version: %s\n", version);

    // Two-pass: first instantiate all modules and wire up any runtime APIs
    // (disk file I/O, hostfs VFS) that the configure() phase depends on.
    // Then apply all configure() key/value pairs.
    for (int s = 0; s < config.section_count; s++) {
        const ini_section_t *sec = &config.sections[s];

        // Skip the [virtualxt] metadata section.
        if (utils_strcmp(sec->name, "virtualxt") == 0)
            continue;

        // Look for "module" key to know what to instantiate.
        const char *mod_name = ini_find_value(&config, sec->name, "module");
        if (!mod_name)
            continue;

        if (!instantiate(mod_name, sec->name)) {
            LOG_ERROR("Failed to instantiate module '%s' as '%s'\n",
                      mod_name, sec->name);
            return false;
        }

        // Wire up runtime APIs the configure() pass will need.
        if (utils_strcmp(mod_name, "disk") == 0) {
            wire_disk_file_api(
                (vxt_disk_t *)vxt_peripheral_find_by_name(sec->name));
        } else if (utils_strcmp(mod_name, "hostfs") == 0 && vfs_iface) {
            wire_hostfs_vfs(
                (vxt_hostfs_t *)vxt_peripheral_find_by_name(sec->name));
        }
    }

    // Pass 2: apply all configure() key/value pairs.
    for (int s = 0; s < config.section_count; s++) {
        const ini_section_t *sec = &config.sections[s];

        if (utils_strcmp(sec->name, "virtualxt") == 0)
            continue;

        for (int p = 0; p < sec->pair_count; p++) {
            if (utils_strcmp(sec->pairs[p].key, "module") == 0)
                continue;
            if (!configure(sec->name, sec->pairs[p].key, sec->pairs[p].value)) {
                LOG_WARN("Config ignored: [%s] %s=%s\n",
                         sec->name, sec->pairs[p].key, sec->pairs[p].value);
            }
        }
    }

    configure("chipset", "set_audio_frequency", STR(AUDIO_FREQUENCY));

    LOG_INFO("Machine configured from INI: %s\n", ini_path);
    return true;
}

// ── Helper: show on-screen message ──────────────────────────────────────

static void show_message(const char *msg, unsigned duration_seconds) {
    struct retro_message rmsg;
    rmsg.msg    = msg;
    rmsg.frames = duration_seconds * TARGET_FPS;
    env_cb(RETRO_ENVIRONMENT_SET_MESSAGE, &rmsg);
}

// ── Helper: string ends with suffix ─────────────────────────────────────

static bool str_ends_with(const char *str, const char *suffix) {
    size_t slen = utils_strlen(str);
    size_t flen = utils_strlen(suffix);
    if (flen > slen) return false;
    // Case-insensitive comparison for file extensions.
    const char *tail = str + slen - flen;
    for (size_t i = 0; i < flen; i++) {
        char a = tail[i];
        char b = suffix[i];
        if (a >= 'A' && a <= 'Z') a += ('a' - 'A');
        if (b >= 'A' && b <= 'Z') b += ('a' - 'A');
        if (a != b) return false;
    }
    return true;
}

// ── CGA modeset callback ────────────────────────────────────────────────

// Effective output height accounting for the CRT filter's 2x vertical
// upscale.
static unsigned effective_out_height(void) {
    return opt_crt ? crt_filter_output_height(fb_height) : fb_height;
}

// Last geometry advertised to the libretro host. Used to suppress
// redundant SET_GEOMETRY calls -- both CGA (port 0x3D8 writes) and EGA
// (CRTC register writes) invoke the modeset callback many times during
// BIOS POST and normal operation, often without changing dimensions.
// Spamming SET_GEOMETRY confuses some hosts and wastes cycles.
static unsigned last_geom_width  = 0;
static unsigned last_geom_height = 0;

static void advertise_geometry(void) {
    if (!env_cb) return;
    unsigned out_w = fb_width;
    unsigned out_h = effective_out_height();
    if (out_w == last_geom_width && out_h == last_geom_height)
        return;
    last_geom_width  = out_w;
    last_geom_height = out_h;

    struct retro_game_geometry geom;
    geom.base_width   = out_w;
    geom.base_height  = out_h;
    geom.max_width    = FB_MAX_WIDTH;
    geom.max_height   = FB_MAX_HEIGHT;
    geom.aspect_ratio = 4.0f / 3.0f;
    env_cb(RETRO_ENVIRONMENT_SET_GEOMETRY, &geom);
}

static void video_modeset(unsigned int width, unsigned int height) {
    // CGA and EGA invoke this on every mode-control / CRTC write, which
    // happens repeatedly during BIOS POST even when dimensions don't
    // actually change. Filter out no-ops to avoid SET_GEOMETRY spam.
    if (width == fb_width && height == fb_height)
        return;

    fb_width  = width;
    fb_height = height;
#ifdef DEBUG_SERVER
    if (debug_server)
        vxt_debug_server_set_framebuffer(debug_server, framebuffer, width, height);
#endif

    // Resolution changed: the stored previous frame is the wrong size
    // for the persistence blend, so drop it.
    crt_filter_reset();

    advertise_geometry();
}

// ── Frame time callback (called by frontend each frame) ─────────────────

static void frame_time_callback(retro_usec_t usec) {
    delta_time_us = (int64_t)usec;
}

// ── Core options ────────────────────────────────────────────────────────

static struct retro_variable core_options[] = {
    { "virtualxt_boot_priority",  "Boot priority; FD|HD" },
    { "virtualxt_reset_default_disk", "Reset default disk; enabled|disabled" },
    { "virtualxt_cpu_turbo",      "CPU Turbo (10MHz); disabled|enabled" },
    { "virtualxt_cpu_type",       "CPU type; Intel 8088|NEC V20" },
    { "virtualxt_video",          "Video adapter; CGA|EGA|HGC" },
    { "virtualxt_crt_filter",     "CRT filter; enabled|disabled" },
    { "virtualxt_pc_noise",           "PC noise; enabled|disabled" },
    { "virtualxt_noise_volume",       "PC noise volume; 100%|75%|50%|25%" },
    { "virtualxt_hostfs",         "Host filesystem; enabled|disabled" },
    { "virtualxt_ems",            "EMS memory; enabled|disabled" },
    { "virtualxt_joystick",       "Joystick; enabled|disabled" },
    { "virtualxt_serial_mouse",   "Serial mouse; enabled|disabled" },
    { "virtualxt_show_game_focus",    "Show game focus message; enabled|disabled" },
#ifndef NO_RTC
    { "virtualxt_rtc",                "RTC; enabled|disabled" },
#endif
    { NULL, NULL }
};

typedef enum {
    OPTION_APPLY_LOAD,
    OPTION_APPLY_RUNTIME,
} option_apply_phase_t;

static void apply_option_effects(option_apply_phase_t phase) {
    static bool applied_crt = false;

    if (phase != OPTION_APPLY_LOAD)
        vxt_machine_set_frequency(opt_cpu_freq);

    if (opt_crt != applied_crt) {
        applied_crt = opt_crt;
        // Drop stale persistence and any cached LUTs built for the
        // previous output dimensions.
        crt_filter_reset();
    }
    audio_mixer_set_enabled(opt_pc_noise);
    audio_mixer_set_volume(opt_noise_volume);
    advertise_geometry();
}

// Fetch a core option value, or NULL if unset/unavailable.
static const char *get_option(const char *key) {
    struct retro_variable var = { key, NULL };
    if (env_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var))
        return var.value;
    return NULL;
}

static void refresh_option_values(void) {
    // Boolean options: "enabled" -> true, anything else -> false.
    static const struct { const char *key; bool *out; } bool_options[] = {
        { "virtualxt_crt_filter",       &opt_crt },
        { "virtualxt_hostfs",           &opt_enable_hostfs },
        { "virtualxt_ems",              &opt_enable_ems },
        { "virtualxt_joystick",         &opt_enable_joystick },
        { "virtualxt_serial_mouse",     &opt_enable_serial_mouse },
        { "virtualxt_reset_default_disk", &opt_reset_disk },
        { "virtualxt_show_game_focus",  &opt_show_game_focus },
#ifndef NO_RTC
        { "virtualxt_rtc",              &opt_enable_rtc },
#endif
        { "virtualxt_pc_noise",         &opt_pc_noise },
    };
    for (unsigned i = 0; i < sizeof(bool_options) / sizeof(bool_options[0]); i++) {
        const char *v = get_option(bool_options[i].key);
        if (v)
            *bool_options[i].out = (utils_strcmp(v, "enabled") == 0);
    }

    // Boot priority.
    const char *v = get_option("virtualxt_boot_priority");
    if (v)
        opt_boot_hd = (utils_strcmp(v, "HD") == 0);

    // CPU turbo.
    v = get_option("virtualxt_cpu_turbo");
    if (v)
        opt_cpu_freq = (utils_strcmp(v, "disabled") == 0)
            ? CPU_FREQ_477 : CPU_FREQ_10M;

    // CPU type (default: 8088).
    v = get_option("virtualxt_cpu_type");
    opt_cpu_type = (v && utils_strcmp(v, "Intel 8088") != 0)
        ? VXT_CPU_V20 : VXT_CPU_8088;

    // Video adapter (can only be changed on next load, not at runtime).
    v = get_option("virtualxt_video");
    if (v) {
        if (utils_strcmp(v, "EGA") == 0)
            opt_video = VIDEO_EGA;
        else if (utils_strcmp(v, "HGC") == 0)
            opt_video = VIDEO_HGC;
        else
            opt_video = VIDEO_CGA;
    }

    // PC noise volume.
    v = get_option("virtualxt_noise_volume");
    if (v) {
        if (utils_strcmp(v, "25%") == 0)
            opt_noise_volume = 25;
        else if (utils_strcmp(v, "50%") == 0)
            opt_noise_volume = 50;
        else if (utils_strcmp(v, "75%") == 0)
            opt_noise_volume = 75;
        else
            opt_noise_volume = 100;
    }
}

// ── Keyboard mapping (RETROK_* -> XT scan code set 1) ───────────────────
//
// When the user Alt-Tabs out of RetroArch, the OS steals focus before the
// key-up event is delivered.  The BIOS keyboard flags (0x40:0x17) then
// keep the modifier bit set, which corrupts all subsequent keyboard input
// (e.g. ALT held → letters produce ASCII 0x00 instead of their character).
//
// Modifier rows are tracked and polled via input_state_cb at the start of
// each frame.  If the frontend reports a modifier as released that we
// still think is pressed, we inject the corresponding break code.

typedef struct {
    unsigned retrok;     // Libretro keycode (RETROK_*).
    uint8_t  xt_make;    // XT scan code set 1 make code.
    bool     modifier;   // Tracked for stuck-key release on focus loss.
    bool     pressed;    // Currently held? (modifiers only)
} keymap_entry_t;

static keymap_entry_t keymap[] = {
    { RETROK_ESCAPE,       0x01, false, false },
    { RETROK_1,            0x02, false, false },
    { RETROK_2,            0x03, false, false },
    { RETROK_3,            0x04, false, false },
    { RETROK_4,            0x05, false, false },
    { RETROK_5,            0x06, false, false },
    { RETROK_6,            0x07, false, false },
    { RETROK_7,            0x08, false, false },
    { RETROK_8,            0x09, false, false },
    { RETROK_9,            0x0A, false, false },
    { RETROK_0,            0x0B, false, false },
    { RETROK_MINUS,        0x0C, false, false },
    { RETROK_EQUALS,       0x0D, false, false },
    { RETROK_BACKSPACE,    0x0E, false, false },
    { RETROK_TAB,          0x0F, false, false },
    { RETROK_q,            0x10, false, false },
    { RETROK_w,            0x11, false, false },
    { RETROK_e,            0x12, false, false },
    { RETROK_r,            0x13, false, false },
    { RETROK_t,            0x14, false, false },
    { RETROK_y,            0x15, false, false },
    { RETROK_u,            0x16, false, false },
    { RETROK_i,            0x17, false, false },
    { RETROK_o,            0x18, false, false },
    { RETROK_p,            0x19, false, false },
    { RETROK_LEFTBRACKET,  0x1A, false, false },
    { RETROK_RIGHTBRACKET, 0x1B, false, false },
    { RETROK_RETURN,       0x1C, false, false },
    { RETROK_LCTRL,        0x1D, true,  false },
    { RETROK_RCTRL,        0x1D, true,  false },
    { RETROK_a,            0x1E, false, false },
    { RETROK_s,            0x1F, false, false },
    { RETROK_d,            0x20, false, false },
    { RETROK_f,            0x21, false, false },
    { RETROK_g,            0x22, false, false },
    { RETROK_h,            0x23, false, false },
    { RETROK_j,            0x24, false, false },
    { RETROK_k,            0x25, false, false },
    { RETROK_l,            0x26, false, false },
    { RETROK_SEMICOLON,    0x27, false, false },
    { RETROK_QUOTE,        0x28, false, false },
    { RETROK_BACKQUOTE,    0x29, false, false },
    { RETROK_LSHIFT,       0x2A, true,  false },
    { RETROK_BACKSLASH,    0x2B, false, false },
    { RETROK_z,            0x2C, false, false },
    { RETROK_x,            0x2D, false, false },
    { RETROK_c,            0x2E, false, false },
    { RETROK_v,            0x2F, false, false },
    { RETROK_b,            0x30, false, false },
    { RETROK_n,            0x31, false, false },
    { RETROK_m,            0x32, false, false },
    { RETROK_COMMA,        0x33, false, false },
    { RETROK_PERIOD,       0x34, false, false },
    { RETROK_SLASH,        0x35, false, false },
    { RETROK_RSHIFT,       0x36, true,  false },
    { RETROK_PRINT,        0x37, false, false },
    { RETROK_LALT,         0x38, true,  false },
    { RETROK_RALT,         0x38, true,  false },
    { RETROK_SPACE,        0x39, false, false },
    { RETROK_CAPSLOCK,     0x3A, false, false },
    { RETROK_F1,           0x3B, false, false },
    { RETROK_F2,           0x3C, false, false },
    { RETROK_F3,           0x3D, false, false },
    { RETROK_F4,           0x3E, false, false },
    { RETROK_F5,           0x3F, false, false },
    { RETROK_F6,           0x40, false, false },
    { RETROK_F7,           0x41, false, false },
    { RETROK_F8,           0x42, false, false },
    { RETROK_F9,           0x43, false, false },
    { RETROK_F10,          0x44, false, false },
    { RETROK_NUMLOCK,      0x45, false, false },
    { RETROK_SCROLLOCK,    0x46, false, false },
    { RETROK_KP7,          0x47, false, false },
    { RETROK_HOME,         0x47, false, false },
    { RETROK_KP8,          0x48, false, false },
    { RETROK_UP,           0x48, false, false },
    { RETROK_KP9,          0x49, false, false },
    { RETROK_PAGEUP,       0x49, false, false },
    { RETROK_KP_MINUS,     0x4A, false, false },
    { RETROK_KP4,          0x4B, false, false },
    { RETROK_LEFT,         0x4B, false, false },
    { RETROK_KP5,          0x4C, false, false },
    { RETROK_KP6,          0x4D, false, false },
    { RETROK_RIGHT,        0x4D, false, false },
    { RETROK_KP_PLUS,      0x4E, false, false },
    { RETROK_KP1,          0x4F, false, false },
    { RETROK_END,          0x4F, false, false },
    { RETROK_KP2,          0x50, false, false },
    { RETROK_DOWN,         0x50, false, false },
    { RETROK_KP3,          0x51, false, false },
    { RETROK_PAGEDOWN,     0x51, false, false },
    { RETROK_KP0,          0x52, false, false },
    { RETROK_INSERT,       0x52, false, false },
    { RETROK_KP_PERIOD,    0x53, false, false },
    { RETROK_DELETE,       0x53, false, false },
};

#define KEYMAP_COUNT (sizeof(keymap) / sizeof(keymap[0]))

static void release_stuck_modifiers(void) {
    if (!input_state_cb || !ppi) return;

    for (unsigned i = 0; i < KEYMAP_COUNT; i++) {
        if (!keymap[i].modifier || !keymap[i].pressed)
            continue;

        int state = input_state_cb(0, RETRO_DEVICE_KEYBOARD, 0,
                                   keymap[i].retrok);
        if (!state) {
            // Frontend says key is up, but we never got the release event.
            vxt_ppi_push_event(ppi, keymap[i].xt_make | XT_BREAK_BIT);
            keymap[i].pressed = false;
        }
    }
}

#ifdef DEBUG_SERVER
static bool handle_debug_hotkey(bool down, unsigned keycode) {
    if (keycode != RETROK_F12)
        return false;

    if (!debug_server)
        return false;

    if (down) {
        bool halted = vxt_debug_server_toggle_pause(debug_server);
        show_message(halted ? "Debug CPU paused" : "Debug CPU resumed", 2);
        LOG_INFO("Debug CPU %s via F12\n", halted ? "paused" : "resumed");
    }

    return true;
}
#endif

// ── Keyboard callback ───────────────────────────────────────────────────

static void RETRO_CALLCONV keyboard_callback(bool down, unsigned keycode,
                                              uint32_t character, uint16_t key_modifiers) {
    (void)character;
    (void)key_modifiers;

    uint8_t xt_key = 0;
    for (unsigned i = 0; i < KEYMAP_COUNT; i++) {
        if (keymap[i].retrok == keycode) {
            if (keymap[i].modifier)
                keymap[i].pressed = down;
            xt_key = keymap[i].xt_make;
            break;
        }
    }

#ifdef DEBUG_SERVER
    if (handle_debug_hotkey(down, keycode))
        return;
#endif

    if (xt_key != 0) {
        if (!down)
            xt_key |= XT_BREAK_BIT;
        vxt_ppi_push_event(ppi, xt_key);
    }
}

// ── Disk file API (wraps libretro VFS) ───────────────────────────────────

static void *disk_file_open(const char *path, unsigned mode) {
    if (!vfs_iface) return NULL;
    return vfs_iface->open(path, mode,
        RETRO_VFS_FILE_ACCESS_HINT_FREQUENT_ACCESS);
}

static int disk_file_read(void *fp, void *buf, int size) {
    if (!vfs_iface) return 0;
    return (int)vfs_iface->read((struct retro_vfs_file_handle *)fp, buf,
                                (uint64_t)size);
}

static int disk_file_write(void *fp, const void *buf, int size) {
    if (!vfs_iface) return 0;
    return (int)vfs_iface->write((struct retro_vfs_file_handle *)fp, buf,
                                 (uint64_t)size);
}

static int disk_file_seek(void *fp, int64_t offset, int whence) {
    if (!vfs_iface) return -1;
    // Libretro VFS seek returns the new position, -1 on error.
    // The disk module expects POSIX-style: 0 on success, -1 on error.
    return (vfs_iface->seek((struct retro_vfs_file_handle *)fp,
                            offset, whence) < 0) ? -1 : 0;
}

static int64_t disk_file_tell(void *fp) {
    if (!vfs_iface) return -1;
    return (int64_t)vfs_iface->tell((struct retro_vfs_file_handle *)fp);
}

static void disk_file_close(void *fp) {
    if (vfs_iface && fp)
        vfs_iface->close((struct retro_vfs_file_handle *)fp);
}

static int64_t disk_file_size(void *fp) {
    if (!vfs_iface) return -1;
    return (int64_t)vfs_iface->size((struct retro_vfs_file_handle *)fp);
}

static void disk_file_flush(void *fp) {
    if (vfs_iface && fp)
        vfs_iface->flush((struct retro_vfs_file_handle *)fp);
}

static void disk_set_sound_event(int event, int param) {
    audio_mixer_event(event, param);
}

// ── HostFS VFS wrappers (wraps libretro VFS v3 for freestanding HostFS module) ──

static void *hostfs_vfs_open(const char *path, unsigned mode, unsigned hints) {
    if (!vfs_iface) return NULL;
    return vfs_iface->open(path, mode, hints);
}

static void hostfs_vfs_close(void *fh) {
    if (vfs_iface && fh)
        vfs_iface->close((struct retro_vfs_file_handle *)fh);
}

static int64_t hostfs_vfs_read(void *fh, void *buf, uint64_t len) {
    if (!vfs_iface) return -1;
    return vfs_iface->read((struct retro_vfs_file_handle *)fh, buf, len);
}

static int64_t hostfs_vfs_write(void *fh, const void *buf, uint64_t len) {
    if (!vfs_iface) return -1;
    return vfs_iface->write((struct retro_vfs_file_handle *)fh, buf, len);
}

static int64_t hostfs_vfs_seek(void *fh, int64_t offset, int whence) {
    if (!vfs_iface) return -1;
    return vfs_iface->seek((struct retro_vfs_file_handle *)fh, offset, whence);
}

static int64_t hostfs_vfs_size(void *fh) {
    if (!vfs_iface) return -1;
    return vfs_iface->size((struct retro_vfs_file_handle *)fh);
}

static int hostfs_vfs_remove(const char *path) {
    if (!vfs_iface || !vfs_iface->remove) return -1;
    return vfs_iface->remove(path);
}

static int hostfs_vfs_rename(const char *old_path, const char *new_path) {
    if (!vfs_iface || !vfs_iface->rename) return -1;
    return vfs_iface->rename(old_path, new_path);
}

static int hostfs_vfs_stat(const char *path, int32_t *size) {
    if (!vfs_iface || !vfs_iface->stat) return 0;
    return vfs_iface->stat(path, size);
}

static int hostfs_vfs_mkdir(const char *dir) {
    if (!vfs_iface || !vfs_iface->mkdir) return -1;
    return vfs_iface->mkdir(dir);
}

static void *hostfs_vfs_opendir(const char *dir, bool include_hidden) {
    if (!vfs_iface || !vfs_iface->opendir) return NULL;
    return vfs_iface->opendir(dir, include_hidden);
}

static bool hostfs_vfs_readdir(void *dirh) {
    if (!vfs_iface || !vfs_iface->readdir) return false;
    return vfs_iface->readdir((struct retro_vfs_dir_handle *)dirh);
}

static const char *hostfs_vfs_dirent_get_name(void *dirh) {
    if (!vfs_iface || !vfs_iface->dirent_get_name) return NULL;
    return vfs_iface->dirent_get_name((struct retro_vfs_dir_handle *)dirh);
}

static bool hostfs_vfs_dirent_is_dir(void *dirh) {
    if (!vfs_iface || !vfs_iface->dirent_is_dir) return false;
    return vfs_iface->dirent_is_dir((struct retro_vfs_dir_handle *)dirh);
}

static int hostfs_vfs_closedir(void *dirh) {
    if (!vfs_iface || !vfs_iface->closedir) return -1;
    return vfs_iface->closedir((struct retro_vfs_dir_handle *)dirh);
}

// ── Disk control interface (floppy swapping) ─────────────────────────────

static bool RETRO_CALLCONV dc_set_eject_state(bool ejected) {
    if (ejected) {
        // Eject: unmount floppy drive 0.
        configure("disk", "umount", "0");
        disk_ejected = true;
    } else {
        // Insert: mount the disk image at the current index.
        if (disk_image_index < num_disk_images &&
            disk_image_paths[disk_image_index][0] != '\0') {
            configure("disk", "A", disk_image_paths[disk_image_index]);
            LOG_INFO("Inserted disk: %s\n",
                     disk_image_paths[disk_image_index]);
        }
        disk_ejected = false;
    }
    return true;
}

static bool RETRO_CALLCONV dc_get_eject_state(void) {
    return disk_ejected;
}

static unsigned RETRO_CALLCONV dc_get_image_index(void) {
    return disk_image_index;
}

static bool RETRO_CALLCONV dc_set_image_index(unsigned index) {
    if (index >= num_disk_images && index != 0)
        return false;
    disk_image_index = index;
    return true;
}

static unsigned RETRO_CALLCONV dc_get_num_images(void) {
    return num_disk_images;
}

static bool RETRO_CALLCONV dc_replace_image_index(unsigned index,
    const struct retro_game_info *info)
{
    if (index >= num_disk_images)
        return false;

    if (!info) {
        // Remove this slot by shifting remaining entries.
        for (unsigned i = index; i + 1 < num_disk_images; i++)
            utils_memcpy(disk_image_paths[i], disk_image_paths[i + 1], PATH_MAX_LEN);
        num_disk_images--;
        if (disk_image_index >= num_disk_images && num_disk_images > 0)
            disk_image_index = num_disk_images - 1;
        return true;
    }

    if (info->path) {
        utils_strlcpy(disk_image_paths[index], info->path, PATH_MAX_LEN);
    } else {
        disk_image_paths[index][0] = '\0';
    }
    return true;
}

static bool RETRO_CALLCONV dc_add_image_index(void) {
    if (num_disk_images >= MAX_DISK_IMAGES)
        return false;
    disk_image_paths[num_disk_images][0] = '\0';
    num_disk_images++;
    return true;
}

// ── Default disk image management ───────────────────────────────────────

#ifndef NO_DEFAULT_DISK
static bool write_default_disk_image(char *out_path, size_t out_size, bool reset) {
    if (!save_directory || !vfs_iface)
        return false;

    utils_strlcpy(out_path, save_directory, out_size);
    utils_strlcat(out_path, "/virtualxt_default.img", out_size);

    // Check if the file already exists.
    struct retro_vfs_file_handle *fh =
        vfs_iface->open(out_path, RETRO_VFS_FILE_ACCESS_READ, 0);
    if (fh) {
        vfs_iface->close(fh);
        if (!reset) {
            // File exists and reset not requested; keep it.
            return true;
        }
        LOG_INFO("Reset default disk option enabled, rewriting image.\n");
    }

    // Write the embedded FreeDOS disk image.
    fh = vfs_iface->open(out_path, RETRO_VFS_FILE_ACCESS_WRITE, 0);
    if (!fh) {
        LOG_ERROR("Failed to create default disk image at: %s\n", out_path);
        return false;
    }

    int64_t written = vfs_iface->write(fh, freedos_hd_img_data, freedos_hd_img_size);
    vfs_iface->close(fh);

    if (written != (int64_t)freedos_hd_img_size) {
        LOG_ERROR("Failed to write default disk image (%d of %u bytes)\n",
                  (int)written, freedos_hd_img_size);
        return false;
    }

    LOG_INFO("Wrote default disk image to: %s\n", out_path);
    return true;
}
#endif

// ── Required libretro exports ───────────────────────────────────────────

void retro_init(void) {
    // Nothing to initialise yet.
}

void retro_deinit(void) {
    // Nothing to tear down yet.
}

unsigned retro_api_version(void) {
    return RETRO_API_VERSION;
}

void retro_get_system_info(struct retro_system_info *info) {
    utils_memset(info, 0, sizeof(*info));
    info->library_name     = "VirtualXT";
    info->library_version  = VXT_VERSION;
    info->valid_extensions = "img|ini|exe|com";
    info->need_fullpath    = true;
    info->block_extract    = true;
}

void retro_get_system_av_info(struct retro_system_av_info *info) {
    info->geometry.base_width   = fb_width;
    info->geometry.base_height  = effective_out_height();
    info->geometry.max_width    = FB_MAX_WIDTH;
    info->geometry.max_height   = FB_MAX_HEIGHT;
    info->geometry.aspect_ratio = 4.0f / 3.0f;
    info->timing.fps            = 60.0;
    info->timing.sample_rate    = (double)AUDIO_FREQUENCY;

    // Seed the geometry-dedup cache with what we're advertising here, so
    // subsequent advertise_geometry() calls correctly detect no-op vs real
    // change from this initial baseline.
    last_geom_width  = info->geometry.base_width;
    last_geom_height = info->geometry.base_height;
}

// ── Callback setters ────────────────────────────────────────────────────

void retro_set_environment(retro_environment_t cb) {
    env_cb = cb;

    // We can run without content (no game file required).
    bool no_game = true;
    cb(RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME, &no_game);

    // Get logging interface.
    struct retro_log_callback log_iface;
    if (cb(RETRO_ENVIRONMENT_GET_LOG_INTERFACE, &log_iface))
        log_cb = log_iface.log;

    // Register core options.
    cb(RETRO_ENVIRONMENT_SET_VARIABLES, core_options);

    // Read initial option values.
    refresh_option_values();
    apply_option_effects(OPTION_APPLY_LOAD);
}

void retro_set_video_refresh(retro_video_refresh_t cb) {
    video_cb = cb;
}

void retro_set_audio_sample(retro_audio_sample_t cb) {
    (void)cb;
}

void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) {
    audio_batch_cb = cb;
}

void retro_set_input_poll(retro_input_poll_t cb) {
    input_poll_cb = cb;
}

void retro_set_input_state(retro_input_state_t cb) {
    input_state_cb = cb;
    vxt_set_input_state_callback((vxt_input_state_fn)cb);
}

void retro_set_controller_port_device(unsigned port, unsigned device) {
    (void)port;
    (void)device;
}

// ── Game lifecycle ──────────────────────────────────────────────────────

// Fetch host-side interfaces (VFS, LED, save dir) and wire up the global
// file-loader and log function the freestanding modules use.
static void setup_host_interfaces(void) {
    struct retro_vfs_interface_info vfs_info;
    vfs_info.required_interface_version = 3;
    vfs_info.iface = NULL;
    env_cb(RETRO_ENVIRONMENT_GET_VFS_INTERFACE, &vfs_info);
    vfs_iface = vfs_info.iface;

    struct retro_led_interface led_iface;
    if (env_cb(RETRO_ENVIRONMENT_GET_LED_INTERFACE, &led_iface))
        led_set_state = led_iface.set_led_state;
    else
        led_set_state = NULL;

    // Get save directory for default disk image.
    save_directory = NULL;
    env_cb(RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY, &save_directory);

    vxt_file_loader_t file_loader = {
        .load    = vfs_file_load,
        .release = vfs_file_release,
        .userdata = NULL,
    };
    vxt_set_file_loader(&file_loader);
    vxt_set_log_func(vxt_log_adapter);
}

static void register_disk_control(void) {
    struct retro_disk_control_callback dccb;
    dccb.set_eject_state    = dc_set_eject_state;
    dccb.get_eject_state    = dc_get_eject_state;
    dccb.get_image_index    = dc_get_image_index;
    dccb.set_image_index    = dc_set_image_index;
    dccb.get_num_images     = dc_get_num_images;
    dccb.replace_image_index = dc_replace_image_index;
    dccb.add_image_index    = dc_add_image_index;
    env_cb(RETRO_ENVIRONMENT_SET_DISK_CONTROL_INTERFACE, &dccb);
}

// Select and run the machine setup for the given content: INI file,
// EXE/COM via HostFS auto-launch, or a disk image / default machine.
static bool setup_content(const struct retro_game_info *info) {
    bool have_content = (info && info->path && info->path[0] != '\0');

    if (have_content && str_ends_with(info->path, ".ini")) {
        if (!setup_machine_from_ini(info->path)) {
            LOG_ERROR("Failed to configure machine from INI\n");
            return false;
        }
        return true;
    }

    if (have_content &&
        (str_ends_with(info->path, ".exe") || str_ends_with(info->path, ".com"))) {
        if (!opt_enable_hostfs) {
            LOG_WARN("EXE/COM content requires HostFS to be enabled.\n");
            show_message("Enable 'Host filesystem' in core options to launch EXE/COM files.", 5);
            // Boot the default machine without the executable.
            return setup_default_machine(NULL);
        }

        // Derive root directory from content path (parent directory).
        utils_strlcpy(hostfs_launch_path, info->path, sizeof(hostfs_launch_path));

        // Find last path separator and extract parent directory.
        const char *p = info->path;
        int last_sep = -1;
        for (int i = 0; p[i]; i++) {
            if (p[i] == '/' || p[i] == '\\')
                last_sep = i;
        }
        if (last_sep >= 0) {
            // Copy up to and including the separator.
            size_t len = (size_t)(last_sep + 1);
            if (len >= sizeof(hostfs_root_path))
                len = sizeof(hostfs_root_path) - 1;
            utils_memcpy(hostfs_root_path, info->path, len);
            hostfs_root_path[len] = '\0';
        } else {
            utils_strlcpy(hostfs_root_path, "./", sizeof(hostfs_root_path));
        }

        LOG_INFO("HostFS root: %s, launch: %s\n", hostfs_root_path, hostfs_launch_path);
        return setup_default_machine(NULL);
    }

    // .img file or no content — use default machine.
    return setup_default_machine(info);
}

bool retro_load_game(const struct retro_game_info *info) {
    // Re-read core options now that per-core overrides from retroarch.cfg
    // have been applied. The earlier read in retro_set_environment() only
    // sees library defaults on some hosts, so refresh the cached opt_* state
    // here before machine setup and apply only the load-safe effects.
    refresh_option_values();
    apply_option_effects(OPTION_APPLY_LOAD);

    // Request XRGB8888 pixel format.
    enum retro_pixel_format fmt = RETRO_PIXEL_FORMAT_XRGB8888;
    if (!env_cb(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &fmt))
        return false;

    // Register frame time callback.
    struct retro_frame_time_callback ftcb;
    ftcb.callback  = frame_time_callback;
    ftcb.reference = FRAME_TIME_REF;
    env_cb(RETRO_ENVIRONMENT_SET_FRAME_TIME_CALLBACK, &ftcb);

    setup_host_interfaces();
    register_disk_control();

    // ── Create the machine ──────────────────────────────────────────

    if (!vxt_machine_create())
        return false;

    // Set video configuration before machine setup so video adapters
    // can read it during their install() callback.
    vxt_video_config_t vcfg = {
        .frame_buffer = framebuffer,
        .modeset_callback = video_modeset,
    };
    vxt_set_video_config(&vcfg);

#ifdef DEBUG_SERVER
    debug_server = vxt_debug_server_create(VXT_DEBUG_PORT_DEFAULT);
    vxt_register_peripheral(&debug_server->base, NULL);
#endif

    num_disk_images = 0;
    disk_image_index = 0;
    disk_ejected = false;

    // ── Register libretro keyboard callback ──────────────────────────

    struct retro_keyboard_callback kbcb;
    kbcb.callback = keyboard_callback;
    env_cb(RETRO_ENVIRONMENT_SET_KEYBOARD_CALLBACK, &kbcb);

    if (!setup_content(info)) {
        vxt_machine_destroy();
        return false;
    }

    // ── Set CPU frequency and initialise the machine ────────────────

    vxt_machine_set_frequency(opt_cpu_freq);

    if (!vxt_machine_init(opt_cpu_type)) {
        vxt_machine_destroy();
        return false;
    }

    // Resolve frequently-accessed peripheral pointers.
    ppi = (vxt_ppi_t *)vxt_peripheral_find_class(VXT_CLASS_PPI);
#ifndef NO_RTC
    rtc_instance = (vxt_rtc_t *)vxt_peripheral_find_by_name("rtc");
#endif

    apply_safe_opts = true;

    // Initialize audio mixer.
    audio_mixer_init();
#ifndef NO_SAMPLES
    // All banks use the seek samples; the mixer falls back to the floppy
    // bank for HDD and HostFS events.
    audio_mixer_register_samples(SAMPLE_BANK_FLOPPY, seek_samples, num_seek_samples);
    audio_mixer_register_fan(fan_idle_data, fan_idle_size);
#endif
    audio_mixer_set_enabled(opt_pc_noise);
    audio_mixer_set_volume(opt_noise_volume);
    audio_mixer_reset();

    // Clear framebuffer to black.
    utils_memset(framebuffer, 0, sizeof(framebuffer));

#ifdef DEBUG_SERVER
    if (debug_server)
        vxt_debug_server_set_framebuffer(debug_server, framebuffer, fb_width, fb_height);
#endif

    machine_created = true;

    // Show startup hint.
    if (opt_show_game_focus)
        show_message("Enable \"Game Focus\" mode for keyboard input (Scroll Lock).", 5);

    vxt_peripheral_print_status(opt_cpu_type);
    return true;
}

bool retro_load_game_special(unsigned type, const struct retro_game_info *info,
                             size_t num_info) {
    (void)type;
    (void)info;
    (void)num_info;
    return false;
}

void retro_unload_game(void) {
    if (machine_created) {
        vxt_machine_destroy();
        machine_created = false;
    }
    apply_safe_opts = false;
    audio_mixer_shutdown();
    ppi = NULL;
#ifndef NO_RTC
    rtc_instance = NULL;
#endif
#ifdef DEBUG_SERVER
    debug_server = NULL;
#endif
}

// ── Frame execution ─────────────────────────────────────────────────────

void retro_run(void) {
    // Poll for runtime core option updates.
    //
    // Most options are loaded before machine setup in retro_load_game().
    // RetroArch can expose some saved overrides only once the first frame is
    // running, though, so we do a one-shot refresh here and apply only the
    // runtime-safe side effects. Load-time-only options such as boot drive
    // selection remain deferred to the next content load to avoid perturbing
    // POST or active machine configuration in flight.
    bool updated = false;
    if (apply_safe_opts) {
        refresh_option_values();
        apply_option_effects(OPTION_APPLY_RUNTIME);
        apply_safe_opts = false;
    }
    if (env_cb(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &updated) && updated) {
        refresh_option_values();
        apply_option_effects(OPTION_APPLY_RUNTIME);
    }

    if (input_poll_cb)
        input_poll_cb();

    // Release modifier keys that the frontend reports as up but we never
    // received a key-up callback for (happens on Alt-Tab focus loss).
    release_stuck_modifiers();

    if (machine_created) {
        // Push wall-clock time into the RTC once per frame.
#ifndef NO_RTC
        if (rtc_instance && time != NULL)
            vxt_rtc_set_time(rtc_instance, (int64_t)time(NULL));
#endif

        int64_t cpu_freq = (int64_t)vxt_machine_frequency();
        int64_t cycles   = delta_time_us * cpu_freq / 1000000;

        // Cap at cpu_freq/30 to prevent runaway when below 30 fps.
        int64_t cap = cpu_freq / 30;
        if (cycles > cap) {
            LOG_WARN("Can't keep up! Dropping cycles: %lld\n",
                     (long long)(cycles - cap));
            cycles = cap;
        }

        if (cycles > 0)
        {
            vxt_step_t step_result = {0};
#ifdef DEBUG_SERVER
            if (!vxt_debug_server_poll(debug_server, (unsigned)cycles))
                step_result = vxt_machine_step((unsigned)cycles);
#else
            step_result = vxt_machine_step((unsigned)cycles);
#endif
            if (step_result.undocumented && undoc_cooldown <= 0) {
                show_message("Undocumented opcodes! You might be running incompatible software.", 5);
                LOG_WARN("Undocumented instruction executed.\n");
                undoc_cooldown = 5 * TARGET_FPS; // 5 seconds at target fps.
            }
        }

        if (undoc_cooldown > 0)
            undoc_cooldown--;
    }

    // Push audio samples for this frame.
    if (audio_batch_cb) {
        int samples = AUDIO_SAMPLES_PER_FRAME;
        int16_t audio_buffer[AUDIO_SAMPLES_PER_FRAME * 2];

        // Generate PC speaker (mono duplicated to stereo).
        for (int i = 0; i < samples; i++) {
            int16_t spk = vxt_ppi_generate_sample(ppi);
            audio_buffer[i * 2]     = spk;
            audio_buffer[i * 2 + 1] = spk;
        }

        // Mix artificial sound effects (if enabled).
        if (opt_pc_noise)
            audio_mixer_process(audio_buffer, samples);

        audio_batch_cb(audio_buffer, (size_t)samples);
    }

    // Drive activity LED.
    if (led_set_state)
        led_set_state(0, audio_mixer_led_active() ? 1 : 0);

    if (video_cb) {
        const size_t pitch = (size_t)fb_width * sizeof(uint32_t);
        if (opt_crt) {
            unsigned out_height = crt_filter_output_height(fb_height);
            crt_filter_apply(framebuffer, fb_width, fb_height, framebuffer_post);
            video_cb(framebuffer_post, fb_width, out_height, pitch);
        } else {
            video_cb(framebuffer, fb_width, fb_height, pitch);
        }
    }
}

void retro_reset(void) {
    if (machine_created)
        vxt_machine_reset();
    audio_mixer_reset();
}

// ── Serialisation (not implemented) ─────────────────────────────────────

size_t retro_serialize_size(void) {
    return 0;
}

bool retro_serialize(void *data, size_t size) {
    (void)data;
    (void)size;
    return false;
}

bool retro_unserialize(const void *data, size_t size) {
    (void)data;
    (void)size;
    return false;
}

// ── Memory (not exposed) ────────────────────────────────────────────────

void *retro_get_memory_data(unsigned id) {
    (void)id;
    return NULL;
}

size_t retro_get_memory_size(unsigned id) {
    (void)id;
    return 0;
}

// ── Cheats (not supported) ──────────────────────────────────────────────

void retro_cheat_reset(void) {
}

void retro_cheat_set(unsigned index, bool enabled, const char *code) {
    (void)index;
    (void)enabled;
    (void)code;
}

// ── Region ──────────────────────────────────────────────────────────────

unsigned retro_get_region(void) {
    return RETRO_REGION_NTSC;
}
