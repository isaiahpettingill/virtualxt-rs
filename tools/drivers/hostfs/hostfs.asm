; Copyright (c) 2019-2026 Andreas T Jonsson <mail@andreasjonsson.se>. All rights reserved.
;
; Redistribution and use in source and binary forms, with or without
; modification, are permitted provided that the following conditions are met:
;
; 1. Redistributions of source code must retain the above copyright notice,
;    this list of conditions and the following disclaimer.
;
; THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS ``AS IS''
; AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
; IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
; DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDERS AND CONTRIBUTORS BE LIABLE
; FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
; DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
; SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
; CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
; OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
; OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

; ========================================================================
; HOSTFS.COM -- DOS INT 2Fh redirector TSR for VirtualXT hostfs
;
; Provides a network-style drive letter (default D:) that maps to a host
; directory.  All file operations are dispatched to the emulator via a
; single OUT to port 0xB5, with a shared mailbox in the TSR's resident
; data segment.  The emulator reads/writes guest memory directly.
;
; Usage:   HOSTFS [/X]
;          /X = force drive letter X (A-Z), e.g. /Z for Z:
;          Without /X, picks the first unused drive from D: onward.
;
; Build:  nasm -f bin -o hostfs.com hostfs.asm
; ========================================================================

cpu 8086
org 0x100

; ── I/O ports ──────────────────────────────────────────────────────────
HOSTFS_IO_DETECT    equ 0xB4
HOSTFS_IO_COMMAND   equ 0xB5

; ── Command codes (must match hostfs.h) ─────────────────────────────────
CMD_RMDIR       equ 0x00
CMD_MKDIR       equ 0x01
CMD_CHDIR       equ 0x02
CMD_CLOSEFILE   equ 0x03
CMD_COMMITFILE  equ 0x04
CMD_READFILE    equ 0x05
CMD_WRITEFILE   equ 0x06
CMD_GETSPACE    equ 0x09
CMD_SETATTR     equ 0x0A
CMD_GETATTR     equ 0x0B
CMD_RENAMEFILE  equ 0x0C
CMD_DELETEFILE  equ 0x0D
CMD_OPENFILE    equ 0x0E
CMD_CREATEFILE  equ 0x0F
CMD_FINDFIRST   equ 0x10
CMD_FINDNEXT    equ 0x11
CMD_CLOSEALL    equ 0x12

; ── Mailbox field offsets (must match hostfs.h) ──────────────────────────
MBOX_STATUS     equ 0x000
MBOX_HANDLE     equ 0x002
MBOX_OFFSET     equ 0x004
MBOX_COUNT      equ 0x008
MBOX_ATTRIB     equ 0x00A
MBOX_FILESIZE   equ 0x00C
MBOX_BUF_SEG    equ 0x010
MBOX_BUF_OFF    equ 0x012
MBOX_PROCESS    equ 0x014
MBOX_PATH1      equ 0x018
MBOX_PATH2      equ 0x098
MBOX_FINDDATA   equ 0x118
MBOX_FOUNDDIR   equ 0x144
MBOX_TOTAL      equ 0x164

; ── SDA offsets (DOS 4.0+ / FreeDOS) ────────────────────────────────────
; The SDA pointer is obtained via INT 21h/AH=5Dh/AL=06h -> DS:SI
SDA_DTA         equ 0x0C    ; DWORD - current DTA pointer
SDA_CURPSP      equ 0x10    ; WORD  - current PSP segment
SDA_FN1         equ 0x9E    ; 128 bytes - fully qualified filename 1
SDA_FN2         equ 0x11E   ; 128 bytes - fully qualified filename 2
SDA_SDBSRCH     equ 0x19E   ; 21 bytes  - search data block
SDA_FOUNDDIR    equ 0x1B3   ; 32 bytes  - found directory entry
SDA_SRCHATTR    equ 0x24D   ; BYTE  - search attributes
SDA_OPENMODE    equ 0x24E   ; BYTE  - open mode
SDA_SFTPTR      equ 0x27E   ; DWORD - pointer to SFT entry
SDA_CDSPTR      equ 0x282   ; DWORD - pointer to current CDS entry

; ── SFT offsets (DOS 4.0+, 59 bytes/entry) ──────────────────────────────
SFT_REFCOUNT    equ 0x00    ; WORD  - reference count
SFT_OPENMODE    equ 0x02    ; WORD  - open mode
SFT_ATTRIB      equ 0x04    ; BYTE  - file attribute
SFT_DEVINFO     equ 0x05    ; WORD  - device info word
SFT_SIZE        equ 0x11    ; DWORD - file size
SFT_POS         equ 0x15    ; DWORD - current file position
SFT_DIRSECTOR   equ 0x1B   ; DWORD - dir sector (we repurpose as file handle)
SFT_FCBNAME     equ 0x20    ; 11 bytes - FCB-format filename (NAME____EXT)
SFT_TIME        equ 0x0D    ; WORD  - last write time
SFT_DATE        equ 0x0F    ; WORD  - last write date

; ── CDS offsets (88 bytes/entry) ─────────────────────────────────────────
CDS_PATH        equ 0x00    ; 67 bytes ASCIZ path
CDS_FLAGS       equ 0x43    ; WORD  - flags
CDS_BSOFF       equ 0x4F    ; WORD  - backslash offset
CDS_SIZE        equ 0x58    ; 88 bytes per entry

