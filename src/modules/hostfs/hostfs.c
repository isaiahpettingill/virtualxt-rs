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
#include "modules/hostfs/hostfs.h"
#include "vxt/cpu.h"
#include "vxt/machine.h"
#include "vxt/sound_events.h"
#include "utils/utils.h"

// ── VFS constants ────────────────────────────────────────────────────────

#define VFS_STAT_IS_VALID     (1 << 0)
#define VFS_STAT_IS_DIRECTORY (1 << 1)

#define VFS_FILE_ACCESS_READ            (1u << 0)
#define VFS_FILE_ACCESS_WRITE           (1u << 1)
#define VFS_FILE_ACCESS_READ_WRITE      (VFS_FILE_ACCESS_READ | VFS_FILE_ACCESS_WRITE)
#define VFS_FILE_ACCESS_UPDATE_EXISTING (1u << 2)

#define VFS_SEEK_START 0

// ── DOS error codes ─────────────────────────────────────────────────────

#define ERR_OK                0x0000
#define ERR_FILE_NOT_FOUND    0x0002
#define ERR_PATH_NOT_FOUND    0x0003
#define ERR_TOO_MANY_FILES    0x0004
#define ERR_INVALID_HANDLE    0x0006
#define ERR_NO_MORE_FILES     0x0012
#define ERR_UNKNOWN           0x0016
#define ERR_SEEK_ERROR        0x0019
#define ERR_WRITE_ERROR       0x001D
#define ERR_READ_ERROR        0x001E

// ── Find result offsets (DTA format) ────────────────────────────────────

#define FIND_OFF_ATTRIBUTE 0x15
#define FIND_OFF_FILESIZE  0x1A
#define FIND_OFF_FILENAME  0x1E
#define FIND_RESULT_SIZE   43

// ── Cycle delay charged on each HostFS command ──────────────────────────

#define HOSTFS_CYCLE_DELAY 1000

// ── FOUNDDIR offsets (32 bytes, same as FreeDOS DIR entry) ──────────────

#define FOUNDDIR_FNAME    0x00   // 11 bytes: FCB name (8+3, space-padded)
#define FOUNDDIR_ATTR     0x0B   // 1 byte
#define FOUNDDIR_RESERVED 0x0C   // 10 bytes (zeros)
#define FOUNDDIR_TIME     0x16   // 2 bytes
#define FOUNDDIR_DATE     0x18   // 2 bytes
#define FOUNDDIR_CLUSTER  0x1A   // 2 bytes (0 for network)
#define FOUNDDIR_SIZE     0x1C   // 4 bytes
#define FOUNDDIR_TOTAL    32

// ── String helpers ──────────────────────────────────────────────────────

static inline char to_upper(char c) {
    return (c >= 'a' && c <= 'z') ? (char)(c - 32) : c;
}

static int str_last_index(const char *s, char c) {
    int last = -1;
    for (int i = 0; s[i] != '\0'; i++) {
        if (s[i] == c) last = i;
    }
    return last;
}

// ── Path transformation (DOS path -> host path) ─────────────────────────

// Case-insensitive path resolution: walk each component of `rel` under
// `base` (the root_path), matching host directory entries.  The result in
// `out_path` is the fully resolved host path.
static void resolve_host_path(vxt_hostfs_t *hfs, const char *base,
                               const char *rel, char *out_path) {
    // Start with the base (root_path).
    utils_strlcpy(out_path, base, HOSTFS_MAX_PATH);

    if (!rel || !*rel) return;  // Nothing to append.

    if (!hfs->vfs.opendir || !hfs->vfs.readdir ||
        !hfs->vfs.dirent_get_name || !hfs->vfs.closedir) {
        // No VFS dir support — just concatenate literally.
        utils_strlcat(out_path, "/", HOSTFS_MAX_PATH);
        utils_strlcat(out_path, rel, HOSTFS_MAX_PATH);
        return;
    }

    char work[HOSTFS_MAX_PATH];
    utils_strlcpy(work, rel, HOSTFS_MAX_PATH);

    char *p = work;
    while (*p) {
        char *slash = p;
        while (*slash && *slash != '/') slash++;

        char saved = *slash;
        *slash = '\0';
        char *part = p;

        void *dir = hfs->vfs.opendir(out_path, false);
        char matched[HOSTFS_MAX_PATH];
        utils_strlcpy(matched, part, HOSTFS_MAX_PATH);

        if (dir) {
            while (hfs->vfs.readdir(dir)) {
                const char *name = hfs->vfs.dirent_get_name(dir);
                if (!name) continue;

                bool eq = true;
                size_t pi = 0;
                for (; part[pi] && name[pi]; pi++) {
                    if (to_upper(name[pi]) != part[pi] && name[pi] != part[pi]) {
                        eq = false;
                        break;
                    }
                }
                if (eq && part[pi] == '\0' && name[pi] == '\0') {
                    utils_strlcpy(matched, name, HOSTFS_MAX_PATH);
                    break;
                }
            }
            hfs->vfs.closedir(dir);
        }

        utils_strlcat(out_path, "/", HOSTFS_MAX_PATH);
        utils_strlcat(out_path, matched, HOSTFS_MAX_PATH);

        if (saved == '\0') break;
        p = slash + 1;
    }
}

