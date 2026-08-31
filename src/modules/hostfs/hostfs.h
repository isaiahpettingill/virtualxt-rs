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

#ifndef VXT_HOSTFS_H
#define VXT_HOSTFS_H

#include "vxt/peripheral.h"

// ── Constants ───────────────────────────────────────────────────────────

#define HOSTFS_IO_DETECT   0xB4   // IN: returns 0x00 if present, 0xFF if not.
#define HOSTFS_IO_COMMAND  0xB5   // OUT: trigger command (AL = cmd, DS:DX = mailbox).

#define HOSTFS_MAX_PATH       260
#define HOSTFS_MAX_PROCESSES  16
#define HOSTFS_MAX_FILES      16

// ── Mailbox layout (in guest memory at DS:DX) ───────────────────────────
//
//   Offset  Size   Field
//   0x000   2      status          (emu -> guest: 0 = OK, DOS error code)
//   0x002   2      handle          (file handle, bidirectional)
//   0x004   4      offset          (file position, 32-bit LE)
//   0x008   2      count           (bytes requested / transferred)
//   0x00A   2      attrib          (file / search attributes)
//   0x00C   4      filesize        (returned by emulator)
//   0x010   2      buf_seg         (segment of user data buffer)
//   0x012   2      buf_off         (offset of user data buffer)
//   0x014   2      process_id      (current PSP segment)
//   0x016   2      reserved
//   0x018   128    path1           (null-terminated)
//   0x098   128    path2           (rename destination)
//   0x118   43     find_data       (DTA-format find result)
//   0x143   1      padding
//   0x144   32     founddir        (pre-built FOUNDDIR: FCB name + attr + etc.)

#define MBOX_OFF_STATUS    0x000
#define MBOX_OFF_HANDLE    0x002
#define MBOX_OFF_OFFSET    0x004
#define MBOX_OFF_COUNT     0x008
#define MBOX_OFF_ATTRIB    0x00A
#define MBOX_OFF_FILESIZE  0x00C
#define MBOX_OFF_BUF_SEG   0x010
#define MBOX_OFF_BUF_OFF   0x012
#define MBOX_OFF_PROCESS   0x014
#define MBOX_OFF_PATH1     0x018
#define MBOX_OFF_PATH2     0x098
#define MBOX_OFF_FINDDATA  0x118
#define MBOX_OFF_FOUNDDIR  0x144   // 32 bytes: pre-built SDA_FOUNDDIR entry

// ── Command codes ───────────────────────────────────────────────────────

#define HOSTFS_CMD_RMDIR       0x00
#define HOSTFS_CMD_MKDIR       0x01
#define HOSTFS_CMD_CHDIR       0x02
#define HOSTFS_CMD_CLOSEFILE   0x03
#define HOSTFS_CMD_COMMITFILE  0x04
#define HOSTFS_CMD_READFILE    0x05
#define HOSTFS_CMD_WRITEFILE   0x06
#define HOSTFS_CMD_GETSPACE    0x09
#define HOSTFS_CMD_SETATTR     0x0A
#define HOSTFS_CMD_GETATTR     0x0B
#define HOSTFS_CMD_RENAMEFILE  0x0C
#define HOSTFS_CMD_DELETEFILE  0x0D
#define HOSTFS_CMD_OPENFILE    0x0E
#define HOSTFS_CMD_CREATEFILE  0x0F
#define HOSTFS_CMD_FINDFIRST   0x10
#define HOSTFS_CMD_FINDNEXT    0x11
#define HOSTFS_CMD_CLOSEALL    0x12

// ── VFS function pointer table ──────────────────────────────────────────
//
// Injected by the host so the freestanding module never calls a platform
// filesystem API directly.

typedef struct {
    void    *(*open)(const char *path, unsigned mode, unsigned hints);
    void     (*close)(void *fh);
    int64_t  (*read)(void *fh, void *buf, uint64_t len);
    int64_t  (*write)(void *fh, const void *buf, uint64_t len);
    int64_t  (*seek)(void *fh, int64_t offset, int whence);
    int64_t  (*size)(void *fh);
    int       (*remove)(const char *path);
    int       (*rename)(const char *old_path, const char *new_path);
    int       (*stat)(const char *path, int32_t *size);
    int       (*mkdir)(const char *dir);

    void    *(*opendir)(const char *dir, bool include_hidden);
    bool     (*readdir)(void *dirh);
    const char *(*dirent_get_name)(void *dirh);
    bool     (*dirent_is_dir)(void *dirh);
    int      (*closedir)(void *dirh);

    void     (*set_sound_event)(int event, int param);
} vxt_hostfs_vfs_t;

// ── Per-DOS-process state ───────────────────────────────────────────────

typedef struct {
    uint16_t process_id;
    bool     active;
    bool     volume_done;   // True after volume label returned in FINDNEXT.
    uint16_t attrib;
    uint16_t entry_index;   // Incrementing directory entry counter for SDB.
    uint8_t  pattern[12];
    char     path[HOSTFS_MAX_PATH];
    void    *dir;
    void    *files[HOSTFS_MAX_FILES];
} vxt_hostfs_process_t;

// ── Main peripheral struct ──────────────────────────────────────────────

typedef struct {
    vxt_peripheral_t   base;

    char               root_path[HOSTFS_MAX_PATH];
    char               launch_path[HOSTFS_MAX_PATH];
    vxt_hostfs_process_t   processes[HOSTFS_MAX_PROCESSES];

    vxt_hostfs_vfs_t   vfs;
} vxt_hostfs_t;

// ── Public API ──────────────────────────────────────────────────────────

vxt_hostfs_t *vxt_hostfs_create(const vxt_hostfs_vfs_t *vfs);
void vxt_hostfs_set_vfs(vxt_hostfs_t *hostfs, const vxt_hostfs_vfs_t *vfs);

#endif // VXT_HOSTFS_H