; ── CDS flag bits ────────────────────────────────────────────────────────
CDS_FLAG_NET    equ 0x8000
CDS_FLAG_PHYS   equ 0x4000

; ── Find data offsets in mailbox (DTA format, 43 bytes at MBOX_FINDDATA) ─
FIND_ATTRIBUTE  equ 0x15    ; +21 BYTE
FIND_FILESIZE   equ 0x1A    ; +26 DWORD
FIND_FILENAME   equ 0x1E    ; +30 13 bytes ASCIZ

; ── Entry point ──────────────────────────────────────────────────────────

start:
    jmp init

; ========================================================================
; RESIDENT DATA (stays in memory after TSR)
; ========================================================================

; Saved original INT 2Fh handler.
old_int2f:
    dd 0

; List of Interrupts (LoL) pointer.
lol_ptr:
    dd 0

; SDA pointer (Swappable Data Area).
sda_ptr:
    dd 0

; Our drive number (0=A, 1=B, 2=C, 3=D, ...).
our_drive:
    db 3                    ; Default = D:

; CDS entry pointer for our drive.
our_cds:
    dd 0

; Requested drive from command line (0xFF = auto).
req_drive:
    db 0xFF

; ── Mailbox (324 bytes) ──────────────────────────────────────────────────
; This is the shared communication area between the TSR and the emulator.
; It must be in our code segment so DS:DX can point to it from CS.

    align 2
mailbox:
    times MBOX_TOTAL db 0

; ========================================================================
; INT 2Fh HANDLER (resident code)
; ========================================================================

int2f_handler:
    ; Check if this is a redirector call (AH=11h).
    cmp ah, 0x11
    je .our_call
    jmp far [cs:old_int2f]

.our_call:
    ; Dispatch by subfunction in AL.
    cmp al, 0x00
    je .install_check
    cmp al, 0x01
    je fn_rmdir
    cmp al, 0x03
    je fn_mkdir
    cmp al, 0x05
    je fn_chdir
    cmp al, 0x06
    je fn_close
    cmp al, 0x07
    je fn_commit
    cmp al, 0x08
    je fn_read
    cmp al, 0x09
    je fn_write
    cmp al, 0x0C
    je fn_getspace
    cmp al, 0x0E
    je fn_setattr
    cmp al, 0x0F
    je fn_getattr
    cmp al, 0x11
    je fn_rename
    cmp al, 0x13
    je fn_delete
    cmp al, 0x16
    je fn_open
    cmp al, 0x17
    je fn_create
    cmp al, 0x1B
    je fn_findfirst
    cmp al, 0x1C
    je fn_findnext
    cmp al, 0x1D
    je fn_closeall
    cmp al, 0x21
    je fn_seekend
    cmp al, 0x22
    je fn_process_term
    cmp al, 0x2E
    je fn_extended_open

    ; Not ours -- chain to next handler.
    jmp far [cs:old_int2f]

; ── 1100h: Install check ────────────────────────────────────────────────
.install_check:
    mov ax, 0x00FF          ; "installed, do not install again"
    iret

; ── Helper: check if CDS points to our drive ────────────────────────────
; Uses the CDS pointer from the SDA. Returns with CF set if NOT our drive.
; Trashes AX, ES, DI.
check_our_drive:
    push es
    push di
    les di, [cs:sda_ptr]
    les di, [es:di + SDA_CDSPTR]
    mov al, [es:di + CDS_PATH]  ; First char of path = drive letter
    pop di
    pop es
    sub al, 'A'
    cmp al, [cs:our_drive]
    jne .not_ours_cds
    clc
    ret
.not_ours_cds:
    stc
    ret

; ── Helper: check if FN1 path starts with our drive letter ──────────────
; Returns CF set if NOT our drive. Trashes ES, DI.
check_fn1_drive:
    push ds
    push si
    lds si, [cs:sda_ptr]
    mov al, [si + SDA_FN1]      ; First char of FN1
    pop si
    pop ds
    sub al, 'A'
    cmp al, [cs:our_drive]
    jne .fn1_not_ours
    clc
    ret
.fn1_not_ours:
    stc
    ret

; ── Helper: copy FN1 from SDA to mailbox path1 ──────────────────────────
; Trashes AX, CX, SI, DI, DS, ES.
copy_fn1_to_path1:
    push ds
    push si
    push es
    push di

    lds si, [cs:sda_ptr]
    lea si, [si + SDA_FN1]      ; DS:SI = FN1 in SDA

    push cs
    pop es
    lea di, [mailbox + MBOX_PATH1] ; ES:DI = mailbox path1

    mov cx, 128
.copy_loop:
    lodsb
    stosb
    test al, al
    jz .copy_done
    dec cx
    jnz .copy_loop
    ; Ensure null termination.
    xor al, al
    dec di
    stosb
.copy_done:
    pop di
    pop es
    pop si
    pop ds
    ret

; ── Helper: copy FN2 from SDA to mailbox path2 ──────────────────────────
copy_fn2_to_path2:
    push ds
    push si
    push es
    push di

    lds si, [cs:sda_ptr]
    lea si, [si + SDA_FN2]

    push cs
    pop es
    lea di, [mailbox + MBOX_PATH2]

    mov cx, 128
