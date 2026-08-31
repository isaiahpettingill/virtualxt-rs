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

cpu 8086
org 0

db 0x55             ; The BIOS...
db 0xAA             ; Signature!
db 0x4              ; We're a 2k ROM(4*512 bytes)
jmp short init

init:
    pushf
    cli         ; We don't want to be interrupted now!

    call install_handlers

    popf
    retf

int_13_handler:
    out 0xB1, al

.poll:
    in al, 0xB1
    test al, 0x80
    jnz .poll

    push bx
    in al, 0xB2
    mov bl, al
    in al, 0xB3
    mov ah, al
    mov al, bl
    pop bx

    push ax
    pushf
    pop ax
    push bp
    mov bp, sp
    mov [bp+8], ax
    pop bp

    pop ax

    iret

int_19_handler:
    push bp
    mov bp, sp
    mov word [bp+4], 0
    mov word [bp+2], 0x7C00
    pop bp

    out 0xB0, al

.poll:
    in al, 0xB1
    test al, 0x80
    jnz .poll

    iret

install_handlers:
    push ds
    push ax

    mov ax,0
    mov ds,ax   ; Point DS to the IVT

    ; Set up our own vectors!
    mov word [INT_13_OFFSET], int_13_handler
    mov [INT_13_OFFSET+2], cs
    
    mov word [INT_19_OFFSET], int_19_handler
    mov [INT_19_OFFSET+2], cs
    
    ; Update equipment word to reflect virtual floppy controller.
    mov ax, 0x40 		; BDA
    mov ds, ax
    mov ax, [ds:0x10]	; Read equipment word.
	and ax, 0xFF3E 		; Clear floppy bits (bit 0, bits 6-7), preserve rest.
	or ax, 0x0001 		; 1 floppy drive present (count=00 in bits 6-7).
	mov [ds:0x10], ax	; Write new equipment word.
	
    pop ax
    pop ds
    ret

;;;;;;;;;;;;;;;;;; Data ;;;;;;;;;;;;;;;;;;

INT_13_OFFSET  equ 0x4C
INT_19_OFFSET  equ 0x64

db 'VXTX - VirtualXT BIOS Extensions', 0xA
db 'This work is licensed under the zlib license.', 0

times 0x7FF-($-$$) db 0
checksum db 0
