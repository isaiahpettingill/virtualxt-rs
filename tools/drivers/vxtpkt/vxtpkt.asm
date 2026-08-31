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

cpu 186
org 256

%define VERSION '0.0.1'
%define DEBUG out 0xB3, al

start:
    jmp init

int0E_handler:
	pusha

	DEBUG

	; Get callback parameters es:di, bx and cx
	mov ah, 0xFE
	out 0xB2, al

	; Store callback
	mov word [cs:callback+2], es
	mov word [cs:callback], di

	DEBUG

	; Get buffer from application.
	mov ax, 0
	call far [cs:callback]

	DEBUG

	; Do the copy to es:di buffer.
	; This call alters ds, es and si unless the buffer is discarded.
	mov ah, 0xFF
	out 0xB2, al

	DEBUG

	; If es:di == 0 we should discard the buffer.
	mov ax, es
	cmp ax, 0
	jne .deliver
	cmp di, 0
	jne .deliver
	jmp .discard

.deliver:
	DEBUG

	; Send the buffer.
	mov ax, 1
	call far [cs:callback]

	DEBUG

.discard:
	mov	al, 0x20	; Load nonspecific EOI value (0x20) into register al
	out	0x20, al	; Write EOI to PIC (port 0x20)

	popa
	iret

int60_handler:
	; This is the required signature of a packet driver.
	; Reference: http://crynwr.com/packet_driver.html
	jmp short .handler
	nop
	db 'PKT DRVR', 0

.handler:
	cmp ah, 1			; driver_info
	jne .exec_command
	mov bx, cs
	mov ds, bx
	lea si, name_text	; Copy name here for simplicity.

.exec_command:
    out 0xB2, al
	iret

name_text:
    db 'VirtualXT Packet Driver', 0

callback:
	dw 0, 0

; ---------------------------------------------------------------------
end_of_resident:

init:
	; Print copyright text.
    lea dx, copy_text
    mov ax, 0x900
    int 0x21

	; Check if network module is loaded.
    in al, 0xB2
    cmp al, 0
    jne .no_network

	; Install our handlers.
    mov ax, 0x2560
    mov dx, int60_handler
    int 0x21

    mov ax, 0x250E ; IRQ 6
    mov dx, int0E_handler
    int 0x21

    lea dx, driver_installed_text
    mov ax, 0x900
    int 0x21

    ; Terminate and stay resident.
    mov ax, 0x3100
    mov dx, (end_of_resident - start + 256 + 15) >> 4
    int 0x21

.no_network:

    lea dx, driver_not_installed_text
    mov ax, 0x900
    int 0x21

    ; DOS "terminate" function.
    mov ah, 0x4C
    int 0x21

copy_text:
    db 'VirtualXT Packet Driver v ', VERSION, 0xA, 0xD
    db 'Copyright (c) 2019-2024 Andreas T Jonsson', 0xA, 0xD, '$'

driver_installed_text:
    db 0xA, 'Driver installed!', 0xA, 0xD, '$'

driver_not_installed_text:
    db 0xA, 'Error! Could not find virtual network card.', 0xA, 0xD
    db 'Make sure the network module is loaded.', 0xA, 0xD, '$'