.copy_loop2:
    lodsb
    stosb
    test al, al
    jz .copy_done2
    dec cx
    jnz .copy_loop2
    xor al, al
    dec di
    stosb
.copy_done2:
    pop di
    pop es
    pop si
    pop ds
    ret

; ── Helper: store current PSP into mailbox ───────────────────────────────
store_process_id:
    push ds
    push si
    lds si, [cs:sda_ptr]
    mov ax, [si + SDA_CURPSP]
    mov [cs:mailbox + MBOX_PROCESS], ax
    pop si
    pop ds
    ret

; ── Helper: trigger hostfs command ───────────────────────────────────────
; AL = command code. Sets DS:DX to point to mailbox, does OUT 0xB5.
; Returns with AX = status from mailbox.
do_command:
    push dx
    push ds

    ; Set DS:DX = CS:mailbox
    push cs
    pop ds
    lea dx, [mailbox]

    ; AL already has the command code.
    out HOSTFS_IO_COMMAND, al

    ; Read status.
    mov ax, [cs:mailbox + MBOX_STATUS]

    pop ds
    pop dx
    ret

; ── Macros: set/clear CF in caller's IRET frame ─────────────────────────
; The IRET frame on the stack is: [SP+0]=IP, [SP+2]=CS, [SP+4]=FLAGS.
; These macros modify FLAGS directly before IRET.

; Usage: instead of "call return_ok / iret", we use "jmp exit_ok".
;        instead of "call return_error / iret", we set AX then "jmp exit_error".

; Shared exit paths -- modify FLAGS on the IRET frame.
exit_ok:
    push bp
    mov bp, sp
    ; BP+0 = saved BP, BP+2 = IP, BP+4 = CS, BP+6 = FLAGS
    and word [bp+6], 0xFFFE   ; Clear CF
    pop bp
    xor ax, ax
    xor cx, cx                ; Kernel int2f wrapper does xchg ax,cx after iret
    iret

; Exit path for read/write that preserves CX (byte count).
; The redirector read/write protocol returns the transfer count in CX.
exit_ok_cx:
    push bp
    mov bp, sp
    and word [bp+6], 0xFFFE   ; Clear CF
    pop bp
    xor ax, ax
    iret

exit_error:
    ; AX = error code (already set by caller).
    push bp
    mov bp, sp
    or word [bp+6], 0x0001    ; Set CF
    pop bp
    iret

; ── Helper: get SFT pointer into ES:DI ──────────────────────────────────
get_sft:
    push ds
    push si
    lds si, [cs:sda_ptr]
    les di, [si + SDA_SFTPTR]
    pop si
    pop ds
    ret

; ========================================================================
; REDIRECTOR FUNCTION IMPLEMENTATIONS
; ========================================================================

; ── 1101h: RMDIR ────────────────────────────────────────────────────────
fn_rmdir:
    call check_fn1_drive
    jc fn_chain
    call store_process_id
    call copy_fn1_to_path1
    mov al, CMD_RMDIR
    call do_command
    test ax, ax
    jnz fn_error_ax
    jmp exit_ok

; ── 1103h: MKDIR ────────────────────────────────────────────────────────
fn_mkdir:
    call check_fn1_drive
    jc fn_chain
    call store_process_id
    call copy_fn1_to_path1
    mov al, CMD_MKDIR
    call do_command
    test ax, ax
    jnz fn_error_ax
    jmp exit_ok

; ── 1105h: CHDIR ────────────────────────────────────────────────────────
fn_chdir:
    call check_fn1_drive
    jc fn_chain
    call store_process_id
    call copy_fn1_to_path1
    mov al, CMD_CHDIR
    call do_command
    test ax, ax
    jnz fn_error_ax
    jmp exit_ok

; ── 1106h: Close file ───────────────────────────────────────────────────
fn_close:
    call get_sft
    ; Check device info word bit 15 (network device).
    test word [es:di + SFT_DEVINFO], 0x8000
    jz fn_chain
    ; Check our handle marker: top byte of dir_sector = our_drive + 0x80.
    mov al, [es:di + SFT_DIRSECTOR + 3]
    cmp al, 0
    je fn_chain
    mov ah, [cs:our_drive]
    add ah, 0x80
    cmp al, ah
    jne fn_chain

    call store_process_id
    ; Get our file handle from SFT dir_sector (low word).
    mov ax, [es:di + SFT_DIRSECTOR]
    mov [cs:mailbox + MBOX_HANDLE], ax

    mov al, CMD_CLOSEFILE
    call do_command
    ; Decrement reference count.
    dec word [es:di + SFT_REFCOUNT]
    jmp exit_ok

; ── 1107h: Commit (flush) ───────────────────────────────────────────────
fn_commit:
    call get_sft
    test word [es:di + SFT_DEVINFO], 0x8000
    jz fn_chain
    mov al, [es:di + SFT_DIRSECTOR + 3]
    cmp al, 0
    je fn_chain

    call store_process_id
    mov ax, [es:di + SFT_DIRSECTOR]
    mov [cs:mailbox + MBOX_HANDLE], ax

    mov al, CMD_COMMITFILE
    call do_command
    jmp exit_ok