static void transform_path(vxt_hostfs_t *hfs, const char *dos_path, char *out_path) {
    const char *p = dos_path;

    if (utils_strlen(p) > 1 && p[1] == ':')
        p += 2;

    char converted[HOSTFS_MAX_PATH];
    size_t ci = 0;
    for (size_t i = 0; p[i] && ci < HOSTFS_MAX_PATH - 1; i++)
        converted[ci++] = (p[i] == '\\') ? '/' : p[i];
    converted[ci] = '\0';

    const char *rel = converted;
    if (*rel == '/') rel++;

    resolve_host_path(hfs, hfs->root_path, rel, out_path);
}

// ── Process management ──────────────────────────────────────────────────

static vxt_hostfs_process_t *get_process(vxt_hostfs_t *hfs, uint16_t id) {
    vxt_hostfs_process_t *inactive = NULL;

    for (int i = 0; i < HOSTFS_MAX_PROCESSES; i++) {
        vxt_hostfs_process_t *p = &hfs->processes[i];
        if (!p->active) {
            if (!inactive) inactive = p;
        } else if (p->process_id == id) {
            return p;
        }
    }

    if (inactive) {
        inactive->active = true;
        inactive->process_id = id;
        return inactive;
    }

    vxt_log(VXT_LOG_WARN, "HOSTFS: Process table full, reusing slot 0\n");
    hfs->processes[0].active = true;
    hfs->processes[0].process_id = id;
    return &hfs->processes[0];
}

// ── Host filesystem operations ──────────────────────────────────────────

static bool host_exists(vxt_hostfs_t *hfs, const char *path) {
    if (!hfs->vfs.stat) return false;
    return (hfs->vfs.stat(path, NULL) & VFS_STAT_IS_VALID) != 0;
}

static bool host_is_dir(vxt_hostfs_t *hfs, const char *path) {
    if (!hfs->vfs.stat) return false;
    return (hfs->vfs.stat(path, NULL) & VFS_STAT_IS_DIRECTORY) != 0;
}

// ── OPENFILE / CREATEFILE ───────────────────────────────────────────────

static uint16_t host_openfile(vxt_hostfs_t *hfs, vxt_hostfs_process_t *proc,
                               const char *path, uint16_t attrib,
                               uint16_t *out_handle, uint32_t *out_size) {
    int new_handle = -1;
    for (int i = 0; i < HOSTFS_MAX_FILES; i++) {
        if (proc->files[i] == NULL) {
            new_handle = i;
            break;
        }
    }
    if (new_handle < 0) {
        vxt_log(VXT_LOG_WARN, "HOSTFS OPENFILE: Too many open files\n");
        return ERR_TOO_MANY_FILES;
    }

    unsigned mode = VFS_FILE_ACCESS_READ_WRITE | VFS_FILE_ACCESS_UPDATE_EXISTING;
    uint16_t access = attrib & 7;
    if (access == 0)
        mode = VFS_FILE_ACCESS_READ;
    else if (access == 1)
        mode = VFS_FILE_ACCESS_WRITE;

    void *fp = hfs->vfs.open(path, mode, 0);
    if (!fp) {
        vxt_log(VXT_LOG_WARN, "HOSTFS OPENFILE: %s (FILE_NOT_FOUND)\n", path);
        return ERR_FILE_NOT_FOUND;
    }

    int64_t file_size = hfs->vfs.size(fp);
    if (file_size < 0 || file_size > 0x7FFFFFFF) {
        vxt_log(VXT_LOG_WARN, "HOSTFS OPENFILE: %s (bad size)\n", path);
        hfs->vfs.close(fp);
        return ERR_FILE_NOT_FOUND;
    }

    *out_handle = (uint16_t)(new_handle + 1);  // 1-based
    *out_size   = (uint32_t)file_size;
    proc->files[new_handle] = fp;
    return ERR_OK;
}

// ── FINDFIRST / FINDNEXT ────────────────────────────────────────────────

// Fill SDB (bytes 0-20) of find_result so the TSR can do a simple memcpy
// into the DTA, exactly matching the pattern where the server returns
// a complete 43-byte ffblk.
//
// SDB layout (21 bytes):
//   [0]     drive         — 0 placeholder (TSR will fix to 1-based ± 0x80)
//   [1-11]  search template (FCB 8+3, no dot, space-padded)
//   [12]    search attribute
//   [13-14] directory entry index (WORD LE)
//   [15-16] parent cluster (WORD LE, 0xFFFF = network)
//   [17-20] reserved (zeros)
static void fill_sdb(vxt_hostfs_process_t *proc, uint8_t *find_result) {
    // Byte 0: drive placeholder (TSR patches this).
    find_result[0] = 0;

    // Bytes 1-11: FCB search template from proc->pattern.
    // proc->pattern is 12 bytes in "XXXXXXXX.XXX" format (dot at index 8).
    // SDB template is 11 bytes: name[0-7] then ext[0-2], no dot.
    utils_memcpy(find_result + 1, proc->pattern, 8);       // name part
    utils_memcpy(find_result + 9, proc->pattern + 9, 3);   // ext part (skip dot)

    // Byte 12: search attribute.
    find_result[12] = (uint8_t)(proc->attrib & 0xFF);

    // Bytes 13-14: directory entry index (WORD LE).
    find_result[13] = (uint8_t)(proc->entry_index & 0xFF);
    find_result[14] = (uint8_t)((proc->entry_index >> 8) & 0xFF);
    proc->entry_index++;

    // Bytes 15-16: parent cluster = 0xFFFF (network).
    find_result[15] = 0xFF;
    find_result[16] = 0xFF;

    // Bytes 17-20: reserved (already zero from memset).
}