; ── 1108h: Read ─────────────────────────────────────────────────────────
fn_read:
    call get_sft
    test word [es:di + SFT_DEVINFO], 0x8000
    jz fn_chain
    mov al, [es:di + SFT_DIRSECTOR + 3]
    cmp al, 0
    je fn_chain

    call store_process_id

    ; File handle.
    mov ax, [es:di + SFT_DIRSECTOR]
    mov [cs:mailbox + MBOX_HANDLE], ax

    ; File position (32-bit).
    mov ax, [es:di + SFT_POS]
    mov [cs:mailbox + MBOX_OFFSET], ax
    mov ax, [es:di + SFT_POS + 2]
    mov [cs:mailbox + MBOX_OFFSET + 2], ax

    ; Byte count (CX on entry to redirector).
    mov [cs:mailbox + MBOX_COUNT], cx

    ; Buffer address: the DTA from SDA.
    push ds
    push si
    lds si, [cs:sda_ptr]
    mov ax, [si + SDA_DTA + 2]     ; DTA segment
    mov [cs:mailbox + MBOX_BUF_SEG], ax
    mov ax, [si + SDA_DTA]         ; DTA offset
    mov [cs:mailbox + MBOX_BUF_OFF], ax
    pop si
    pop ds

    mov al, CMD_READFILE
    call do_command
    test ax, ax
    jnz fn_error_ax

    ; Update SFT position and return count in CX.
    mov cx, [cs:mailbox + MBOX_COUNT]

    ; SFT position += bytes read.
    call get_sft
    add [es:di + SFT_POS], cx
    adc word [es:di + SFT_POS + 2], 0

    jmp exit_ok_cx

; ── 1109h: Write ────────────────────────────────────────────────────────
fn_write:
    call get_sft
    test word [es:di + SFT_DEVINFO], 0x8000
    jz fn_chain
    mov al, [es:di + SFT_DIRSECTOR + 3]
    cmp al, 0
    je fn_chain

    call store_process_id

    mov ax, [es:di + SFT_DIRSECTOR]
    mov [cs:mailbox + MBOX_HANDLE], ax

    mov ax, [es:di + SFT_POS]
    mov [cs:mailbox + MBOX_OFFSET], ax
    mov ax, [es:di + SFT_POS + 2]
    mov [cs:mailbox + MBOX_OFFSET + 2], ax

    mov [cs:mailbox + MBOX_COUNT], cx

    push ds
    push si
    lds si, [cs:sda_ptr]
    mov ax, [si + SDA_DTA + 2]
    mov [cs:mailbox + MBOX_BUF_SEG], ax
    mov ax, [si + SDA_DTA]
    mov [cs:mailbox + MBOX_BUF_OFF], ax
    pop si
    pop ds

    mov al, CMD_WRITEFILE
    call do_command
    test ax, ax
    jnz fn_error_ax

    mov cx, [cs:mailbox + MBOX_COUNT]

    call get_sft
    add [es:di + SFT_POS], cx
    adc word [es:di + SFT_POS + 2], 0

    ; Update file size if position > size.
    mov ax, [es:di + SFT_POS + 2]
    cmp ax, [es:di + SFT_SIZE + 2]
    jb fn_write_no_grow
    ja fn_write_grow
    mov ax, [es:di + SFT_POS]
    cmp ax, [es:di + SFT_SIZE]
    jbe fn_write_no_grow
fn_write_grow:
    mov ax, [es:di + SFT_POS]
    mov [es:di + SFT_SIZE], ax
    mov ax, [es:di + SFT_POS + 2]
    mov [es:di + SFT_SIZE + 2], ax
fn_write_no_grow:

    jmp exit_ok_cx

; ── 110Ch: Get disk space ───────────────────────────────────────────────
fn_getspace:
    call check_our_drive
    jc fn_chain
    call store_process_id

    mov al, CMD_GETSPACE
    call do_command

    ; Read results from mailbox find_data area.
    ; INT 2F/AX=110Ch returns:
    ;   AL = sectors per cluster, AH = media ID byte (0xF8 = hard disk)
    ;   BX = total clusters, CX = bytes per sector, DX = available clusters.
    mov al, [cs:mailbox + MBOX_FINDDATA + 0]  ; sectors per cluster (byte)
    mov ah, 0xF8                                ; media ID = fixed disk
    mov bx, [cs:mailbox + MBOX_FINDDATA + 2]   ; total clusters
    mov cx, [cs:mailbox + MBOX_FINDDATA + 4]   ; bytes per sector
    mov dx, [cs:mailbox + MBOX_FINDDATA + 6]   ; available clusters

    ; NOTE: Must NOT use exit_ok here -- it clobbers AX with xor ax, ax.
    ; Clear CF in the IRET flags frame and return with AX intact.
    push bp
    mov bp, sp
    and word [bp+6], 0xFFFE     ; Clear CF
    pop bp
    iret

; ── 110Eh: Set file attributes ──────────────────────────────────────────
fn_setattr:
    call check_fn1_drive
    jc fn_chain
    call store_process_id
    call copy_fn1_to_path1

    ; Attribute word comes from the SDA search attributes.
    push ds
    push si
    lds si, [cs:sda_ptr]
    xor ah, ah
    mov al, [si + SDA_SRCHATTR]
    mov [cs:mailbox + MBOX_ATTRIB], ax
    pop si
    pop ds

    mov al, CMD_SETATTR
    call do_command
    test ax, ax
    jnz fn_error_ax
    jmp exit_ok

; ── 110Fh: Get file attributes ──────────────────────────────────────────
fn_getattr:
    call check_fn1_drive
    jc fn_chain
    call store_process_id
    call copy_fn1_to_path1

    mov al, CMD_GETATTR
    call do_command
    test ax, ax
    jnz fn_error_ax

    ; Return: AX = attributes, BX:DI = file size.
    mov ax, [cs:mailbox + MBOX_ATTRIB]
    mov di, [cs:mailbox + MBOX_FILESIZE]
    mov bx, [cs:mailbox + MBOX_FILESIZE + 2]

    ; NOTE: Must NOT use exit_ok -- it clobbers AX with xor ax, ax.
    push bp
    mov bp, sp
    and word [bp+6], 0xFFFE     ; Clear CF
    pop bp
    iret

; ── 1111h: Rename ───────────────────────────────────────────────────────
fn_rename:
    call check_fn1_drive
    jc fn_chain
    call store_process_id
    call copy_fn1_to_path1
    call copy_fn2_to_path2

    mov al, CMD_RENAMEFILE
    call do_command
    test ax, ax
    jnz fn_error_ax
    jmp exit_ok

; ── 1113h: Delete ───────────────────────────────────────────────────────
fn_delete:
    call check_fn1_drive
    jc fn_chain
    call store_process_id
    call copy_fn1_to_path1

    mov al, CMD_DELETEFILE
    call do_command
    test ax, ax
    jnz fn_error_ax
    jmp exit_ok

; ── 1116h: Open file ────────────────────────────────────────────────────
fn_open:
    call check_fn1_drive
    jc fn_chain
    call store_process_id
    call copy_fn1_to_path1

    ; Open mode from SDA.
    push ds
    push si
    lds si, [cs:sda_ptr]
    xor ah, ah
    mov al, [si + SDA_OPENMODE]
    mov [cs:mailbox + MBOX_ATTRIB], ax
    pop si
    pop ds

    mov al, CMD_OPENFILE
    call do_command
    test ax, ax
    jnz fn_error_ax

    ; Fill in the SFT entry.
    call get_sft

    ; Store our handle in dir_sector.
    mov ax, [cs:mailbox + MBOX_HANDLE]
    mov [es:di + SFT_DIRSECTOR], ax
    mov word [es:di + SFT_DIRSECTOR + 2], 0
    ; Mark high byte with our drive marker.
    mov al, [cs:our_drive]
    add al, 0x80
    mov [es:di + SFT_DIRSECTOR + 3], al

    ; File size.
    mov ax, [cs:mailbox + MBOX_FILESIZE]
    mov [es:di + SFT_SIZE], ax
    mov ax, [cs:mailbox + MBOX_FILESIZE + 2]
    mov [es:di + SFT_SIZE + 2], ax

    ; Position = 0.
    mov word [es:di + SFT_POS], 0
    mov word [es:di + SFT_POS + 2], 0

    ; Reference count = 1.
    mov word [es:di + SFT_REFCOUNT], 1

    ; Open mode.
    push ds
    push si
    lds si, [cs:sda_ptr]
    xor ah, ah
    mov al, [si + SDA_OPENMODE]
    mov [es:di + SFT_OPENMODE], ax
    pop si
    pop ds

    ; Device info: bit 15 = network, bit 6 = not EOF.
    mov word [es:di + SFT_DEVINFO], 0x8040

    ; Attribute.
    mov byte [es:di + SFT_ATTRIB], 0x00

    ; Time/date: 0 for now.
    mov word [es:di + SFT_TIME], 0
    mov word [es:di + SFT_DATE], 0

    ; FCB name: fill from FN1.
    call fill_sft_fcbname

    jmp exit_ok

; ── 1117h: Create file ──────────────────────────────────────────────────
fn_create:
    call check_fn1_drive
    jc fn_chain
    call store_process_id
    call copy_fn1_to_path1

    mov al, CMD_CREATEFILE
    call do_command
    test ax, ax
    jnz fn_error_ax

    call get_sft

    mov ax, [cs:mailbox + MBOX_HANDLE]
    mov [es:di + SFT_DIRSECTOR], ax
    mov word [es:di + SFT_DIRSECTOR + 2], 0
    mov al, [cs:our_drive]
    add al, 0x80
    mov [es:di + SFT_DIRSECTOR + 3], al

    mov ax, [cs:mailbox + MBOX_FILESIZE]
    mov [es:di + SFT_SIZE], ax
    mov ax, [cs:mailbox + MBOX_FILESIZE + 2]
    mov [es:di + SFT_SIZE + 2], ax

    mov word [es:di + SFT_POS], 0
    mov word [es:di + SFT_POS + 2], 0
    mov word [es:di + SFT_REFCOUNT], 1
    mov word [es:di + SFT_OPENMODE], 0x0002 ; read-write
    mov word [es:di + SFT_DEVINFO], 0x8040
    mov byte [es:di + SFT_ATTRIB], 0x00
    mov word [es:di + SFT_TIME], 0
    mov word [es:di + SFT_DATE], 0

    call fill_sft_fcbname

    jmp exit_ok