// Build a 32-byte FOUNDDIR entry from the ASCIZ filename in find_result.
// This matches the DTAtoDIR() + NAMEtoFCB() pattern exactly.
//
// FOUNDDIR layout (32 bytes):
//   [0-10]  FCB name (11 bytes: 8 name + 3 ext, space-padded, uppercase)
//   [11]    attribute
//   [12-21] reserved (zeros)
//   [22-23] time (WORD LE)
//   [24-25] date (WORD LE)
//   [26-27] cluster (WORD LE, 0 for network)
//   [28-31] size (DWORD LE)
static void build_founddir(const uint8_t *find_result, uint8_t *founddir) {
    utils_memset(founddir, 0, FOUNDDIR_TOTAL);

    // Space-fill the 11-byte FCB name.
    utils_memset(founddir, ' ', 11);

    // Parse ASCIZ filename into FCB format.
    const char *name = (const char *)(find_result + FIND_OFF_FILENAME);

    if (name[0] == '.') {
        // Dot entries: copy literally.
        size_t len = utils_strlen(name);
        if (len > 11) len = 11;
        utils_memcpy(founddir, name, len);
    } else {
        // Normal name: find start after any path separator (shouldn't have one,
        // but defensive stripping).
        const char *ptr = name;

        // Parse name part (up to 8 chars before dot).
        for (int i = 0; i < 8; i++) {
            if (*ptr == '\0' || *ptr == '.') break;
            founddir[i] = *ptr++;
        }
        // Skip any excess name chars.
        while (*ptr && *ptr != '.') ptr++;
        // Skip dot.
        if (*ptr == '.') ptr++;
        // Parse ext part (up to 3 chars).
        for (int i = 8; i < 11; i++) {
            if (*ptr == '\0') break;
            founddir[i] = *ptr++;
        }
    }

    // Attribute.
    founddir[FOUNDDIR_ATTR] = find_result[FIND_OFF_ATTRIBUTE];

    // Reserved bytes [12-21] are already zero.

    // Time at [22-23] and Date at [24-25].
    // find_result offsets 0x16 and 0x18 (relative to start of find_result).
    founddir[FOUNDDIR_TIME]     = find_result[0x16];
    founddir[FOUNDDIR_TIME + 1] = find_result[0x17];
    founddir[FOUNDDIR_DATE]     = find_result[0x18];
    founddir[FOUNDDIR_DATE + 1] = find_result[0x19];

    // Cluster at [26-27] = 0 (network).

    // Size at [28-31].
    founddir[FOUNDDIR_SIZE]     = find_result[FIND_OFF_FILESIZE];
    founddir[FOUNDDIR_SIZE + 1] = find_result[FIND_OFF_FILESIZE + 1];
    founddir[FOUNDDIR_SIZE + 2] = find_result[FIND_OFF_FILESIZE + 2];
    founddir[FOUNDDIR_SIZE + 3] = find_result[FIND_OFF_FILESIZE + 3];
}

// Build a 12-byte FCB-style match pattern ("????????.???" template)
// from a name and extension (truncated to 8.3).
static void build_83_pattern(uint8_t out[12], const char *name, const char *ext) {
    utils_memcpy(out, "????????.???", 12);

    size_t nlen = utils_strlen(name);
    if (nlen > 8) nlen = 8;
    utils_memcpy(out, name, nlen);

    if (ext && ext[0] != '\0') {
        size_t elen = utils_strlen(ext);
        if (elen > 3) elen = 3;
        utils_memcpy(out + 9, ext, elen);
    }
}

// Returns true if the file does NOT match the pattern (should be skipped).
static bool pattern_mismatch(const char *name_part, const char *ext_part,
                             const uint8_t *pattern) {
    static const char MATCH_ALL[] = "????????.???";

    if (name_part[0] == '.') {
        if ((name_part[1] == '\0') || (name_part[1] == '.' && name_part[2] == '\0'))
            return utils_memcmp(pattern, MATCH_ALL, 12) != 0;
    }

    uint8_t file_pattern[12];
    build_83_pattern(file_pattern, name_part, ext_part);

    for (int i = 0; i < 12; i++) {
        if (pattern[i] == '?' || pattern[i] == '*') continue;
        if (file_pattern[i] != pattern[i]) return true;
    }
    return false;
}

static const char *split_name_ext(char *name_buf) {
    int dot = -1;
    for (int i = 0; name_buf[i]; i++) {
        if (name_buf[i] == '.') dot = i;
    }
    if (dot >= 0) {
        name_buf[dot] = '\0';
        return &name_buf[dot + 1];
    }
    return "";
}

static uint16_t host_findnext(vxt_hostfs_t *hfs, vxt_hostfs_process_t *proc,
                               uint8_t *find_result) {
    utils_memset(find_result, 0, FIND_RESULT_SIZE);

    if ((proc->attrib & 0x8) && !proc->volume_done) {
        proc->volume_done = true;
        fill_sdb(proc, find_result);
        find_result[FIND_OFF_ATTRIBUTE] = 0x8;
        utils_memcpy(find_result + FIND_OFF_FILENAME, "HOST", 4);
        return ERR_OK;
    }

    if (!proc->dir) {
        vxt_log(VXT_LOG_WARN, "HOSTFS FINDNEXT: Called before FINDFIRST\n");
        return ERR_NO_MORE_FILES;
    }

    while (hfs->vfs.readdir(proc->dir)) {
        bool is_dir = hfs->vfs.dirent_is_dir(proc->dir);
        const char *cname = hfs->vfs.dirent_get_name(proc->dir);
        if (!cname) continue;

        if (is_dir && !(proc->attrib & 0x10))
            continue;

        char upper[HOSTFS_MAX_PATH];
        size_t len = utils_strlen(cname);
        if (len >= HOSTFS_MAX_PATH) len = HOSTFS_MAX_PATH - 1;
        for (size_t i = 0; i < len; i++)
            upper[i] = to_upper(cname[i]);
        upper[len] = '\0';

        if (upper[0] == '.') {
            if (utils_strcmp(proc->path, ".") == 0) continue;
            if (utils_strcmp(upper, ".") != 0 && utils_strcmp(upper, "..") != 0)
                continue;
        }

        char name_buf[HOSTFS_MAX_PATH];
        utils_strlcpy(name_buf, upper, HOSTFS_MAX_PATH);

        const char *name_part;
        const char *ext_part;
        if (upper[0] == '.') {
            name_part = upper;
            ext_part = "";
        } else {
            ext_part = split_name_ext(name_buf);
            name_part = name_buf;
        }

        size_t nlen = utils_strlen(name_part);
        size_t elen = utils_strlen(ext_part);
        if (nlen == 0 || nlen > 8) continue;
        if (elen > 3) continue;

        if (pattern_mismatch(name_part, ext_part, proc->pattern))
            continue;

        if (is_dir) {
            find_result[FIND_OFF_ATTRIBUTE] = 0x10;
        } else {
            char full_path[HOSTFS_MAX_PATH];
            utils_strlcpy(full_path, proc->path, HOSTFS_MAX_PATH);
            utils_strlcat(full_path, "/", HOSTFS_MAX_PATH);
            utils_strlcat(full_path, cname, HOSTFS_MAX_PATH);

            int32_t fsize = 0;
            if (hfs->vfs.stat) {
                if (hfs->vfs.stat(full_path, &fsize) & VFS_STAT_IS_VALID) {
                    find_result[FIND_OFF_FILESIZE]     = (uint8_t)(fsize & 0xFF);
                    find_result[FIND_OFF_FILESIZE + 1] = (uint8_t)((fsize >> 8) & 0xFF);
                    find_result[FIND_OFF_FILESIZE + 2] = (uint8_t)((fsize >> 16) & 0xFF);
                    find_result[FIND_OFF_FILESIZE + 3] = (uint8_t)((fsize >> 24) & 0xFF);
                }
            }
        }

        // Build ASCIZ "NAME.EXT\0" filename (rest is zeros from memset).
        int pos = (int)nlen;
        utils_memcpy(find_result + FIND_OFF_FILENAME, name_part, nlen);
        if (elen > 0) {
            find_result[FIND_OFF_FILENAME + pos] = '.';
            pos++;
            utils_memcpy(find_result + FIND_OFF_FILENAME + pos, ext_part, elen);
        }

        // Fill SDB portion (bytes 0-20) now that result fields are set.
        fill_sdb(proc, find_result);

        return ERR_OK;
    }

    hfs->vfs.closedir(proc->dir);
    proc->dir = NULL;
    return ERR_NO_MORE_FILES;
}

// Returns true if path contains the "!!!!!!!!" launch placeholder and a
// launch file is configured.
static bool launch_substituted(vxt_hostfs_t *hfs, const char *path) {
    return utils_strstr(path, "!!!!!!!!") && hfs->launch_path[0] != '\0';
}

static uint16_t host_findfirst(vxt_hostfs_t *hfs, vxt_hostfs_process_t *proc,
                                const char *path, uint8_t *find_result) {
    if (proc->dir) {
        hfs->vfs.closedir(proc->dir);
        proc->dir = NULL;
    }
    proc->path[0] = '\0';
    proc->volume_done = false;
    proc->entry_index = 0;

    if (launch_substituted(hfs, (const char *)proc->pattern)) {
        utils_memset(find_result, 0, FIND_RESULT_SIZE);
        fill_sdb(proc, find_result);
        utils_memcpy(find_result + FIND_OFF_FILENAME, "!!!!!!!!.EXE", 12);
        return ERR_OK;
    }

    void *dir = hfs->vfs.opendir(path, false);
    if (dir) {
        proc->dir = dir;
        utils_strlcpy(proc->path, path, HOSTFS_MAX_PATH);
        return host_findnext(hfs, proc, find_result);
    }

    utils_memset(find_result, 0, FIND_RESULT_SIZE);
    return ERR_PATH_NOT_FOUND;
}