; ── 111Bh: FindFirst ────────────────────────────────────────────────────
fn_findfirst:
    call check_fn1_drive
    jc fn_chain
    call store_process_id
    call copy_fn1_to_path1

    ; Search attributes.
    push ds
    push si
    lds si, [cs:sda_ptr]
    xor ah, ah
    mov al, [si + SDA_SRCHATTR]
    mov [cs:mailbox + MBOX_ATTRIB], ax
    pop si
    pop ds

    mov al, CMD_FINDFIRST
    call do_command
    test ax, ax
    jnz fn_error_ax

    ; Copy find_data from mailbox to the SDA found dir entry / DTA.
    call copy_finddata_to_dta

    jmp exit_ok

; ── 111Ch: FindNext ─────────────────────────────────────────────────────
fn_findnext:
    ; Check if this FindNext is for our drive by examining SDB in SDA_SDBSRCH.
    push ds
    push si
    lds si, [cs:sda_ptr]
    mov al, [si + SDA_SDBSRCH]     ; SDB drive byte
    pop si
    pop ds
    and al, 0x7F                    ; Mask off network bit
    mov ah, [cs:our_drive]
    inc ah                          ; 0-based → 1-based

    cmp al, ah
    jne .not_ours

    jmp .drive_ok

.not_ours:
    jmp fn_chain

.drive_ok:

    call store_process_id

    mov al, CMD_FINDNEXT
    call do_command
    test ax, ax
    jnz fn_error_ax

    call copy_finddata_to_dta

    jmp exit_ok

; ── 111Dh: Close all files for process ──────────────────────────────────
fn_closeall:
    call store_process_id
    mov al, CMD_CLOSEALL
    call do_command
    jmp exit_ok

; ── 1121h: Seek from end ────────────────────────────────────────────────
fn_seekend:
    call get_sft
    test word [es:di + SFT_DEVINFO], 0x8000
    jz fn_chain
    mov al, [es:di + SFT_DIRSECTOR + 3]
    cmp al, 0
    je fn_chain

    ; CX:DX = signed offset from end of file.
    ; New position = file_size + CX:DX (CX:DX is typically negative or zero).
    mov ax, [es:di + SFT_SIZE]
    add ax, dx
    mov [es:di + SFT_POS], ax
    mov ax, [es:di + SFT_SIZE + 2]
    adc ax, cx
    mov [es:di + SFT_POS + 2], ax

    ; Return DX:AX = new position.
    mov dx, [es:di + SFT_POS + 2]
    mov ax, [es:di + SFT_POS]

    ; Cannot use exit_ok here — it does xor ax,ax which would clobber
    ; the seek position we just computed.  Clear CF and IRET directly.
    push bp
    mov bp, sp
    and word [bp+6], 0xFFFE   ; Clear CF
    pop bp
    iret

; ── 1122h: Process termination ──────────────────────────────────────────
fn_process_term:
    call store_process_id
    mov al, CMD_CLOSEALL
    call do_command
    jmp exit_ok

; ── 112Eh: Extended open/create ─────────────────────────────────────────
; For simplicity, treat same as regular open.
fn_extended_open:
    call check_fn1_drive
    jc fn_chain
    jmp fn_open

; ── Chain to next handler ───────────────────────────────────────────────
fn_chain:
    jmp far [cs:old_int2f]

; ── Error return ────────────────────────────────────────────────────────
fn_error_ax:
    ; AX already has DOS error code.
    jmp exit_error

; ── Helper: fill SFT FCB name from FN1 ──────────────────────────────────
; Converts FN1 "D:\PATH\FILENAME.EXT" into "FILENAMEEXT" (8+3, space-padded).
; ES:DI = SFT entry (set by caller via get_sft).
fill_sft_fcbname:
    push ax
    push bx
    push cx
    push dx
    push si
    push di
    push ds

    ; Fill FCB name area (11 bytes) with spaces.
    push es
    push di
    add di, SFT_FCBNAME
    mov cx, 11
    mov al, ' '
    rep stosb
    pop di
    pop es

    ; BX = SFT base (save DI for indexed writes).
    mov bx, di

    ; Load FN1 from SDA.
    lds si, [cs:sda_ptr]
    add si, SDA_FN1

    ; Find last backslash to isolate the filename portion.
    push si
    xor dx, dx              ; DX = 0 (offset of filename start, relative to SI)
    xor cx, cx              ; CX = current scan index
.fcb_scan:
    lodsb
    test al, al
    jz .fcb_found
    cmp al, '\'
    jne .fcb_next
    mov dx, cx
    inc dx                  ; DX = position after this backslash
.fcb_next:
    inc cx
    jmp .fcb_scan
.fcb_found:
    pop si
    add si, dx              ; DS:SI now points to the filename

    ; Copy name part (up to 8 chars before '.' or NUL) into SFT_FCBNAME+0..7.
    xor cx, cx              ; CX = char index into FCB name
.fcb_name_loop:
    lodsb
    test al, al
    jz .fcb_done
    cmp al, '.'
    je .fcb_do_ext
    cmp cl, 8
    jge .fcb_name_loop      ; Skip excess name chars
    mov di, bx
    add di, SFT_FCBNAME
    add di, cx
    mov [es:di], al
    inc cx
    jmp .fcb_name_loop

.fcb_do_ext:
    ; Copy extension (up to 3 chars) into SFT_FCBNAME+8..10.
    xor cx, cx
.fcb_ext_loop:
    lodsb
    test al, al
    jz .fcb_done
    cmp cl, 3
    jge .fcb_done
    mov di, bx
    add di, SFT_FCBNAME
    add di, 8
    add di, cx
    mov [es:di], al
    inc cx
    jmp .fcb_ext_loop