// ── Command dispatch ────────────────────────────────────────────────────
//
// Called when the guest executes OUT 0xB5, AL.
// DS:DX points to the mailbox in guest memory.

// Read the mailbox PATH1 string and transform it to a host path.
static void hostfs_mailbox_path(vxt_hostfs_t *hfs, uint32_t mbox, char *out) {
    char dos_path[HOSTFS_MAX_PATH];
    guest_read_str(mbox + MBOX_OFF_PATH1, dos_path, HOSTFS_MAX_PATH);
    transform_path(hfs, dos_path, out);
}

// Shared implementation for READFILE and WRITEFILE.
static uint16_t hostfs_xfer(vxt_hostfs_t *hfs, vxt_hostfs_process_t *proc,
                            uint32_t mbox, bool is_read) {
    uint16_t handle  = guest_rd16(mbox + MBOX_OFF_HANDLE);
    uint32_t pos     = guest_rd32(mbox + MBOX_OFF_OFFSET);
    uint16_t count   = guest_rd16(mbox + MBOX_OFF_COUNT);
    uint16_t buf_seg = guest_rd16(mbox + MBOX_OFF_BUF_SEG);
    uint16_t buf_off = guest_rd16(mbox + MBOX_OFF_BUF_OFF);

    uint16_t idx = handle - 1;
    if ((int)idx >= HOSTFS_MAX_FILES || proc->files[idx] == NULL) {
        if (is_read)
            vxt_log(VXT_LOG_WARN, "HOSTFS READFILE: INVALID HANDLE %u\n", handle);
        guest_wr16(mbox + MBOX_OFF_COUNT, 0);
        return ERR_INVALID_HANDLE;
    }

    void *fp = proc->files[idx];
    if (hfs->vfs.seek(fp, (int64_t)pos, VFS_SEEK_START) < 0) {
        if (is_read)
            vxt_log(VXT_LOG_WARN, "HOSTFS READFILE: SEEK ERROR pos=%u\n", pos);
        guest_wr16(mbox + MBOX_OFF_COUNT, 0);
        return ERR_SEEK_ERROR;
    }

    uint8_t xfer_buf[512];
    uint16_t total = 0;
    uint32_t guest_addr = vxt_linear_address(buf_seg, buf_off);
    uint16_t status = ERR_OK;

    while (total < count) {
        uint16_t chunk = count - total;
        if (chunk > (uint16_t)sizeof(xfer_buf))
            chunk = (uint16_t)sizeof(xfer_buf);

        int64_t num;
        if (is_read) {
            num = hfs->vfs.read(fp, xfer_buf, (uint64_t)chunk);
            if (num < 0) {
                vxt_log(VXT_LOG_WARN, "HOSTFS READFILE: READ ERROR at total=%u\n", total);
                status = ERR_READ_ERROR;
                break;
            }
            if (num == 0)
                break;  // EOF
            guest_write_bytes(guest_addr + (uint32_t)total, xfer_buf, (size_t)num);
        } else {
            guest_read_bytes(guest_addr + (uint32_t)total, xfer_buf, (size_t)chunk);
            num = hfs->vfs.write(fp, xfer_buf, (uint64_t)chunk);
            if (num < 0) {
                status = ERR_WRITE_ERROR;
                break;
            }
        }
        total += (uint16_t)num;

        if (num < (int64_t)chunk)
            break;  // Short transfer = EOF
    }

    guest_wr16(mbox + MBOX_OFF_COUNT, total);
    return status;
}

static void dispatch_command(vxt_hostfs_t *hfs, uint8_t cmd, uint32_t mbox) {
    uint16_t process_id = guest_rd16(mbox + MBOX_OFF_PROCESS);
    uint16_t status     = ERR_OK;

    if (hfs->vfs.set_sound_event)
        hfs->vfs.set_sound_event(VXT_SOUND_HOSTFS_ACCESS, (int)cmd);

    switch (cmd) {

    case HOSTFS_CMD_RMDIR:
    case HOSTFS_CMD_DELETEFILE: {
        char host_path[HOSTFS_MAX_PATH];
        hostfs_mailbox_path(hfs, mbox, host_path);
        if (hfs->vfs.remove && hfs->vfs.remove(host_path) == 0)
            status = ERR_OK;
        else
            status = ERR_PATH_NOT_FOUND;
        break;
    }

    case HOSTFS_CMD_MKDIR: {
        char host_path[HOSTFS_MAX_PATH];
        hostfs_mailbox_path(hfs, mbox, host_path);
        if (hfs->vfs.mkdir && hfs->vfs.mkdir(host_path) == 0)
            status = ERR_OK;
        else
            status = ERR_PATH_NOT_FOUND;
        break;
    }

    case HOSTFS_CMD_CHDIR: {
        char host_path[HOSTFS_MAX_PATH];
        hostfs_mailbox_path(hfs, mbox, host_path);
        status = host_exists(hfs, host_path) ? ERR_OK : ERR_PATH_NOT_FOUND;
        break;
    }

    case HOSTFS_CMD_GETSPACE: {
        // Fake: ~32 MB free.
        // INT 2F/AX=110Ch returns: AL=sectors/cluster, AH=media_id,
        // BX=total_clusters, CX=bytes/sector, DX=avail_clusters.
        // We use the find_data area in the mailbox for the 8-byte response:
        //   +0: sectors_per_cluster (2), +2: total_clusters (2),
        //   +4: bytes_per_sector (2), +6: avail_clusters (2).
        // Note: sectors_per_cluster must fit in AL (byte), typical = 4.
        // 4 spc * 512 bps = 2048 bytes/cluster. 32MB / 2048 = 16384 clusters.
        guest_wr16(mbox + MBOX_OFF_FINDDATA + 0, 4);      // sectors per cluster
        guest_wr16(mbox + MBOX_OFF_FINDDATA + 2, 16384);  // total clusters
        guest_wr16(mbox + MBOX_OFF_FINDDATA + 4, 512);    // bytes per sector
        guest_wr16(mbox + MBOX_OFF_FINDDATA + 6, 16383);  // avail clusters
        break;
    }

    case HOSTFS_CMD_SETATTR: {
        char host_path[HOSTFS_MAX_PATH];
        hostfs_mailbox_path(hfs, mbox, host_path);
        status = host_exists(hfs, host_path) ? ERR_OK : ERR_FILE_NOT_FOUND;
        break;
    }

    case HOSTFS_CMD_GETATTR: {
        char dos_path[HOSTFS_MAX_PATH], host_path[HOSTFS_MAX_PATH];
        guest_read_str(mbox + MBOX_OFF_PATH1, dos_path, HOSTFS_MAX_PATH);
        transform_path(hfs, dos_path, host_path);

        if (launch_substituted(hfs, host_path)) {
            guest_wr16(mbox + MBOX_OFF_ATTRIB, 0);
            // Get file size from the actual launch path.
            int32_t fsize = 0;
            if (hfs->vfs.stat)
                hfs->vfs.stat(hfs->launch_path, &fsize);
            guest_wr32(mbox + MBOX_OFF_FILESIZE, (uint32_t)fsize);
        } else if (host_exists(hfs, host_path)) {
            guest_wr16(mbox + MBOX_OFF_ATTRIB, host_is_dir(hfs, host_path) ? 0x10 : 0);
            // Get file size.
            int32_t fsize = 0;
            if (hfs->vfs.stat)
                hfs->vfs.stat(host_path, &fsize);
            guest_wr32(mbox + MBOX_OFF_FILESIZE, (uint32_t)fsize);
        } else {
            status = ERR_FILE_NOT_FOUND;
        }
        break;
    }

    case HOSTFS_CMD_RENAMEFILE: {
        char dos_old[HOSTFS_MAX_PATH], dos_new[HOSTFS_MAX_PATH];
        char host_old[HOSTFS_MAX_PATH], host_new[HOSTFS_MAX_PATH];
        guest_read_str(mbox + MBOX_OFF_PATH1, dos_old, HOSTFS_MAX_PATH);
        guest_read_str(mbox + MBOX_OFF_PATH2, dos_new, HOSTFS_MAX_PATH);
        transform_path(hfs, dos_old, host_old);
        transform_path(hfs, dos_new, host_new);
        if (hfs->vfs.rename && hfs->vfs.rename(host_old, host_new) == 0)
            status = ERR_OK;
        else
            status = ERR_PATH_NOT_FOUND;
        break;
    }

    case HOSTFS_CMD_CLOSEFILE: {
        uint16_t handle = guest_rd16(mbox + MBOX_OFF_HANDLE);
        uint16_t idx = handle - 1;  // 0-based
        vxt_hostfs_process_t *proc = get_process(hfs, process_id);

        if ((int)idx >= HOSTFS_MAX_FILES || proc->files[idx] == NULL) {
            status = ERR_INVALID_HANDLE;
        } else {
            hfs->vfs.close(proc->files[idx]);
            proc->files[idx] = NULL;
        }
        break;
    }

    case HOSTFS_CMD_COMMITFILE:
        // No-op, just OK.
        break;

    case HOSTFS_CMD_OPENFILE:
    case HOSTFS_CMD_CREATEFILE: {
        uint16_t attrib = (cmd == HOSTFS_CMD_OPENFILE) ?
            guest_rd16(mbox + MBOX_OFF_ATTRIB) : 1;
        char dos_path[HOSTFS_MAX_PATH];
        guest_read_str(mbox + MBOX_OFF_PATH1, dos_path, HOSTFS_MAX_PATH);

        vxt_hostfs_process_t *proc = get_process(hfs, process_id);

        const char *tpath;
        char resolved[HOSTFS_MAX_PATH];
        if (launch_substituted(hfs, dos_path)) {
            tpath = hfs->launch_path;
        } else {
            transform_path(hfs, dos_path, resolved);
            tpath = resolved;
        }

        uint16_t out_handle = 0;
        uint32_t out_size = 0;
        status = host_openfile(hfs, proc, tpath, attrib, &out_handle, &out_size);
        if (status == ERR_OK) {
            guest_wr16(mbox + MBOX_OFF_HANDLE, out_handle);
            guest_wr32(mbox + MBOX_OFF_FILESIZE, out_size);
        }
        break;
    }

    case HOSTFS_CMD_READFILE:
        status = hostfs_xfer(hfs, get_process(hfs, process_id), mbox, true);
        break;

    case HOSTFS_CMD_WRITEFILE:
        status = hostfs_xfer(hfs, get_process(hfs, process_id), mbox, false);
        break;

    case HOSTFS_CMD_FINDFIRST: {
        vxt_hostfs_process_t *proc = get_process(hfs, process_id);
        char dos_path[HOSTFS_MAX_PATH];
        guest_read_str(mbox + MBOX_OFF_PATH1, dos_path, HOSTFS_MAX_PATH);

        proc->attrib = guest_rd16(mbox + MBOX_OFF_ATTRIB);

        // Split path from file pattern at the last backslash.
        int split = str_last_index(dos_path, '\\');
        char path_part[HOSTFS_MAX_PATH];
        if (split >= 0) {
            if ((size_t)split < HOSTFS_MAX_PATH - 1) {
                utils_memcpy(path_part, dos_path, (size_t)split);
                path_part[split] = '\0';
            } else {
                utils_strlcpy(path_part, dos_path, HOSTFS_MAX_PATH);
            }
        } else {
            path_part[0] = '\0';
            split = -1;
        }

        const char *pattern_str = dos_path + split + 1;

        // Handle double-pattern case.
        if (utils_strstr(path_part, "?") || utils_strstr(path_part, ".")) {
            int inner_split = str_last_index(path_part, '\\');
            if (inner_split >= 0) {
                pattern_str = path_part + inner_split + 1;
                path_part[inner_split] = '\0';
            } else {
                pattern_str = path_part;
                path_part[0] = '\0';
            }
        }

        // Parse pattern: split at the first dot into name and extension,
        // then build the 12-byte FCB-style match pattern.
        char pat_work[HOSTFS_MAX_PATH];
        utils_strlcpy(pat_work, pattern_str, HOSTFS_MAX_PATH);

        char *ext = NULL;
        for (int i = 0; pat_work[i]; i++) {
            if (pat_work[i] == '.') {
                pat_work[i] = '\0';
                ext = pat_work + i + 1;
                break;
            }
        }
        build_83_pattern(proc->pattern, pat_work, ext);

        char host_path[HOSTFS_MAX_PATH];
        transform_path(hfs, path_part, host_path);

        uint8_t find_result[FIND_RESULT_SIZE];
        status = host_findfirst(hfs, proc, host_path, find_result);

        // Write find_data to mailbox.
        guest_write_bytes(mbox + MBOX_OFF_FINDDATA, find_result, FIND_RESULT_SIZE);

        // Build and write FOUNDDIR (32-byte pre-built SDA_FOUNDDIR entry).
        if (status == ERR_OK) {
            uint8_t founddir[FOUNDDIR_TOTAL];
            build_founddir(find_result, founddir);
            guest_write_bytes(mbox + MBOX_OFF_FOUNDDIR, founddir, FOUNDDIR_TOTAL);
        }
        break;
    }

    case HOSTFS_CMD_FINDNEXT: {
        vxt_hostfs_process_t *proc = get_process(hfs, process_id);
        uint8_t find_result[FIND_RESULT_SIZE];
        status = host_findnext(hfs, proc, find_result);

        guest_write_bytes(mbox + MBOX_OFF_FINDDATA, find_result, FIND_RESULT_SIZE);

        // Build and write FOUNDDIR.
        if (status == ERR_OK) {
            uint8_t founddir[FOUNDDIR_TOTAL];
            build_founddir(find_result, founddir);
            guest_write_bytes(mbox + MBOX_OFF_FOUNDDIR, founddir, FOUNDDIR_TOTAL);
        }
        break;
    }

    case HOSTFS_CMD_CLOSEALL: {
        vxt_hostfs_process_t *proc = get_process(hfs, process_id);
        proc->active = false;

        if (proc->dir) {
            hfs->vfs.closedir(proc->dir);
            proc->dir = NULL;
        }
        proc->path[0] = '\0';

        for (int i = 0; i < HOSTFS_MAX_FILES; i++) {
            if (proc->files[i]) {
                hfs->vfs.close(proc->files[i]);
                proc->files[i] = NULL;
            }
        }
        break;
    }

    default:
        vxt_log(VXT_LOG_ERROR, "HOSTFS: Unknown command: 0x%02X\n", (unsigned)cmd);
        status = ERR_UNKNOWN;
        break;
    }

    // Write status back to mailbox.
    guest_wr16(mbox + MBOX_OFF_STATUS, status);
}