.fcb_done:
    pop ds
    pop di
    pop si
    pop dx
    pop cx
    pop bx
    pop ax
    ret

; ── copy_finddata_to_dta ─────────────────────────────────────────────────
;
; After the emulator returns from FindFirst/FindNext, the mailbox contains:
;
;   mailbox+MBOX_FINDDATA (43 bytes) — DTA-format ffblk (SDB + match data)
;   mailbox+MBOX_FOUNDDIR (32 bytes) — pre-built FOUNDDIR (FCB name, attr,
;                                       time, date, cluster=0, size)
;
; We follow the ifs_findfirst/ifs_findnext pattern exactly:
;   1. Set byte 0 = (drive + 1) WITHOUT 0x80 (match original redirector)
;   2. memcpy(DTA, ffblk, 43)
;   3. memcpy(SDA_SDB, ffblk, 21)
;   4. SDA_SDB->drive |= 0x80       — network bit on SDA copy ONLY
;   5. memcpy(SDA_FOUNDDIR, founddir, 32)
;
copy_finddata_to_dta:
    push ax
    push bx
    push cx
    push dx
    push si
    push di
    push ds
    push es
    cld

    ; ── Step 1: Fix drive byte — set 0x80 on BOTH DTA and SDA ─────────────
    ; FreeDOS does NOT copy SDA_SDBSRCH back to DTA before FindNext, so
    ; the DTA byte 0 must already have 0x80 for DOS to route FindNext
    ; through the redirector.  The original redirector sets DTA without 0x80, but that relies
    ; on a kernel behavior that FreeDOS doesn't implement.
    mov al, [cs:our_drive]
    inc al                          ; 0-based → 1-based
    or al, 0x80                     ; Set network bit
    mov [cs:mailbox + MBOX_FINDDATA], al

    ; ── Step 2: Copy all 43 bytes from mailbox to DTA ───────────────────
    les bx, [cs:sda_ptr]
    les di, [es:bx + SDA_DTA]       ; ES:DI = DTA pointer

    push cs
    pop ds
    lea si, [mailbox + MBOX_FINDDATA]
    mov cx, 43
    rep movsb                        ; DS:SI → ES:DI (43 bytes to DTA)

    ; ── Step 3: Copy first 21 bytes from mailbox to SDA_SDBSRCH ────────
    les di, [cs:sda_ptr]
    add di, SDA_SDBSRCH

    lea si, [mailbox + MBOX_FINDDATA]
    mov cx, 21
    rep movsb                        ; Copy SDB to SDA_SDBSRCH

    ; ── Step 4: Set network bit on SDA_SDBSRCH byte 0 ONLY ─────────────
    les di, [cs:sda_ptr]
    or byte [es:di + SDA_SDBSRCH], 0x80

    ; ── Step 5: Copy pre-built FOUNDDIR from mailbox to SDA_FOUNDDIR ────
    les di, [cs:sda_ptr]
    add di, SDA_FOUNDDIR

    lea si, [mailbox + MBOX_FOUNDDIR]
    mov cx, 32
    rep movsb                        ; Copy 32 bytes to SDA_FOUNDDIR

    pop es
    pop ds
    pop di
    pop si
    pop dx
    pop cx
    pop bx
    pop ax
    ret

; ========================================================================
; END OF RESIDENT CODE
; ========================================================================
end_of_resident:

; ========================================================================
; INIT CODE (discarded after TSR)
; ========================================================================

init:
    ; Print banner.
    mov ah, 0x09
    lea dx, [banner_text]
    int 0x21

    ; ── Step 1: Detect hostfs hardware ──────────────────────────────────
    in al, HOSTFS_IO_DETECT
    cmp al, 0x00
    jne .no_hardware

    ; ── Step 2: Get List of Interrupts (LoL) ────────────────────────────
    mov ah, 0x52
    int 0x21
    ; ES:BX = pointer to LoL.
    mov [lol_ptr], bx
    mov [lol_ptr + 2], es

    ; ── Step 3: Get SDA pointer ─────────────────────────────────────────
    mov ax, 0x5D06
    int 0x21
    ; DS:SI = SDA pointer.
    mov [cs:sda_ptr], si
    mov [cs:sda_ptr + 2], ds

    ; Restore DS to our segment.
    push cs
    pop ds

    ; ── Step 4: Parse command line for /X drive letter ─────────────────
    ; PSP command tail: [0x80] = length, [0x81..] = text.
    ; Scan for '/' followed by a drive letter A-Z.
    call parse_cmdline_drive    ; Returns AL = drive index, or 0xFF if none.
    mov [req_drive], al

    ; ── Step 5: Pick drive letter and set up CDS ────────────────────────
    ; Get CDS array: [LoL+16h] = DWORD pointer, [LoL+21h] = BYTE count.
    les bx, [lol_ptr]
    mov cl, [es:bx + 0x21]     ; CDS count (LASTDRIVE)
    les bx, [es:bx + 0x16]     ; ES:BX = CDS array

    ; If a specific drive was requested, try that first.
    mov al, [req_drive]
    cmp al, 0xFF
    je .auto_drive

    ; Requested drive -- check it is within LASTDRIVE range.
    cmp al, cl
    jge .no_drive
    jmp .try_drive