// ── Peripheral vtable callbacks ─────────────────────────────────────────

static bool hostfs_install(vxt_peripheral_t *self) {
    vxt_register_io_range(self, HOSTFS_IO_DETECT, HOSTFS_IO_COMMAND);
    return true;
}

static void hostfs_destroy(vxt_peripheral_t *self) {
    vxt_hostfs_t *hfs = (vxt_hostfs_t *)self;

    for (int i = 0; i < HOSTFS_MAX_PROCESSES; i++) {
        vxt_hostfs_process_t *p = &hfs->processes[i];
        if (p->dir && hfs->vfs.closedir)
            hfs->vfs.closedir(p->dir);
        p->dir = NULL;

        for (int j = 0; j < HOSTFS_MAX_FILES; j++) {
            if (p->files[j] && hfs->vfs.close)
                hfs->vfs.close(p->files[j]);
            p->files[j] = NULL;
        }
    }
}

static bool hostfs_reset(vxt_peripheral_t *self) {
    vxt_hostfs_t *hfs = (vxt_hostfs_t *)self;

    hostfs_destroy(self);

    vxt_hostfs_vfs_t    saved_vfs  = hfs->vfs;
    char saved_root[HOSTFS_MAX_PATH];
    char saved_launch[HOSTFS_MAX_PATH];
    utils_strlcpy(saved_root, hfs->root_path, HOSTFS_MAX_PATH);
    utils_strlcpy(saved_launch, hfs->launch_path, HOSTFS_MAX_PATH);

    vxt_peripheral_zero_state(self, sizeof(*hfs));

    hfs->vfs  = saved_vfs;
    utils_strlcpy(hfs->root_path, saved_root, HOSTFS_MAX_PATH);
    utils_strlcpy(hfs->launch_path, saved_launch, HOSTFS_MAX_PATH);

    return true;
}