.auto_drive:
    ; Find first available drive starting from D: (index 3).
    mov al, 3                   ; Start at D:
.find_drive:
    cmp al, cl
    jge .no_drive

.try_drive:
    ; Calculate CDS entry address: ES:BX + AL * 88
    push ax
    xor ah, ah
    mov dx, CDS_SIZE
    mul dx                      ; AX = offset
    mov di, bx
    add di, ax
    pop ax

    ; Check if this CDS entry is unused (flags == 0).
    test word [es:di + CDS_FLAGS], 0xC000
    jz .found_drive

    ; If a specific drive was requested and it's taken, fail.
    cmp byte [req_drive], 0xFF
    jne .drive_in_use

    inc al
    jmp .find_drive

.found_drive:
    ; AL = drive number, ES:DI = CDS entry.
    mov [our_drive], al

    ; Save CDS pointer.
    mov [our_cds], di
    mov [our_cds + 2], es

    ; Set CDS path to "D:\" (our drive letter).
    add al, 'A'
    mov [es:di + CDS_PATH], al
    mov byte [es:di + CDS_PATH + 1], ':'
    mov byte [es:di + CDS_PATH + 2], '\'
    mov byte [es:di + CDS_PATH + 3], 0

    ; Set CDS flags: NETWORK | PHYSICAL.
    mov word [es:di + CDS_FLAGS], CDS_FLAG_NET | CDS_FLAG_PHYS

    ; Set backslash offset = 2 (points to the '\' in "D:\").
    mov word [es:di + CDS_BSOFF], 2

    ; ── Step 6: Hook INT 2Fh ────────────────────────────────────────────
    ; Save old handler.
    mov ax, 0x352F
    int 0x21
    ; ES:BX = old handler.
    mov [old_int2f], bx
    mov [old_int2f + 2], es

    ; Set new handler.
    mov ax, 0x252F
    lea dx, [int2f_handler]
    int 0x21

    ; ── Step 7: Print success message and go TSR ────────────────────────
    ; Print the drive letter.
    mov al, [our_drive]
    add al, 'A'
    mov [drive_letter_text], al

    mov ah, 0x09
    lea dx, [installed_text]
    int 0x21

    ; Terminate and stay resident.
    ; Resident size in paragraphs = (end_of_resident - start + 256 + 15) >> 4
    mov ax, 0x3100
    mov dx, (end_of_resident - start + 256 + 15) >> 4
    int 0x21

.no_hardware:
    mov ah, 0x09
    lea dx, [no_hw_text]
    int 0x21
    mov ax, 0x4C01          ; Exit with error code 1.
    int 0x21

.no_drive:
    mov ah, 0x09
    lea dx, [no_drive_text]
    int 0x21
    mov ax, 0x4C02          ; Exit with error code 2.
    int 0x21

.drive_in_use:
    mov al, [req_drive]
    add al, 'A'
    mov [inuse_letter_text], al
    mov ah, 0x09
    lea dx, [drive_inuse_text]
    int 0x21
    mov ax, 0x4C03          ; Exit with error code 3.
    int 0x21

; ── parse_cmdline_drive ─────────────────────────────────────────────────
; Scan PSP command tail for /X where X is A-Z.
; Returns AL = drive index (0=A .. 25=Z), or 0xFF if no match.
parse_cmdline_drive:
    push si
    push cx

    mov si, 0x81            ; PSP command tail starts at offset 0x81.
    xor ch, ch
    mov cl, [0x80]          ; Command tail length.
    test cl, cl
    jz .pcl_none

.pcl_scan:
    lodsb
    cmp al, '/'
    je .pcl_got_slash
    dec cl
    jnz .pcl_scan
    jmp .pcl_none

.pcl_got_slash:
    dec cl
    jz .pcl_none            ; '/' was the last character.
    lodsb
    ; Convert lowercase to uppercase.
    cmp al, 'a'
    jb .pcl_check
    cmp al, 'z'
    ja .pcl_check
    sub al, 0x20
.pcl_check:
    cmp al, 'A'
    jb .pcl_scan_next
    cmp al, 'Z'
    ja .pcl_scan_next
    sub al, 'A'             ; AL = drive index 0..25.
    jmp .pcl_done

.pcl_scan_next:
    dec cl
    jnz .pcl_scan
.pcl_none:
    mov al, 0xFF
.pcl_done:
    pop cx
    pop si
    ret

; ── Init data (discarded after TSR) ─────────────────────────────────────

banner_text:
    db 'VirtualXT HostFS Driver v0.2.0', 0x0D, 0x0A, '$'

installed_text:
    db 0x0D, 0x0A, 'Installed on drive '
drive_letter_text:
    db 'D', ':', '\', 0x0D, 0x0A, '$'

no_hw_text:
    db 0x0D, 0x0A, 'Error: HostFS hardware not detected.', 0x0D, 0x0A
    db 'Make sure the hostfs module is loaded.', 0x0D, 0x0A, '$'

no_drive_text:
    db 0x0D, 0x0A, 'Error: No available drive letter found.', 0x0D, 0x0A, '$'

drive_inuse_text:
    db 0x0D, 0x0A, 'Error: Drive '
inuse_letter_text:
    db 'Z', ': is already in use.', 0x0D, 0x0A, '$'