static bool hostfs_config(vxt_peripheral_t *self,
                           const char *section, const char *key, const char *value) {
    if (utils_strcmp(section, "hostfs") != 0)
        return false;

    vxt_hostfs_t *hfs = (vxt_hostfs_t *)self;

    if (utils_strcmp(key, "root") == 0) {
        utils_strlcpy(hfs->root_path, value, HOSTFS_MAX_PATH);
        size_t len = utils_strlen(hfs->root_path);
        if (len > 0 && hfs->root_path[len - 1] != '/' && len < HOSTFS_MAX_PATH - 1) {
            hfs->root_path[len] = '/';
            hfs->root_path[len + 1] = '\0';
        }
        vxt_log(VXT_LOG_INFO, "HOSTFS: root = %s\n", hfs->root_path);
        return true;
    }
    if (utils_strcmp(key, "launch") == 0) {
        utils_strlcpy(hfs->launch_path, value, HOSTFS_MAX_PATH);
        vxt_log(VXT_LOG_INFO, "HOSTFS: launch = %s\n", hfs->launch_path);
        return true;
    }
    return false;
}

static const char *hostfs_name(vxt_peripheral_t *self) {
    (void)self;
    return "Host Filesystem (Direct)";
}

static uint8_t hostfs_io_in(vxt_peripheral_t *self, uint16_t port) {
    (void)self;
    vxt_cpu_exec_cycles(HOSTFS_CYCLE_DELAY);

    switch (port) {
    case HOSTFS_IO_DETECT:
        return 0x00;  // Present.
    default:
        return 0xFF;
    }
}

static void hostfs_io_out(vxt_peripheral_t *self, uint16_t port, uint8_t data) {
    vxt_hostfs_t *hfs = (vxt_hostfs_t *)self;
    vxt_cpu_exec_cycles(HOSTFS_CYCLE_DELAY);

    if (port != HOSTFS_IO_COMMAND)
        return;

    // data = command code.
    // DS:DX = mailbox address.
    vxt_registers_t *r = vxt_machine_registers();
    uint32_t mbox = vxt_linear_address(r->ds, r->dx);

    dispatch_command(hfs, data, mbox);
}

// ── Constructor ─────────────────────────────────────────────────────────

vxt_hostfs_t *vxt_hostfs_create(const vxt_hostfs_vfs_t *vfs) {
    vxt_hostfs_t *hfs = (vxt_hostfs_t *)vxt_allocate_peripheral(sizeof(vxt_hostfs_t));

    hfs->base = (vxt_peripheral_t){
        .class   = VXT_CLASS_GENERIC,
        .install = hostfs_install,
        .destroy = hostfs_destroy,
        .reset   = hostfs_reset,
        .config  = hostfs_config,
        .name    = hostfs_name,
        .io_in   = hostfs_io_in,
        .io_out  = hostfs_io_out,
    };

    if (vfs)
        hfs->vfs = *vfs;

    // Default root: current working directory.
    utils_strlcpy(hfs->root_path, ".", HOSTFS_MAX_PATH);

    return hfs;
}

VXT_MODULE(hostfs) {
    vxt_hostfs_t *hfs = vxt_hostfs_create(NULL);
    vxt_register_peripheral(&hfs->base, inst_name);
    return true;
}

void vxt_hostfs_set_vfs(vxt_hostfs_t *hostfs, const vxt_hostfs_vfs_t *vfs) {
    if (hostfs && vfs)
        hostfs->vfs = *vfs;
}
