; Copyright (c) 2026 Andreas T Jonsson <mail@andreasjonsson.se>. All rights reserved.
;
; EGA BIOS option ROM for VirtualXT.

cpu 8086
bits 16
org 0


;---------------------------------------------------------------------------------------------------
; EGA BIOS option ROM.
; Implements INT 10h services, mode setup, palette handling, cursor/page helpers,
; planar graphics access, and font loading for the EGA adapter.
;---------------------------------------------------------------------------------------------------

%macro srload 1
    mov	%1, dx
%endmacro

%macro srload 2
%ifidni %2, 0
    xor	dx, dx
%else
    mov	dx, %2
%endif
    mov	%1, dx
%endmacro

int5_ptr	equ 0x14
video	equ 0x40
ext_ptr	equ 0x7C
planar_video	equ 0x108
grx_set	equ 0x10C
cursor_posn	equ 0x450
save_ptr	equ 0x4A8
equip_low_addr	equ 0x410
%define equip_low byte [equip_low_addr]
equip_flag_addr	equ 0x410
%define equip_flag word [equip_flag_addr]
crt_mode_addr	equ 0x449
%define crt_mode byte [crt_mode_addr]
crt_cols_addr	equ 0x44A
%define crt_cols word [crt_cols_addr]
crt_len_addr	equ 0x44C
%define crt_len word [crt_len_addr]
crt_start_addr	equ 0x44E
%define crt_start word [crt_start_addr]
cursor_mode_addr	equ 0x460
%define cursor_mode word [cursor_mode_addr]
active_page_addr	equ 0x462
%define active_page byte [active_page_addr]
addr_6845_addr	equ 0x463
%define addr_6845 word [addr_6845_addr]
crt_mode_set_addr	equ 0x465
%define crt_mode_set byte [crt_mode_set_addr]
crt_palette_addr	equ 0x466
%define crt_palette byte [crt_palette_addr]
reset_flag_addr	equ 0x472
%define reset_flag word [reset_flag_addr]
rows_addr	equ 0x484
%define rows byte [rows_addr]
points_addr	equ 0x485
%define points word [points_addr]
info_addr	equ 0x487
%define info byte [info_addr]
info_3_addr	equ 0x488
%define info_3 byte [info_3_addr]
status_byte_addr	equ 0x500
%define status_byte byte [status_byte_addr]

port_b	equ 61h
timer	equ 40h
seq_addr	equ 0C4h
seq_data	equ 0C5h
crtc_addr	equ 0D4h
crtc_addr_b	equ 0B4h
crtc_data	equ 0D5h
graph_1_pos	equ 0CCh
graph_2_pos	equ 0CAh
graph_addr	equ 0CEh
graph_data	equ 0CFh
misc_output	equ 0C2h
in_stat_0	equ 0C2h
input_status_b	equ 0BAh
input_status	equ 0DAh
attr_read	equ 0DAh
attr_write	equ 0C0h

s_reset	equ 00h
s_clock	equ 01h
s_map	equ 02h
s_cgen	equ 03h
s_mem	equ 04h
c_hrz_tot	equ 00h
c_hrz_dsp	equ 01h
c_strt_hrz_blk	equ 02h
c_end_hrz_blk	equ 03h
c_strt_hrz_syn	equ 04h
c_end_hrz_syn	equ 05h
c_vrt_tot	equ 06h
c_overflow	equ 07h
c_pre_row	equ 08h
c_max_scan_ln	equ 09h
c_crsr_start	equ 0Ah
c_crsr_eno	equ 0Bh
c_strt_hgh	equ 0Ch
c_strt_low	equ 0Dh
c_crsr_loc_hgh	equ 0Eh
c_crsr_loc_low	equ 0Fh
c_vrt_syn_strt	equ 10h
c_lght_pen_hgh	equ 10h
c_vrt_syn_end	equ 11h
c_lght_pen_low	equ 11h
c_vrt_dsp_end	equ 12h
c_offset	equ 13h
c_underln_loc	equ 14h
c_strt_vrt_blk	equ 15h
c_end_vrt_blk	equ 16h
c_mode_cntl	equ 17h
c_ln_comp	equ 18h
g_set_reset	equ 00h
g_enbl_set	equ 01h
g_clr_comp	equ 02h
g_data_rot	equ 03h
g_read_map	equ 04h
g_modc	equ 05h
g_misc	equ 06h
g_color	equ 07h
g_bit_mask	equ 08h
p_mode	equ 10h
p_oversc	equ 11h
p_cplane	equ 12h
p_hpel	equ 13h



    org 0h
    db	055h                ; signature
    db	0AAh                ; bytes
    db	020h                ; length indicator

;--- Option ROM header and POST entry

; Switch settings select primary/secondary display and color/mono/enhanced mode.

;--- Setup routine

video_setup:
    jmp short l1
    db	'2400'
    db	'6277356 (C)COPYRIGHT IBM 1984'




    db	'9/13/84'


;--- Set up video vectors

l1:
    mov	dh,3
    mov	dl,input_status
    in	al,dx
    mov	dl,input_status_b
    in	al,dx
    mov	dl,attr_write
    mov	al,0
    out	dx,al

    srload	ds,0
    cli
    mov	word [video],combo_video
    mov	word [video+2], cs
    mov	word [planar_video],0F065h
    mov	word [planar_video+2],0F000h
    mov	word [save_ptr],save_tbl
    mov	word [save_ptr+2], cs
    mov	word [ext_ptr], int_1f_1
    mov	word [ext_ptr+2], cs
    mov	word [grx_set], cgddot
    mov	word [grx_set+2], cs
    sti
    
;--- POST for combo video card

    mov	info,00000100B
    call	rd_sws
    mov	info_3,bl
    call	f_bts
    or	info_3,al
    mov	bl,info_3
    call	mk_env
    jmp	post
skip:
    retf


por_1:
    out	dx,al
    push	ax
    pop	ax
    in	al,dx
    and	al,010h
    shr	al,1
    ret

;--- Read card switch settings via misc output port

rd_sws:
    mov	dh,3
    mov	dl,misc_output
    mov	al,1
    out	dx,al

    mov	al,0Dh
    call	por_1
    shr	al,1
    shr	al,1
    shr	al,1
    mov	bl,al

    mov	al,9
    call	por_1
    shr	al,1
    shr	al,1
    or	bl,al

    mov	al,5
    call	por_1
    shr	al,1
    or	bl,al

    mov	al,1
    call	por_1
    or	bl,al

    and	bl,0Fh
    ret

;--- Read feature bits from daughter card

f_bts:
    mov	dh,3
    mov	dl,0BAh
    mov	al,1
    out	dx,al
    mov	dl,0DAh
    out	dx,al
    mov	dl,in_stat_0
    in	al,dx                ; read feature bits
    and	al,060h
    shr	al,1
    mov	bl,al
    mov	dl,0BAh
    mov	al,2
    out	dx,al
    mov	dl,0DAh
    out	dx,al
    mov	dl,in_stat_0
    in	al,dx                ; read feature bits
    and	al,060h
    shl	al,1
    or	al,bl
    ret

;--- Establish video environment from switch settings

mk_env:
    sub	bh,bh
    and	bl,0Fh
    sal	bx,1
    push	dx
    mov	dh,3
    mov	ah,dh
    pop	dx
    and	ah,1
    inc	ah
    not	ah
    jmp	word [cs:bx + t5]

save_tbl:
    dw	video_parms        ; parms
    dw	0C000h                ; parms
    dw	0                ; pal save area
    dw	0                ; pal save area
    dw	0                ; alpha tables
    dw	0                ; alpha tables
    dw	0                ; graphics tables
    dw	0                ; graphics tables

    dw	0
    dw	0
    dw	0
    dw	0
    dw	0
    dw	0
    
t5:
    dw	pst_0
    dw	pst_1
    dw	pst_2
    dw	pst_3
    dw	pst_4
    dw	pst_5
    dw	pst_6
    dw	pst_7

    dw	pst_8
    dw	pst_9
    dw	pst_a
    dw	pst_b
    dw	pst_out
    dw	pst_out
    dw	pst_out
    dw	pst_out

env_x:
    and	equip_low,0CFh
    or	equip_low,010h
    mov	ax,1h
    int	10h
    ; This temporary 40x25 POST helper mode can briefly become visible in the
    ; emulator. Hide the cursor here; the final mode-set path restores it.
    mov	ah,1
    mov	cx,2000h
    int	10h
    ret

env_0:
    and	equip_low,0CFh
    or	equip_low,020h
    mov	ax,03h
    int	10h
    ret

env_3:
    or	equip_low,030h
    mov	ax,07h
    int	10h
    ret


pst_0:
    and	info,ah
    call	env_x
    call	env_3
    ret
pst_1:
pst_2:
    and	info,ah
    call	env_0
    call	env_3
    ret
pst_3:
    and	info,ah
    call	env_0
    call	env_3
    ret
pst_4:
    mov	dh,3
    mov	dl,misc_output
    mov	al,0
    out	dx,al
    not	ah
    or	info,ah
    call	env_3
    call	env_x
    ret
pst_5:
    mov	dh,3
    mov	dl,misc_output
    mov	al,0
    out	dx,al
    not	ah
    or	info,ah
    call	env_3
    call	env_0
    ret
pst_6:
    and	info,ah
    call	env_3
    call	env_x
    ret
pst_7:
pst_8:
    and	info,ah
    call	env_3
    call	env_0
    ret
pst_9:
    and	info,ah
    call	env_3
    call	env_0
    ret
pst_a:
    mov	dh,3
    mov	dl,misc_output
    mov	al,0
    out	dx,al
    not	ah
    or	info,ah
    call	env_x
    call	env_3
    ret
pst_b:
    mov	dh,3
    mov	dl,misc_output
    mov	al,0
    out	dx,al
    not	ah
    or	info,ah
    call	env_0
    call	env_3
pst_out:
    ret

;--- Probe the CRTC by writing and reading the cursor register.
cd_presence_tst:
    push	bx            ; save BX.
    mov	bx,07Fh            ; test cursor value.
    mov	di,bx
    push	ax            ; save port address.
    call	rd_cursor        ;
    mov	si,ax            ; save original value.
    pop	ax            ; restore port address.
    push	ax            ; save port address.
    call	wr_cursor        ; write cursor value.
    pop	ax            ; restore port address.
    push	ax            ; save port address.
    call	rd_cursor        ; read it back.
    cmp	ax,di            ; same value?
    pop	ax
    jnz	not_present        ; exit if not equal
    jmp	tst_ex
not_present:
    xor	ax,ax            ; mark not present.
    pop	bx
    ret
tst_ex:
    mov	ax,1            ; mark present.
    pop	bx            ; restore BX.
    ret

;--- Read cursor address from the CRTC into AX.
rd_cursor:
    push	dx            ; save DX.
    mov	dx,ax
    mov	al,c_crsr_loc_hgh
    out	dx,al
    inc	dx
    in	al,dx
    pop	dx
    ret

;--- Write cursor address from AX to the CRTC.
wr_cursor:
    push	ax
    push	dx
    mov	dx,ax
    mov	ah,c_crsr_loc_hgh    ; cursor high register.
    mov	al,07Fh            ; test value.
    call	out_dx
    pop	dx
    pop	ax
    ret

post:
;--- POST: initialize CRTC, test video RAM, and check sync timing.
    call	dds
    test	info,2
    jnz	color_presence_tst
    mov	ax,03B4h
    call	cd_presence_tst
    cmp	ax,1
    je	cont1
    jmp	pod14
cont1:
    mov	ah,30h            ; monochrome card installed.
    jmp	short over
color_presence_tst:
    mov	ax,03D4h
    call	cd_presence_tst
    cmp	ax,1
    je	cont2
    jmp	pod14
cont2:
    mov	ah,20h            ; color card installed.
over:
    push	ax            ; save selection.
    mov	bx,0B000h        ; monochrome video RAM base.
    mov	dx,3B8h            ; monochrome mode control.
    mov	cx,4096            ; monochrome RAM byte count.
    mov	al,1            ; monochrome mode value.
    cmp	ah,30h            ; monochrome card attached?
    je	e9            ; test video RAM.
    mov	bh,0B8h            ; color video RAM base.
    mov	dl,0D8h            ; color mode control.
    mov	ch,40h            ; color RAM byte count.
    dec	al            ; color mode value.
e9:	; test_video_stg:
    out	dx,al            ; disable video output.

    mov	bp,ds:reset_flag    ; warm-start flag.

    cmp	bp,1234h        ; keyboard-reset warm start?
    mov	es,bx            ; point ES at video RAM.
    je	e10            ; skip the RAM test.
    mov	ds,bx            ; point DS at video RAM.
    call	stgtst_cnt        ; test video RAM.
    jne	e17            ; beep on failure.
;--- Draw a marker bar and check video/HSYNC transitions.
e10:
    pop	ax            ; restore video sense bits.
    push	ax            ; save them again.
    mov	ax,7020h        ; reverse-video blanks.
    sub	di,di            ; start at offset zero.
    mov	cx,40            ; marker width.
    rep stosw            ; draw the marker bar.
;--- Check video-enable and horizontal-sync transitions.
    pop	ax            ; restore video sense bits.
    push	ax            ; save them again.
    cmp	ah,30h            ; monochrome card attached?
    mov	dx,03BAh        ; monochrome status port.
    je	e11            ; use that port.
    mov	dl,0DAh            ; color status port.
e11:	; line_tst:
    mov	ah,8
e12:	; ofloop_cnt
    sub	cx,cx
e13:
    in	al,dx            ; read CRT status.
    and	al,ah            ; check the selected line bit.
    jnz	e14            ; wait for it to drop.
    loop	e13            ; keep polling.
    jmp	short e17        ; timed out.
e14:
    sub	cx,cx
e15:
    in	al,dx            ; read CRT status.
    and	al,ah            ; check the selected line bit.
    jz	e16            ; move to the next bit.
    loop	e15            ; keep polling.
e17:	;  crt_err
    mov	dx,102h
    call	err_beep        ; signal the error.
    jmp	short e18
e16:	; nxt_line
    mov	cl,3            ; move to the next status bit.
    shr	ah,cl
    jnz	e12            ; check the next line.
e18:	;  display_cursor:
    pop	ax            ; restore video sense bits.
    jmp short pod14

;--- Read/write test for video RAM. ZF=1 on success, AL=0 on failure.
stgtst:
    mov	cx,4000h        ; test one 16 KB block.
stgtst_cnt:
    cld	; scan forward.
    mov	bx,cx            ; save byte count.
    mov	ax,0AAAAh        ; first test pattern.
    mov	dx,0FF55h        ; alternate patterns.
    sub	di,di            ; start at ES:0.
    rep stosb            ; fill the block.
c3:	;  stg01
    dec	di            ; point at the last byte.
    std	; scan backward.
c4:
    mov	si,di
    mov	cx,bx            ; reload byte count.
c5:	; inner test loop.
    lodsb	; read previous byte.
    xor	al,ah            ; expected value?
    jne	c7            ; no.
    mov	al,dl            ; next test pattern.
    stosb	; store replacement value.
    loop	c5            ; continue.

    and	ah,ah            ; final zero-pattern pass?
    jz	c6x            ; return success.
    mov	ah,al            ; next compare value.
    xchg	dh,dl            ; advance the pattern.
    and	ah,ah            ; zero-pattern read pass?
    jnz	c6            ; continue.
    mov	dl,ah            ; final read value is zero.
    jmp	c3            ; make the last backward pass.
c6:
    cld	; scan forward.
    inc	di            ; move back to the start.
    jz	c4            ; forward pass.
    dec	di            ; adjust pointer.
    jmp	c3            ; backward pass.
c6x:
    mov	al,000h            ; success.
c7:
    cld	; leave DF clear.
    ret

;--- CRT timing test: vertical sync, display enable, and RGBI dot checks.

max_vert_color	equ	0A0ACh            ; max vertical period.
                        ;  nominal +10%.
min_vert_color	equ	0C460h            ; min vertical period.
                        ;  nominal -10%.
cenab_per_frame	equ	200            ; enables per color frame.
max_vert_mono	equ	08D99h            ; max vertical period.
                        ;  nominal +10%.
min_vert_mono	equ	0B862h            ; min vertical period.
                        ;  nominal -10%.
eenab_per_frame	equ	350            ; enables per enhanced frame.
menab_per_frame	equ	350            ; enables per mono frame.

tim_ctl	equ	043h            ; 8253 timer control port.
timer0	equ	040h            ; 8253 timer 0 port.

pod14:
    sub	sp,0Ah                ; reserve five words.
    mov	bp,sp                ; scratch-pad base.

    call	dds
    mov	al,00110000B            ; put timer 0 in mode 0.

    out	tim_ctl,al
    mov	al,00h
    out	timer0,al            ; send the first byte.
    test	info,2
    jz	color_ega_v
    call	env_3                ; set monochrome environment.
    mov	word [bp+2],menab_per_frame ; expected enables per frame.
    mov	word [bp+4],max_vert_mono    ; max vertical period.
    mov	word [bp+6],min_vert_mono    ; min vertical period.
    mov	dl,crtc_addr_b            ; monochrome CRTC.
    mov	ah,c_hrz_dsp            ; horizontal display register.
    mov	al,27h                ; force 40 columns.
    call	out_dx
    mov	dl,input_status_b        ; 3ba
    jmp short common_lbl
color_ega_v:
    call	env_x                ; set 40x25 color mode.
    call	brst_det            ; enhanced mode?
    jnc	color_v                ; no.
    mov	dl,crtc_addr            ; enhanced-only path.
    mov	ah,1                ; horizontal display end.
    mov	al,20                ; temporary test value.
    call	out_dx
    mov	word [bp+2],eenab_per_frame ; expected enables per frame.
    jmp	brst_color_v
color_v:

    mov	word [bp+2],cenab_per_frame ; expected enables per frame.
brst_color_v:
    mov	word [bp+4],max_vert_color    ; max vertical period.
    mov	word [bp+6],min_vert_color    ; min vertical period.
    mov	dl,input_status            ; video attribute status.
common_lbl:
    mov	ax,0500h            ; select video page 0.
    int	10h
    sub	cx,cx

pod14_1:
    in	al,dx                ; read status.
    test	al,00001000B            ; vertical active yet?
    jne	pod14_2                ; yes.
    loop	pod14_1                ; keep polling.
    mov	bl,00                ; timed out.
    jmp	pod14_err            ; no vertical.

pod14_2:
    mov	al,0
    out	timer0,al            ; send the second byte.
    sub	bx,bx                ; enable counter.
    xor	cx,cx
pod14_25:
    in	al,dx                ; read status.
    test	al,00001000B            ; vertical still active?
    jz	pod14_3                ; no.
    loop	pod14_25            ; keep polling.
    mov	bl,01h                ; timed out.
    jmp	pod14_err            ; vertical stuck on.

pod14_3:
    sub	cx,cx
pod14_4:
    in	al,dx                ; read status.
    test	al,00000001B            ; enable active yet?
    je	pod14_5                ; yes.
    test	al,00001000B            ; vertical active again?
    jne	pod14_75            ; yes.
    loop	pod14_4                ; keep polling.
    mov	bl,02h
    jmp	pod14_err            ; enable stuck off.
pod14_4a:
    mov	bl,03h
    jmp	pod14_err            ; vertical stuck on.
pod14_4b:
    mov	bl,04h
    jmp	pod14_err            ; enable stuck on.

pod14_5:
    test	al,00001000B            ; vertical off?
    jnz	pod14_4a            ; no.
pod14_6:
    in	al,dx                ; read status.
    test	al,00000001B            ; enable off yet?
    loope	pod14_6                ; keep polling.
    jcxz	pod14_4b            ; still low.
pod14_7:
    inc	bx                ; bump enable counter.
    jz	pod14_75                ; wrapped unexpectedly.
    test	al,00001000B            ; did vertical end it?
    jz	pod14_3                ; no, look for another toggle.
pod14_75:
    mov	al,00                ; latch timer 0.
    out	tim_ctl,al
    cmp	bx,word [bp+2]        ; expected enables between verticals?
    je	pod14_8
    mov	bl,05h
    jmp	short pod14_err
pod14_8:
    in	al,timer0            ; read timer low byte.
    mov	ah,al                ; save it.
    nop
    in	al,timer0            ; read timer high byte.
    xchg	ah,al
    nop
    nop
    cmp	ax,word [bp+4]        ; within the max period?
    jge	pod14_9
    mov	bl,06h
    jmp	short pod14_err
pod14_9:
    cmp	ax,word [bp+6]        ; within the min period?
    jle	pod14_10
    mov	bl,07h
    jmp	short pod14_err

;--- Verify the status-muxed RGBI dots after timing checks pass.
pod14_10:
    mov	ax,09DBh            ; write blank characters.
    mov	bx,000Fh            ; page 0, reverse video, bright.
    mov	cx,80                ; eighty characters.
    int	10h
    in	al,dx
    push	dx                ; save status-port address.
    mov	dl,attr_write            ; attribute write port.
    mov	ah,0Fh                ; palette register f.
    mov	al,03Fh                ; test value.
    call	out_dx                ; select status mux.
    mov	ax,0Fh                ; start with blue dots.
    pop	dx
pod14_13:
    push	ax                ; save dot selector.
    push	dx                ; save status-port address.
    mov	dl,attr_write            ; attribute write port.
    mov	ah,32h                ; color plane enable.
    call	out_dx                ; select status mux.
    pop	dx                ; restore status-port address.
    pop	ax
    sub	cx,cx
pod14_14:
    in	al,dx                ; read status.
    test	al,00110000B            ; dot visible?
    jnz	pod14_15            ; yes.
    loop	pod14_14            ; keep polling.
    mov	bl,10h
    or	bl,ah                ; include the dot index.
    jmp	pod14_err            ; dot never came on.
pod14_15:
    sub	cx,cx
pod14_16:
    in	al,dx                ; read status.
    test	al,00110000B            ; dot still on?
    je	pod14_17            ; no.
    loop	pod14_16            ; keep waiting.
    mov	bl,20h
    or	bl,ah                ; include the dot index.
    jmp	short pod14_err

pod14_17:
    inc	ah
    cmp	ah,030h                ; all three dots done?
    je	pod14_18
    or	ah,0Fh                ; make 0fh, 1fh, 2fh.
    mov	al,ah
    jmp	pod14_13            ; check the next dot.
pod14_err:
    mov	cx,6
    mov	dh,01h			    ; one long beep.
    mov	dl,bl			    ; short beep count = error code.
    call	err_beep
    add	sp,0Ah                ; release scratch space.
    mov	al,00110110B            ; reinit timer 0.
    out	tim_ctl,al
    sub	al,al
    out	timer0,al
    nop
    nop
    out	timer0,al
    mov	bp,1
    jmp	skip
pod14_18:
    call	dds
    mov	ax,0500h            ; select video page 0.
    int	10h
    mov	al,00110110B            ; reinit timer 0.
    out	tim_ctl,al
    sub	al,al
    out	timer0,al
    nop
    nop
    out	timer0,al
    add	sp,0Ah                ; release scratch space.
    mov	bp,0                ; clear BP.

mem_test:
    push	ds
    call	dds
    test	info,2
    jz	d_color_m
    or	equip_low,030h
    mov	ax,0Fh
    or	info,060h
    mov	ax,0Fh
    jmp	short d_out_m
d_color_m:
    and	equip_low,0CFh
    or	equip_low,020h
    mov	ax,0Eh                ; internal color mode.
d_out_m:	; test in color.
    int	10h
    sub	sp,6                ; reserve three words.
    mov	bp,sp                ; scratch-pad base.
    mov	ax,0A000h            ; buffer segment.
    mov	ds,ax                ; point DS at it.
    mov	es,ax                ; point ES at it.
    mov	word [bp+2],0        ; clear total-good count.
    mov	word [bp+4],0        ; clear current size.
    mov	dh,3
    mov	dl,seq_addr
    mov	ax,0201h
    call	out_dx
    mov	dl,graph_addr            ; read-map select port.
    mov	ax,0400h
    call	out_dx
    push	dx
    mov	dl,attr_read            ; prime attribute logic.
    in	al,dx
    mov	dl,attr_write            ; attribute write port.
    mov	ax,3200h
    call	out_dx
    call	how_big                ; probe memory size.
    cmp	ah,0
    jz	aa1
    jmp	ega_mem_error
aa1:
    call	memory_ok            ; test it.
    cmp	ah,0
    jz	aa2
    jmp	ega_mem_error
aa2:
    pop	dx
    mov	dl,seq_addr
    mov	ax,0202h
    call	out_dx
    mov	dl,graph_addr            ; address of read map
    mov	ax,0401h
    call	out_dx
    push	dx
    mov	dl,attr_read            ; set up attribute
    in	al,dx
    mov	dl,attr_write            ; attribute write address
    mov	ax,3200h
    call	out_dx
    mov	word [bp+4],0        ; initialize
    call	how_big                ; go find amount of memory
    cmp	ah,0
    jz	aa3
    jmp	ega_mem_error
aa3:
    call	memory_ok            ; go test it
    cmp	ah,0
    jz	aa4
    jmp	ega_mem_error
aa4:
    pop	dx
    mov	dl,seq_addr
    mov	ax,0204h
    call	out_dx
    push	dx
    mov	dl,graph_addr            ; address of read map
    mov	ax,0402h
    call	out_dx
    mov	dl,attr_read            ; set up attribute
    in	al,dx
    mov	dl,attr_write            ; attribute write address
    mov	ax,3200h
    call	out_dx
    mov	word [bp+4],0        ; initialize
    call	how_big                ; go find amount of memory
    cmp	ah,0
    jz	aa5
    jmp	ega_mem_error
aa5:
    call	memory_ok            ; go test it
    cmp	ah,0
    jz	aa6
    jmp	ega_mem_error
aa6:
    pop	dx
    mov	dl,seq_addr
    mov	ax,0208h
    call	out_dx
    mov	dl,graph_addr            ; address of read map
    mov	ax,0403h
    call	out_dx
    push	dx
    mov	dl,attr_read            ; set up attribute
    in	al,dx
    mov	dl,attr_write            ; attribute write address
    mov	ax,3200h
    call	out_dx
    mov	word [bp+4],0        ; initialize
    call	how_big                ; go find amount of memory
    cmp	ah,0
    jnz	ega_mem_error
    call	memory_ok            ; go test it
    cmp	ah,0
    jnz	ega_mem_error
    push	bp                ; save scratch pad pointer
    mov	bp,0                ; reset BP for XT
ega_mem_exit:
    pop	si                ; restore
    pop	dx
    call	dds                ; set data segment
    mov	bx,word [ss:si+2]        ; get EGA memory size
    mov	cl,06h                ; divide by 64 to get
    shr	bx,cl                ;  number of 64kb blocks
    dec	bx
    mov	cl,05h
    shl	bx,cl
    and	bl,01100000B            ; isolate bits 5 and 6

    and	info,10011111B

    or	info,bl

    or	info,00000100B            ; 04h  set 3xx active
    mov	bl,info_3
    call	mk_env
    add	sp,6                ; restore stack
    pop	ds
    jmp	skip                ; go to end
ega_mem_error:
    mov	dx,0103h            ; one long and three short
    call	err_beep
    push	bp                ; save scratch pad pointer
    mov	bp,1                ; indicate error for XT
    jmp	ega_mem_exit

;--- Accumulate the amount of video memory that passed the storage test.

memory_ok:
    mov	bx,0A000h            ; buffer segment.
    mov	ds,bx                ; point DS at it.
    mov	es,bx
    mov	ax,word [bp+4]        ; 32k-word count.
    mov	ch,al                ; buffer size to test.
    sub	cl,cl                ; clear low count byte.
    shl	cx,1                ; convert to word count.
    call	podstg
    cmp	ah,0                ; error?
    jnz	memory_ok_err            ; stop here on failure.
memory_ok_ex:
    mov	ax,word [bp+4]        ; amount found.
    add	word [bp+2],ax        ; accumulate good memory.
    mov	ax,0
memory_ok_err:
    ret

;--- Storage read/write test (max 32K words). On warm start, fill with 0.
;    ES=DS=segment, CX=word count. returns ZF=0 on error.
;    destroys AX,BX,CX,DX,DI,SI.
podstg:
    push	bp
    cld	; scan forward.
    sub	di,di                ; start at offset zero.
    sub	ax,ax                ; initial 00-ff pattern.
    call	dds
    mov	bx,ds:reset_flag        ; warm start?
    cmp	bx,1234h
    mov	dx,es
    mov	ds,dx                ; restore DS.
    je	podstg_5            ; clear on warm start.
    cmp	bx,4321h            ; dcp warm start?
    je	podstg_5            ; clear on that path too.
podstg_1:
    mov	[di],al                ; write test data
    mov	al,[di]                ; get it back
    xor	al,ah                ; compare to expected
    jnz	podstg_erro            ; error exit if miscompare
    inc	ah                ; form new data pattern
    mov	al,ah
    jnz	podstg_1            ; loop till all 256 data
                        ;  patterns done
    mov	bp,cx                ; save word count
    mov	ax,0AA55h            ; load data pattern
    mov	bx,ax
    mov	dx,055AAh            ; load other data pattern
    rep stosw                ; fill words from low to
                        ;  high with aaaa
    dec	di                ; point to last word
    dec	di                ;  written
    std	; set dir flag to go down
    mov	si,di                ; set index regs. equal
    mov	cx,bp                ; recover word count
podstg_2:	; go from high to low
    lodsw	; get word from memory
    xor	ax,bx                ; equal what s/b there?
    jnz	podstg_erro            ; go error ex it if not
    mov	ax,dx                ; get 55 data pattern and
    stosw	;  store in loc just read
    loop	podstg_2            ; loop till all bytes done
    mov	cx,bp                ; recover word count
    cld	; back to increment
    inc	si                ; adjust ptrs
    inc	si
    mov	di,si
podstg_3:	; low to high doing words
    lodsw	; get a word
    xor	ax,dx                ; should compare to DX
    jnz	podstg_erro            ; go error if not
    stosw	; write 0000 back to loc
                        ;  just read
    loop	podstg_3            ; loop till done

    std	; back to decrement
    dec	si                ; adjust pointer down to
                        ;  last word written
    dec	si
    mov	cx,bp                ; get word count
podstg_4:
    lodsw	; get word
    or	ax,ax                ; = to 0000
    jnz	podstg_erro            ; error if not
    loop	podstg_4            ; loop till done
    jmp	short podstg_err2
podstg_erro:
    mov	cx,ax                ; save error bits.
    xor	ah,ah
    or	ch,ch                ; high-byte error?
    jz	podstg_err1
    mov	ah,1                ; mark high-byte error.
podstg_err1:
    or	cl,cl                ; low-byte error?
    jz	podstg_err2
    add	ah,2
podstg_err2:
    pop	bp
    cld	; leave DF clear.
    ret	; return.
podstg_5:	; warm-start path: clear the tested range.
    push	ax                ; save AX.
    push	dx                ; save DX.
    mov	dh,3
    mov	dl,seq_addr            ; sequencer register.
    mov	ax,020Fh
    call	out_dx                ; program it.
    pop	dx                ; restore DX.
    pop	ax                ; restore AX.
    rep stosw
    call	dds
    mov	ds:reset_flag,bx
    mov	ds,dx                ; restore DS.
    jmp	podstg_err2            ; exit.

;--- Determine EGA memory size by probing in 16K increments.

how_big:
    mov	dx,ds                ; buffer segment pointer.
    sub	bx,bx                ; base size counter.
fill_loop:
    mov	es,dx                ; update ES.
    sub	di ,di
    mov	ax,0AA55h            ; test pattern.
    mov	cx,ax
    mov	[es:di],ax            ; write it.
    mov	al,0Fh                ; disturb AL.
    mov	ax,[es:di]            ; read it back.
    xor	ax,cx                ; compare.
    jnz	how_big_end            ; stop on mismatch.
    mov	cx,2000h            ; 8k words.
    rep stosw                ; fill the block.
    add	dx,0400h            ; next 16 KB block.
    add	bx,16                ; add 16 KB.
    cmp	dh,0B0h
    jnz	fill_loop            ; stop before b000h.
    jmp	how_big_end
how_big_end:
    cmp	dh,0A0h                ; first 16 KB present?
    jz	hb_error_exit
resume:
    add	word [bp+4],bx        ; save detected size.
    mov	ax,0
hb_error_exit:
    ret

;--- Beep failure pattern: DH long beeps, DL short beeps.
err_beep:
    pushf	; save flags.
    cli	; disable interrupts.
    push	ds
    call	dds
    or	dh,dh                ; any long beeps?
    jz	g3                ; go straight to short beeps.
g1:	; long beep
    mov	bl,6                ; long beep count.
    call	beep                ; sound it.
g2:
    loop	g2                ; delay.
    dec	dh                ; more long beeps?
    jnz	g1                ; continue.
g3:
    mov	bl,1                ; short beep count.
    call	beep                ; sound it.
g4:
    loop	g4                ; delay.
    dec	dl                ; more short beeps?
    jnz	g3                ; continue.
g5:
    loop	g5                    ; delay before return.
g6:
    loop	g6
    pop	ds                ; restore DS.
    popf	; restore flags.
    ret

t2:
    dw	ah0            ; mode set
    dw	ah1            ; set cursor type
    dw	ah2            ; set cursor position
    dw	ah3            ; read cursor position
    dw	ah4            ; read light pen position
    dw	ah5            ; active display page
    dw	ah6            ; scroll down
    dw	ah7            ; scroll up
    dw	ah8            ; read char/attribute
    dw	ah9            ; write char/attribute
    dw	aha            ; write character only
    dw	ahb            ; set color palette
    dw	ahc            ; write dot
    dw	ahd            ; read dot
    dw	ahe            ; write tty
    dw	ahf            ; current video state
    dw	ah10            ; set palette registers
    dw	ah11            ; char generator routine
    dw	ah12            ; alternate select
    dw	ah13            ; write string
t2l	equ	$-t2

video_parms:

; Mode table layout: geometry, page length, then sequencer/CRTC/attribute/graphics registers.

base_1	equ	$ - video_parms
base_1_l:

;--0--
    db	40,24,08
    dw	00800h

tfs_len	equ	$ - base_1_l

seq_parms:
    db	00Bh,003h,000h,003h
m1	equ	$ - seq_parms

    db	023h

crt_parms:
    db	037h,027h,02Dh,037h,031h,015h
    db	004h,011h,000h,007h,006h,007h
    db	000h,000h,000h,000h,0E1h,024h
    db	0C7h,014h,008h,0E0h,0F0h,0A3h
    db	0FFh
m4	equ	$-crt_parms

ln_4	equ	$ - base_1_l

attr_parms:
    db	000h,001h,002h,003h,004h,005h
    db	006h,007h,010h,011h,012h,013h
    db	014h,015h,016h,017h,008h,000h
    db	00Fh,000h
m5	equ	$-attr_parms

ln_2	equ	$ - base_1_l
graph_parms:
    db	000h,000h,000h,000h,000h,010h
    db	00Eh,000h,0FFh
m6	equ	$-graph_parms

m_tbl_len	equ	$ - base_1_l

;--1--
    db	40,24,08
    dw	00800h

    db	00Bh,003h,000h,003h

    db	023h

    db	037h,027h,02Dh,037h,031h,015h
    db	004h,011h,000h,007h,006h,007h
    db	000h,000h,000h,000h,0E1h,024h
    db	0C7h,014h,008h,0E0h,0F0h,0A3h
    db	0FFh

    db	000h,001h,002h,003h,004h,005h
    db	006h,007h,010h,011h,012h,013h
    db	014h,015h,016h,017h,008h,000h
    db	00Fh,000h

    db	000h,000h,000h,000h,000h,010h
    db	00Eh,000h,0FFh

;--2--
    db	80,24,08
    dw	01000h

    db	001h,003h,000h,003h

    db	023h

    db	070h,04Fh,05Ch,02Fh,05Fh,007h
    db	004h,011h,000h,007h,006h,007h
    db	000h,000h,000h,000h,0E1h,024h
    db	0C7h,028h,008h,0E0h,0F0h,0A3h
    db	0FFh

    db	000h,001h,002h,003h,004h,005h
    db	006h,007h,010h,011h,012h,013h
    db	014h,015h,016h,017h,008h,000h
    db	00Fh,000h

    db	000h,000h,000h,000h,000h,010h
    db	00Eh,000h,0FFh

;--3--
    db	80,24,08
    dw	01000h

    db	001h,003h,000h,003h

    db	023h

    db	070h,04Fh,05Ch,02Fh,05Fh,007h
    db	004h,011h,000h,007h,006h,007h
    db	000h,000h,000h,000h,0E1h,024h
    db	0C7h,028h,008h,0E0h,0F0h,0A3h
    db	0FFh

    db	000h,001h,002h,003h,004h,005h
    db	006h,007h,010h,011h,012h,013h
    db	014h,015h,016h,017h,008h,000h
    db	00Fh,000h

    db	000h,000h,000h,000h,000h,010h
    db	00Eh,000h,0FFh

;--4--
    db	40,24,08
    dw	04000h

    db	00Bh,003h,000h,002h

    db	023h

    db	037h,027h,02Dh,037h,030h,014h
    db	004h,011h,000h,001h,000h,000h
    db	000h,000h,000h,000h,0E1h,024h
    db	0C7h,014h,000h,0E0h,0F0h,0A2h
    db	0FFh

    db	000h,03Bh,03Dh,03Fh,002h,004h
    db	006h,007h,010h,011h,012h,013h
    db	014h,015h,016h,017h,001h,000h
    db	003h,000h

    db	000h,000h,000h,000h,000h,030h
    db	00Fh,000h,0FFh

;--5--
    db	40,24,08
    dw	04000h

    db	00Bh,003h,000h,002h

    db	023h

    db	037h,027h,02Dh,037h,030h,014h
    db	004h,011h,000h,001h,000h,000h
    db	000h,000h,000h,000h,0E1h,024h
    db	0C7h,014h,000h,0E0h,0F0h,0A2h
    db	0FFh

    db	000h,03Bh,03Dh,03Fh,002h,004h
    db	006h,007h,010h,011h,012h,013h
    db	014h,015h,016h,017h,001h,000h
    db	003h,000h

    db	000h,000h,000h,000h,000h,030h
    db	00Fh,000h,0FFh

;--6--
    db	80,24,08
    dw	04000h

    db	001h,001h,000h,006h

    db	023h

    db	070h,04Fh,059h,02Dh,05Eh,006h
    db	004h,011h,000h,001h,000h,000h
    db	000h,000h,000h,000h,0E0h,023h
    db	0C7h,028h,000h,0DFh,0EFh,0C2h
    db	0FFh

    db	000h,017h,017h,017h,017h,017h
    db	017h,017h,017h,017h,017h,017h
    db	017h,017h,017h,017h,001h,000h
    db	001h,000h

    db	000h,000h,000h,000h,000h,000h
    db	00Dh,000h,0FFh

;--7--
    db	80,24,14
    dw	01000h

    db	000h,003h,000h,003h

    db	0A6h

    db	060h,04Fh,056h,03Ah,051h,060h
    db	070h,01Fh,000h,00Dh,00Bh,00Ch
    db	000h,000h,000h,000h,05Eh,02Eh
    db	05Dh,028h,00Dh,05Eh,06Eh,0A3h
    db	0FFh

    db	000h,008h,008h,008h,008h,008h
    db	008h,008h,010h,018h,018h,018h
    db	018h,018h,018h,018h,00Eh,000h
    db	00Fh,008h

    db	000h,000h,000h,000h,000h,010h
    db	00Ah,000h,0FFh

;--8--
    db	40,24,08
    dw	04000h

    db	000h,000h,000h,003h

    db	023h

    db	037h,027h,02Dh,037h,031h,015h
    db	004h,011h,000h,007h,006h,007h
    db	000h,000h,000h,000h,0E1h,024h
    db	0C7h,014h,008h,0E0h,0F0h,0A3h
    db	0FFh

    db	000h,001h,002h,003h,004h,005h
    db	006h,007h,010h,011h,012h,013h
    db	014h,015h,016h,017h,008h,000h
    db	00Fh,000h

    db	000h,000h,000h,000h,000h,010h
    db	00Eh,000h,0FFh

;--9--
    db	40,24,08
    dw	04000h

    db	000h,000h,000h,003h

    db	023h

    db	037h,027h,02Dh,037h,031h,015h
    db	004h,011h,000h,007h,006h,007h
    db	000h,000h,000h,000h,0E1h,024h
    db	0C7h,014h,008h,0E0h,0F0h,0A3h
    db	0FFh

    db	000h,001h,002h,003h,004h,005h
    db	006h,007h,010h,011h,012h,013h
    db	014h,015h,016h,017h,008h,000h
    db	00Fh,000h

    db	000h,000h,000h,000h,000h,010h
    db	00Eh,000h,0FFh

;--a--
    db	40,24,08
    dw	04000h

    db	000h,000h,000h,003h

    db	023h

    db	037h,027h,02Dh,037h,031h,015h
    db	004h,011h,000h,007h,006h,007h
    db	000h,000h,000h,000h,0E1h,024h
    db	0C7h,014h,008h,0E0h,0F0h,0A3h
    db	0FFh

    db	000h,001h,002h,003h,004h,005h
    db	006h,007h,010h,011h,012h,013h
    db	014h,015h,016h,017h,008h,000h
    db	00Fh,000h

    db	000h,000h,000h,000h,000h,010h
    db	00Eh,000h,0FFh

;--b--
    db	80,24,08
    dw	01000h

    db	001h,004h,000h,007h

    db	023h

    db	070h,04Fh,05Ch,02Fh,05Fh,007h
    db	004h,011h,000h,007h,006h,007h
    db	000h,000h,000h,000h,0E1h,024h
    db	0C7h,028h,008h,0E0h,0F0h,0A3h
    db	0FFh

    db	000h,000h,000h,000h,000h,000h
    db	000h,000h,000h,000h,000h,000h
    db	000h,000h,000h,000h,000h,000h
    db	00Fh,000h

    db	000h,000h,000h,000h,000h,000h
    db	004h,000h,0FFh
;--c--
    db	80,24,14
    dw	01000h

    db	000h,004h,000h,007h

    db	0A6h

    db	060h,04Fh,056h,03Ah,051h,060h
    db	070h,01Fh,000h,00Dh,00Bh,00Ch
    db	000h,000h,000h,000h,05Eh,02Eh
    db	05Dh,028h,00Dh,05Eh,06Eh,0A3h
    db	0FFh

    db	000h,000h,000h,000h,000h,000h
    db	000h,000h,000h,000h,000h,000h
    db	000h,000h,000h,000h,00Eh,000h
    db	00Fh,008h

    db	000h,000h,000h,000h,000h,000h
    db	004h,000h,0FFh
;--d--
    db	40,24,08
    dw	02000h

    db	00Bh,00Fh,000h,006h

    db	023h

    db	037h,027h,02Dh,037h,030h,014h
    db	004h,011h,000h,000h,000h,000h
    db	000h,000h,000h,000h,0E1h,024h
    db	0C7h,014h,000h,0E0h,0F0h,0E3h
    db	0FFh

    db	000h,001h,002h,003h,004h,005h
    db	014h,007h,038h,039h,03Ah,03Bh
    db	03Ch,03Dh,03Eh,03Fh,001h,000h
    db	00Fh,000h

    db	000h,000h,000h,000h,000h,000h
    db	005h,00Fh,0FFh
;--e--
    db	80,24,08
    dw	04000h

    db	001h,00Fh,000h,006h

    db	023h

    db	070h,04Fh,059h,02Dh,05Eh,006h
    db	004h,011h,000h,000h,000h,000h
    db	000h,000h,000h,000h,0E0h,023h
    db	0C7h,028h,000h,0DFh,0EFh,0E3h
    db	0FFh

    db	000h,001h,002h,003h,004h,005h
    db	014h,007h,038h,039h,03Ah,03Bh
    db	03Ch,03Dh,03Eh,03Fh,001h,000h
    db	00Fh,000h

    db	000h,000h,000h,000h,000h,000h
    db	005h,00Fh,0FFh
;--f--
    db	80,24,14
    dw	08000h

    db	005h,00Fh,000h,000h

    db	0A2h

    db	060h,04Fh,056h,01Ah,050h,0E0h
    db	070h,01Fh,000h,000h,000h,000h
    db	000h,000h,000h,000h,05Eh,02Eh
    db	05Dh,014h,00Dh,05Eh,06Eh,08Bh
    db	0FFh

    db	000h,008h,000h,000h,018h,018h
    db	000h,000h,000h,008h,000h,000h
    db	000h,018h,000h,000h,00Bh,000h
    db	005h,000h

    db	000h,000h,000h,000h,000h,010h
    db	007h,00Fh,0FFh
;-10--
    db	80,24,14
    dw	08000h

    db	005h,00Fh,000h,000h

    db	0A7h

    db	05Bh,04Fh,053h,017h,050h,0BAh
    db	06Ch,01Fh,000h,000h,000h,000h
    db	000h,000h,000h,000h,05Eh,02Bh
    db	05Dh,014h,00Fh,05Fh,00Ah,08Bh
    db	0FFh

    db	000h,001h,000h,000h,004h,007h
    db	000h,000h,000h,001h,000h,000h
    db	004h,007h,000h,000h,001h,000h
    db	005h,000h

    db	000h,000h,000h,000h,000h,010h
    db	007h,00Fh,0FFh

base_2	equ	$ - video_parms

;--- Modes with more than 16K of video memory.

;--f--
    db	80,24,14
    dw	08000h

    db	001h,00Fh,000h,006h

    db	0A2h

    db	060h,04Fh,056h,03Ah,050h,060h
    db	070h,01Fh,000h,000h,000h,000h
    db	000h,000h,000h,000h,05Eh,02Eh
    db	05Dh,028h,00Dh,05Eh,06Eh,0E3h
    db	0FFh

    db	000h,008h,000h,000h,018h,018h
    db	000h,000h,000h,008h,000h,000h
    db	000h,018h,000h,000h,00Bh,000h
    db	005h,000h

    db	000h,000h,000h,000h,000h,000h
    db	005h,00Fh,0FFh

;-10--
    db	80,24,14
    dw	08000h

    db	001h,00Fh,000h,006h

    db	0A7h

    db	05Bh,04Fh,053h,037h,052h,000h
    db	06Ch,01Fh,000h,000h,000h,000h
    db	000h,000h,000h,000h,05Eh,02Bh
    db	05Dh,028h,00Fh,05Fh,00Ah,0E3h
    db	0FFh

    db	000h,001h,002h,003h,004h,005h
    db	014h,007h,038h,039h,03Ah,03Bh
    db	03Ch,03Dh,03Eh,03Fh,001h,000h
    db	00Fh,000h

    db	000h,000h,000h,000h,000h,000h
    db	005h,00Fh,0FFh


base_3	equ	$ - video_parms

;--- Alternate high-resolution values.

;--0--
    db	40,24,14
    dw	00800h

    db	00Bh,003h,000h,003h

    db	0A7h

    db	02Dh,027h,02Bh,02Dh,028h,06Dh
    db	06Ch,01Fh,000h,00Dh,006h,007h
    db	000h,000h,000h,000h,05Eh,02Bh
    db	05Dh,014h,00Fh,05Eh,00Ah,0A3h
    db	0FFh

    db	000h,001h,002h,003h,004h,005h
    db	014h,007h,038h,039h,03Ah,03Bh
    db	03Ch,03Dh,03Eh,03Fh,008h,000h
    db	00Fh,000h

    db	000h,000h,000h,000h,000h,010h
    db	00Eh,000h,0FFh

;--1--
    db	40,24,14
    dw	00800h

    db	00Bh,003h,000h,003h

    db	0A7h

    db	02Dh,027h,02Bh,02Dh,028h,06Dh
    db	06Ch,01Fh,000h,00Dh,006h,007h
    db	000h,000h,000h,000h,05Eh,02Bh
    db	05Dh,014h,00Fh,05Eh,00Ah,0A3h
    db	0FFh

    db	000h,001h,002h,003h,004h,005h
    db	014h,007h,038h,039h,03Ah,03Bh
    db	03Ch,03Dh,03Eh,03Fh,008h,000h
    db	00Fh,000h

    db	000h,000h,000h,000h,000h,010h
    db	00Eh,000h,0FFh

;--2--
    db	80,24,14
    dw	01000h

    db	001h,003h,000h,003h

    db	0A7h

    db	05Bh,04Fh,053h,037h,051h,05Bh
    db	06Ch,01Fh,000h,00Dh,006h,007h
    db	000h,000h,000h,000h,05Eh,02Bh
    db	05Dh,028h,00Fh,05Eh,00Ah,0A3h
    db	0FFh

    db	000h,001h,002h,003h,004h,005h
    db	014h,007h,038h,039h,03Ah,03Bh
    db	03Ch,03Dh,03Eh,03Fh,008h,000h
    db	00Fh,000h

    db	000h,000h,000h,000h,000h,010h
    db	00Eh,000h,0FFh

;--3--
    db	80,24,14
    dw	01000h

    db	001h,003h,000h,003h

    db	0A7h

    db	05Bh,04Fh,053h,037h,051h,05Bh
    db	06Ch,01Fh,000h,00Dh,006h,007h
    db	000h,000h,000h,000h,05Eh,02Bh
    db	05Dh,028h,00Fh,05Eh,00Ah,0A3h
    db	0FFh

    db	000h,001h,002h,003h,004h,005h
    db	014h,007h,038h,039h,03Ah,03Bh
    db	03Ch,03Dh,03Eh,03Fh,008h,000h
    db	00Fh,000h

    db	000h,000h,000h,000h,000h,010h
    db	00Eh,000h,0FFh

;--- INT 10h dispatcher.

combo_video:
    sti	; interrupts on.
    cld	; scan forward.
    push	bp                ; save register set.
    push	es
    push	ds
    push	dx
    push	cx
    push	bx
    push	si
    push	di

    push	ax                ; save AX.
    mov	al,ah                ; move function to AL.
    xor	ah,ah                ; clear upper byte.
    sal	ax,1                ; word table index.
    mov	si,ax                ; use SI for dispatch.
    cmp	ax,t2l                ; in range?
    jb	m2                ; use local handler.
    pop	ax                ; restore AX.
    int	42h                ; pass through unknown calls.
    jmp	v_ret                ; return.
m2:
    call	dds
    pop	ax                ; restore AX.
    jmp	word [cs:si + t2]    ; dispatch AH=00h..13h.

;--- Utility routines.

dds:
    push	ax                ; save AX.
    sub	ax,ax
    mov	ds,ax
    pop	ax                ; restore AX.
    ret

what_base:
    push	ds                ; save DS.
    call	dds                ; get low memory segment.
    mov	dx,addr_6845            ; current CRTC address.
    and	dl,0F0h                ; strip low nibble.
    or	dl,0Ah                ; select status register.
    pop	ds
    ret

out_dx:
    xchg	al,ah                ; move index to AL.
    out	dx,al                ; write index.
    inc	dx                ; advance to data port.
    xchg	al,ah                ; move data to AL.
    out	dx,al                ; write data.
    dec	dx                ; restore index port.
    ret

;--- Program the PC speaker for a short beep.

bp_1:
    out	dx,al
    ret

beep:
    push	dx
    mov	dx,timer+3
    mov	al,10110110B            ; timer 2, LSB/MSB, binary.
    call	bp_1                ; program timer mode.
    mov	ax,533h                ; 1000 Hz divisor.
    dec	dx
    call	bp_1                ; write timer LSB.
    mov	al,ah
    call	bp_1                ; write timer MSB.
    mov	dx,port_b
    in	al,dx                ; read port b.
    mov	ah,al                ; save original setting.
    or	al,03                ; turn speaker on.
    call	bp_1
    sub	cx,cx                ; delay counter.
g7:
    loop	g7                ; wait.
    dec	bl                ; more cycles?
    jnz	g7                ; keep beeping.
    mov	al,ah                ; restore port setting.
    call	bp_1
    pop	dx
    ret	; return.

;--- Resolve the active mode parameter table.

set_base:
    call	dds
    les	bx,[save_ptr]            ; get pointer-table pointer
    les	bx,[es:bx]        ; get parameter pointer
    ret

;--- Select the current mode entry, including enhanced variants.

make_base:
    push	cx
    push	dx
    call	set_base            ; get mode-table pointer
    mov	ah,crt_mode
    test	info,060h            ; test for base card
    jz	b_m_1                ; min memory

    cmp	ah,0Fh
    jne	b_m_2
    add	bx,base_2 - base_1
    jmp	b_m_out
b_m_2:
    cmp	ah,010h
    jne	b_m_1
    add	bx,base_2 + m_tbl_len - base_1
    jmp	b_m_out
b_m_1:
    cmp	ah,03h
    ja	b_m_3                ; skip enhanced portion

    mov	al,info_3
    and	al,0Fh
    cmp	al,03h                ; secondary emulate setting
    je	brs
    cmp	al,09h                ; primary emulate setting
    je	brs
    jmp	b_m_3

brs:
    add	bx,base_3 - base_1        ; vector to enhancement tbl
b_m_3:
    mov	cl,crt_mode
    sub	ch,ch
    jcxz	b_m_4

b_m_5:
    add	bx,m_tbl_len            ; length of one mode entry
    loop	b_m_5
b_m_4:
b_m_out:
    pop	dx
    pop	cx
    ret

set_regs:

;--- Program EGA registers from the mode table.

    call	make_base            ; get table ptr
    add	bx,tfs_len            ; mode to sequencer parms
    mov	dh,3
    mov	dl,seq_addr
    mov	ax,0001h            ; reset sequencer
    cli	; disable interrupts
    call	out_dx
    mov	al,[es:bx]            ; get sequencer value
    inc	ah                ; next index
    call	out_dx                ; set it
d1:
    inc	ah                ; next index register
    inc	bx                ; next table entry
    mov	al,[es:bx]
    call	out_dx
    cmp	ah,m1+1
    jb	d1

    mov	al,[es:bx]
    inc	bx
    mov	dl,misc_output
    out	dx,al
    mov	dl,seq_addr
    mov	ax,0003h
    call	out_dx                ; start sequencer
    sti	; enable interrupts

    mov	dx,addr_6845            ; CRTC index register
    sub	ah,ah                ; counter
x1:
    mov	al,[es:bx]            ; get value from table
    call	out_dx                ; set CRTC register
    inc	bx                ; next table entry
    inc	ah                ; next index value
    cmp	ah,m4                ; test register count
    jb	x1                ; do the rest
    mov	ax,[es:bx-0Fh]        ; get cursor mode
    xchg	ah,al
    mov	cursor_mode,ax            ; set low RAM value

    mov	si ,bx
    call	what_base
    in	al,dx
    mov	dl,attr_write
    sub	ah,ah                ; index counter
d3:
    mov	al,[es:bx]            ; get data value
    xchg	ah,al
    out	dx,al
    xchg	ah,al
    out	dx,al
    inc	bx                ; next data value
    inc	ah                ; next index value
    cmp	ah,m5                ; test register count
    jb	d3                ; do the rest

    mov	al,0
    out	dx,al

    push	ds
    push	es
    les	di,[save_ptr]            ; get table ptr
    les	di,[es:di+4]        ; get palette ptr
    mov	ax,es
    or	ax,di
    jz	save_out            ; if zero, no save occurs

    pop	ds
    push	ds
    mov	cx,16
	rep movsb                    ; save the palette regs
    inc	si
    movsb	; save the overscan reg
save_out:
    pop	es
    pop	ds

    mov	dl,graph_1_pos
    mov	al,0
    out	dx,al
    mov	dl,graph_2_pos
    mov	al,1
    out	dx,al
    mov	dl,graph_addr
    sub	ah,ah
d4:
    mov	al,[es:bx]            ; parameter byte
    call	out_dx                ; set it
    inc	bx                ; next byte
    inc	ah                ; next register
    cmp	ah,m6
    jb	d4                ; continue
    ret

;--- Clear the regeneration buffer when the mode set requests it.

blank:
    mov	al,info                ; check whether clearing is requested.
    test	al,080h                ; mode-set clear flag.
    jnz	out_1                ; skip clearing.
    mov	dx,0B800h            ; default color regen segment.
    mov	al,crt_mode            ; current mode.
    cmp	al,6                ; 0-6 are color modes.
    jbe	cgo
    mov	dx,0B000h            ; monochrome regen segment.
    cmp	al,7                ; monochrome mode.
    je	cgo
    mov	dx,0A000h            ; graphics regen segment.
cgo:
    mov	bx,0720h            ; alpha blank value.
    cmp	al,4                ; alpha modes 0-3.
    jb	ww1
    cmp	al,7                ; monochrome alpha mode.
    je	ww1
    sub	bx,bx                ; graphics blank value.
ww1:
    srload	es                ; load the regen segment.
    mov	cx,crt_len
    jcxz	out_1
    mov	cx,08000h
    cmp	dh,0A0h
    je	n_ba
    mov	ch,040h
n_ba:
    mov	ax,bx                ; blank value.
    sub	di,di                ; clear pointer.
    rep stosw                ; clear the page.
out_1:
    ret	; return.

ph_5:
    call	pal_on
    ret

;--- Allow 640x350 setup on compatible 640x200 paths.

brst_det:
    push	ax
    push	ds
    call	dds
    mov	al,info_3
    pop	ds
    and	al,0Fh
    cmp	al,03h                ; emulate mode
    je	b_yes
    cmp	al,09h                ; emulate mode
    je	b_yes
    pop	ax
    clc
    ret
b_yes:
    pop	ax
    stc
    ret

;--- Mode set entry.

ah0:
    cli
    mov	word [grx_set], cgddot
    mov	word [grx_set+2], cs
    sti
    and	info,11110011B            ; clear retrace and EGA-active bits.
    push	ax                ; save mode request.
    test	info,2
    jz	st_1                ; no monochrome hardware.
    mov	ax,equip_flag            ; equipment flags.
    and	al,030h                ; extract monitor type.
    cmp	al,030h                ; monochrome request?
    je	st_2                ; use monochrome setup.

;--- Fall through to regular color setup.

    mov	rows,024
    mov	points,8
    pop	ax                ; restore mode request.
    or	info,00001000B            ; leave EGA inactive.
    cmp	al,1
    jbe	st_7                ; no retrace wait.
    cmp	al,4                ; modes 2 and 3 only.
    jae	st_7
    or	info,00000100B            ; enable retrace wait.
st_7:
    int	42h                ; delegate to the legacy handler.
    jmp	v_ret                ; return.

;--- No monochrome monitor attached.

st_1:
    mov	ax,equip_flag            ; equipment flags.
    and	al,030h                ; monitor type bits.
    cmp	al,030h                ; monochrome setup request?
    jne	st_3                ; fall back to color.

;--- Fall through to regular monochrome setup.

    mov	rows,024
    mov	points,014
    pop	ax                ; restore mode request.
    int	42h                ; delegate to the legacy handler.
    mov	cursor_mode,0B0Ch        ; fix the planar cursor value.
    or	info,8                ; leave EGA inactive.
    jmp	v_ret                ; return.

;--- Monochrome setup.

st_2:
    pop	ax                ; restore mode request.
    push	ax                ; save it again.
    mov	dh,3
    and	al,080h                ; extract clear flag.
    and	info,07Fh            ; clear the saved flag.
    or	info,al                ; store the new flag.
    pop	ax                ; restore actual mode.
    and	al,07Fh                ; clear flag bit from mode.
    cmp	al,0Fh                ; monochrome graphics mode?
    je	st_2a                ; use it as-is.
    mov	al,7                ; default monochrome text mode.
st_2a:
    mov	crt_mode,al            ; save mode value.
    mov	dl,crtc_addr_b            ; base is 3bxh.
    mov	addr_6845,dx            ; save CRTC address.
    jmp	qq1                ; continue mode setup.

;--- Color setup.

st_3:
    pop	ax                ; restore mode request.
    push	ax                ; save it again.
    mov	dh,3
    and	al,080h                ; extract clear flag.
    and	info,07Fh            ; clear saved flag.
    or	info,al                ; store the new flag.
    pop	ax                ; restore actual mode.
    and	al,07Fh                ; clear flag bit from mode.
    mov	crt_mode,al            ; save mode.
    mov	dl,crtc_addr            ; base is 3dxh.
    mov	addr_6845,dx            ; save CRTC address.
qq1:
    mov	crt_start,0            ; reset start address.
    mov	active_page,0            ; reset active page.
    mov	cx,8                ; eight page cursor entries.
    mov	di,cursor_posn        ; cursor table offset.
    push	ds                ; mirror DS into ES.
    pop	es
    sub	ax,ax                ; zero the table.
    rep stosw                ; clear saved cursor values.

    call	make_base

    mov	al,[es:bx]            ; get column count
    sub	ah,ah                ; zero high byte
    mov	crt_cols,ax            ; store column value

    mov	al,[es:bx+1]            ; get row value
    mov	rows,al                ; store row value

    mov	al,[es:bx+2]            ; get the bytes/char
    sub	ah,ah                ; zero high byte
    mov	points,ax            ; store bytes/char

    mov	ax,[es:bx+3]            ; get page size
    mov	crt_len,ax            ; store page length

    sub	bx,bx                ; zero
    mov	al,1                ; monochrome alpha char gen
    mov	ah,crt_mode            ; get current mode
    cmp	ah,7                ; is it monochrome
    je	entry_2                ; 9x14 font
    cmp	ah,03h
    ja	entry_1

    call	brst_det
    jc	entry_2

    mov	al,2                ; color alpha char gen
entry_2:
    call	ch_gen                ; load alpha char gen
    call	dds
    mov	ah,crt_mode            ; get current mode
    cmp	ah,7                ; is it monochrome
    je	fdg_it                ; 9x14 font
    jmp	entry_1
fdg_it:
    mov	bp,cgmn_fdg        ; table pointer
    mov	bx,0E00h            ; 14 bytes per char
fdg:
    push	cs                ; get the ROM segment
    pop	es                ;  into ES
    mov	dx,[es:bp]            ; get the char hex code
    or	dx,dx                ; zero = no more chars
    jz	entry_1                ; no more
    mov	cx,1                ; do one char at a time
    inc	bp                ; move to first code point
    call	do_map2                ; store the code point
    add	bp,014                ; adjust BP to next code
    jmp	fdg                ; do another
entry_1:
    call	set_regs
    call	blank                ; clear out the buffer
    call	ph_5

    call	dds
    cmp	crt_mode,0Fh
    jb	ms_1
    mov	word [grx_set] , cgmn
ms_1:
    cmp	crt_mode,7
    ja	save_grph
    je	save_alph
    cmp	crt_mode,3
    jbe	save_alph
save_grph:
    les	bx,[save_ptr]
    add	bx,0Ch
    les	bx,[es:bx]
    mov	ax,es
    or	ax,bx
    jz	j4j                ; jmp ah0_done
    mov	si,07h
sg_1:
    mov	al,[es:bx+si]
    cmp	al,0FFh
    je	ah0_done
    cmp	al,crt_mode
    je	sg_2
    inc	si
    jmp	sg_1
sg_2:
    cli
    mov	al,byte [es:bx]
    dec	al
    mov	rows,al
    mov	ax,word [es:bx+1]
    mov	points,ax
    mov	ax,word [es:bx+3]
    mov	word [grx_set],ax
    mov	ax,word [es:bx+5]
    mov	word [grx_set+2],ax
    sti
j4j:
    jmp	short ah0_done
save_alph:
    les	bx,[save_ptr]
    add	bx,08h
    les	bx,[es:bx]
    mov	ax,es
    or	ax,bx
    jz	ah0_done
    mov	si,0Bh
sa_1:
    mov	al,[es:bx+si]
    cmp	al,0FFh
    je	ah0_done
    cmp	al,crt_mode
    je	sa_2
    inc	si
    jmp	sa_1
sa_2:
    mov	ah,[es:bx]
    mov	al,[es:bx+1]
    mov	cx,[es:bx+2]
    mov	dx,[es:bx+4]
    mov	bp,[es:bx+6]
    mov	es,[es:bx+8]
    push	bx
    mov	bx,ax
    mov	ax,1110h
    int	10h
    pop	bx
    mov	al,[es:bx+0Ah]
    cmp	al,0FFh
    je	ah0_done
    dec	al
    mov	rows,al

;--- Update BIOS data area compatibility state.

ah0_done:
    call	dds
    cmp	crt_mode,7
    ja	dndcs
    mov	bx,compat_mode
    mov	al,crt_mode
    sub	ah,ah
    add	bx,ax
    mov	al,[cs:bx]
    mov	crt_mode_set,al
    mov	al,030h
    cmp	crt_mode,6
    jne	do_pal
    mov	al,03Fh
do_pal:
    mov	crt_palette,al
dndcs:
    mov	cx,cursor_mode
    jmp	ah1

compat_mode:
    db	02Ch,028h,02Dh,029h,02Ah,02Eh
    db	01Eh,029h


calc_cursor:
    cmp	ch,0                ; full-height cursor?
    jne	cc_1                ; normal path.
    inc	cl                ; adjust end value.
    jmp short calc_out
cc_1:
    inc	cl                ; adjust for EGA registers.
    cmp	cl,byte [points_addr]        ; would it wrap?
    jb	calc_out            ; no.
    sub	cl,cl                ; use EGA wrap behavior.
calc_out:
    push	cx                ; save cursor type.
    sub	cl,ch                ; end - start.
    cmp	cl,010h                ; equal low nibble?
    pop	cx                ; restore.
    jne	comp_4
    inc	cl                ; fix up the cursor end.
comp_4:
    ret	; back to caller

;--- Set cursor shape.
    cut_off	equ	4
ah1:
    mov	ah,c_crsr_start            ; cursor start register.
    mov	cursor_mode,cx            ; save in the BDA.
    test	info,8                ; EGA active bit.
    jnz	do_set                ; old-card path.

    mov	al,ch                ; cursor start value.
    and	al,060h                ; cursor disable bits.
    cmp	al,020h                ; disabled?
    jne	ah1_a                ; keep normal handling.
    mov	cx,01E00h            ; emulate cursor off.
    jmp	short do_set

ah1_a:
    test	info,1                ; cursor emulation bit.
    jnz	do_set                ; use values as-is.
    cmp	crt_mode,3            ; candidate for emulation?
    ja	ah1_s                ; no.
    call	brst_det            ; enhanced compatibility mode?
    jnc	ah1_s                ; no emulation.
    cmp	ch,cut_off            ; adjust start?
    jbe	ah1_b                ; no.
    add	ch,5                ; yes.
ah1_b:
    cmp	cl,cut_off            ; adjust end?
    jbe	ah1_s                ; no.
    add	cl,5
ah1_s:
    call	calc_cursor            ; fix end register value.
do_set:
    call	m16                ; write CX to the CRTC.
    jmp	v_ret                ; return.

;--- Write CH/CL to consecutive CRTC registers starting at AH.

m16:
    mov	dx,addr_6845            ; CRTC index port.
    mov	al,ch                ; first value.
    call	out_dx                ; write it.
    inc	ah                ; next register.
    mov	al,cl                ; second value.
    call	out_dx                ; write it.
    ret	; done.

;--- Convert an alpha-mode row/column pair in AX to a regen-buffer offset.
position:
    push	bx                ; save BX.
    mov	bx,ax
    mov	al,ah                ; row to AL.
    mul	byte [crt_cols_addr]        ; row width.
    xor	bh,bh                ; clear high byte.
    add	ax,bx                ; add column.
    sal	ax,1                ; account for attributes.
    pop	bx                ; restore BX.
    ret

;--- Set cursor position for BH page, updating the hardware cursor if visible.
ah2:
    call	set_cpos
    jmp	v_ret

set_cpos:
    mov	cl,bh
    xor	ch,ch                ; establish loop count
    sal	cx,1                ; word offset
    mov	si,cx                ; use index register
    mov	[si+cursor_posn],dx    ; save the pointer
    cmp	active_page,bh
    jnz	m17                ; set_cpos_return
    mov	ax,dx                ; get row/column to AX
    call	m18                ; cursor_set
m17:	; set_cpos_return
    ret

;--- Program the visible cursor position.

m18:
    call	position            ; determine loc in regen
    mov	cx,ax
    add	cx,crt_start            ; add in the start addr
                        ;  for this page
    sar	cx,1                ; / 2 for char only count
    mov	ah,c_crsr_loc_hgh        ; register number for cursor
    call	m16                ; set value to CRTC
    ret

;--- Return cursor position and shape for the selected page.
ah3:
    mov	bl,bh                ; page value
    xor	bh,bh                ; zero upper byte
    sal	bx,1                ; word offset
    mov	dx,[bx + cursor_posn]    ; get cursor for this page
    mov	cx,cursor_mode            ; get the cursor mode
    pop	di
    pop	si
    pop	bx
    pop	ax                ; discard CX
    pop	ax                ; discard DX
    pop	ds
    pop	es
    pop	bp
    iret

;--- Light pen service.

ah4:
    mov	al,crt_mode
    cmp	al,07h
    ja	read_lpen

    test	info,2
    jz	ega_is_color

    cmp	al,07h
    je	read_lpen
    jmp	old_lp

ega_is_color:
    cmp	al,06h
    jbe	read_lpen
old_lp:
    int	42h                ; call the legacy handler.
    pop	di
    pop	si
    add	sp,6                ; discard saved BX/CX/DX.
    pop	ds
    pop	es
    pop	bp
    iret

;--- Light-pen coordinate decode helper.
v1:
    db	006h,006h,007h,007h,005h,005h    ; 0-5
    db	004h,005h,000h,000h,000h,000h    ; 6-b
    db	000h,005h,006h,004h,004h,004h    ; c-11
    db	004h,006h,006h,004h,007h,004h    ; 12-17
    db	007h,004h            ; 18-19

read_lpen:

    mov	dx,addr_6845            ; base 6845 address.
    add	dx,6                ; status register.
    in	al,dx                ; read status.
    test	al,4                ; light-pen switch bit.
    mov	ah,0                ; default to no hit.
    jz	v9                ; continue.
    jmp	v6                ; not set, return.

v9:
    test	al,2                ; light-pen trigger bit.
    jnz	v7a                ; return without reset.
    jmp	v7                ; exit.

v7a:

    mov	ah,16                ; light-pen register pair.

    mov	dx,addr_6845            ; address register.
    mov	al,ah                ; register to read.
    out	dx,al                ; select it.
    inc	dx                ; data register.
    push	ax
    in	al,dx                ; read the first byte.
    mov	ch,al                ; save it in CX.
    pop	ax
    dec	dx                ; back to address register.
    inc	ah
    mov	al,ah                ; second register.
    out	dx,al
    inc	dx                ; data register.
    in	al,dx                ; read the second byte.
    mov	ah,ch                ; AX now has the raw value.

    mov	bl,crt_mode
    sub	bh,bh                ; mode value in BX.
    mov	bl,cs:v1[bx]            ; mode-specific offset.
    sub	ax,bx                ; apply it.
    mov	bx,crt_start            ; screen start address.
    shr	bx,1                ; convert to character units.
    sub	ax,bx                ; normalize to zero start.
    jns	v2                ; continue if non-negative.
    sub	ax,ax                ; clamp negative to zero.

v2:	; decode by mode.
    mov	cl,3                ; default *8 shift.
    cmp	crt_mode,4            ; graphics or alpha?
    jb	v4                ; alpha mode.
    cmp	crt_mode,7
    je	v4                ; alpha mode.

    cmp	crt_mode,06h
    ja	v8
    jne	v8x
    shr	ax,1

v8x:
    mov	dl,40                ; graphics divisor.
    div	dl                ; AL=row, AH=column.
    mov	ch,al                ; save row in CH.
    add	ch,ch                ; account for even/odd field.
    mov	bl,ah                ; column value.
    sub	bh,bh                ; medium-res base shift.
    cmp	crt_mode,6            ; medium or high res?
    jne	v3                ; medium.
    mov	cl,4                ; high-res shift.
    sal	ah,1                ; double high-res column.
v3:	; high/medium path.
    shl	bx,cl                ; scale column.

    mov	dl,ah                ; return column.
    mov	dh,al                ; return row.
    shr	dh,1                ; divide by 4.
    shr	dh,1                ; clamp to 0-24.
    jmp	v5                ; return decoded values.
v8:

    cwd	; prepare to divide.
    div	crt_cols            ; AX = row, DX = column
    mov	bx,dx                ; save remainder.
    sal	bx,cl                ; pixel column.
    mov	cx,ax                ; pixel row.
    push	dx                ; save DX.
    cwd	; prepare to divide.
    div	points                ; divide by bytes/char.
    pop	dx                ; restore DX.
    mov	dh,al                ; character row.
    jmp	v5

v4:	; alpha mode.
    div	byte [crt_cols_addr]        ; row/column value.
    mov	dh,al                ; row.
    mov	dl,ah                ; column.
    mov	bl,ah                ; column again.
    xor	bh,bh                ; clear high byte.
    sal	bx,cl
    mul	byte [points_addr]
    mov	cx,ax
v5:	; return values ready.
    mov	ah,1                ; indicate success.
v6:	; return from light-pen service.
    push	dx                ; save return value.
    mov	dx,addr_6845            ; base address.
    add	dx,7                ; reset parameter port.
    out	dx,al                ; address matters, not data.
    pop	dx                ; restore DX.
v7:	; return without reset.
    pop	di
    pop	si
    add	sp,6                ; discard saved BX/CX/DX.
    pop	ds
    pop	es
    pop	bp
    iret

;--- Select the active display page.
ah5:
    mov	active_page,al            ; save active page.
    mov	cx,crt_len            ; regen length.
    cbw	; convert AL to word.
    push	ax                ; save page value.
    mul	cx                ; page * regen length.
    mov	crt_start,ax            ; save start address.
    mov	cx,ax                ; start address to CX.
    mov	bl,crt_mode
    cmp	bl,7                ; divide only text modes.
    ja	adp_1
adp_2:
    sar	cx,1                ; convert to CRTC units.
adp_1:
    mov	ah,c_strt_hgh            ; start-address register.
    call	m16
    pop	bx                ; restore page value.
    sal	bx,1                ; word offset.
    mov	ax,[bx + cursor_posn]    ; cursor for this page.
    call	m18                ; program the cursor.
    jmp	v_ret

flta:
    push	ax
    mov	ah,dh                ; lower row
    sub	ah,ch                ; upper row
    inc	ah                ; number to scroll
    cmp	ah,al                ; same as requested
    pop	ax
    jne	lta
    sub	al,al                ; yes, set to 0 for blank
lta:
    ret

crank:
    push	bx
    push	ds                ; save DS.
    call	dds                ; get low memory segment.
    mov	bx,crt_cols
    pop	ds
crank_a:
    push	cx                ; save move count.
    mov	cl,dl                ; column count.
    sub	ch,ch                ; clear high byte.
    push	si                ; save pointers.
    push	di
    rep movsb                ; move one row.
    pop	di                ; restore pointers.
    pop	si
    add	si,bx                ; next row.
    add	di,bx                ; next row.
    pop	cx                ; restore row count.
    loop	crank_a                ; continue.
    pop	bx
    ret	; return to caller

crank_4:
    push	bx
    push	ds                ; save DS.
    call	dds                ; get low memory segment.
    mov	bx,crt_cols
    pop	ds
crank_8:
    push	cx                ; save move count.
    mov	cl,dl                ; column count.
    sub	ch,ch                ; clear high byte.
    push	si                ; save pointers.
    push	di
    rep movsb                ; move one row.
    pop	di                ; restore pointers.
    pop	si
    sub	si,bx                ; previous row.
    sub	di,bx                ; previous row.
    pop	cx                ; restore row count.
    loop	crank_8                ; continue.
    pop	bx
    ret	; return to caller

part_1:
    push	dx
    mov	dh,3
    mov	dl,seq_addr            ; sequencer.
    mov	ax,020Fh            ; map mask.
    call	out_dx                ; enable all maps.
    pop	dx
    sub	ax,ax                ; zero fill value.
    mov	cl,dl                ; column count.
    sub	ch,ch
    push	di                ; save pointer.
    rep stosb                ; clear one row of pixels.
    pop	di                ; restore pointer.
    mov	al,dh                ; color value.
    push	dx
    mov	dh,3
    mov	dl,seq_addr            ; sequencer.
    mov	ah,02h                ; map mask.
    call	out_dx                ; select the color planes.
    pop	dx
    mov	al,0FFh                ; all bits on.
    mov	cl,dl                ; column count.
    push	di                ; save pointer.
    rep stosb                ; fill enabled planes.
    pop	di                ; restore pointer.
    ret

part_2:
    mov	dh,3
    mov	dl,seq_addr            ; sequencer.
    mov	ax,020Fh            ; map mask, all maps.
    call	out_dx                ; re-enable all maps.
    ret	; return.

blnk_3:
    push	ds                ; save DS.
    call	dds                ; get low memory segment.
    mov	dh,bh                ; blank-line attribute.
    sub	bh,bh                ; clear high byte.
    push	ax                ; save AX.
    push	dx                ; save DX across multiply.
    mov	ax,bx                ; row count.
    mul	points                ; character height.
    mov	bx,ax                ; total rows to blank.
    pop	dx                ; restore DX.
    pop	ax

    pop	ds
s13:
    call	part_1                ; blank one row.
    push	ds                ; save DS.
    call	dds                ; get low memory segment.
    add	di,crt_cols            ; next row.
    pop	ds                ; restore DS.
    dec	bx                ; more rows?
    jnz	s13                ; continue.
    call	part_2
    ret	; return to caller

blnk_4:
    push	ds                ; save DS.
    call	dds                ; get low memory segment.
    mov	dh,bh                ; blank-line attribute.
    sub	bh,bh                ; clear high byte.
    push	ax                ; save AX.
    push	dx                ; save DX across multiply.
    mov	ax,bx                ; row count.
    mul	points                ; character height.
    mov	bx,ax                ; total rows to blank.
    pop	dx                ; restore DX.
    pop	ax

    pop	ds
s13_4:
    call	part_1                ; blank one row.
    push	ds                ; save DS.
    call	dds                ; get low memory segment.
    sub	di,crt_cols            ; previous row.
    pop	ds                ; restore DS.
    dec	bx                ; more rows?
    jnz	s13_4                ; continue.
    call	part_2
    ret	; return to caller

;--- Scroll a text window upward.
scroll_up:
    mov	bl,al                ; save line count.
    call	mk_es
    cmp	ah,4                ; graphics mode?
    jb	n1                ; no.
    cmp	ah,7                ; bw card?
    je	n1
    jmp	graphics_up
n1:	; text path.
    push	bx                ; save fill attribute.
    mov	ax,cx                ; upper-left position.
    call	scroll_position            ; set up scroll pointers.
    jz	n7                ; blank field.
    add	si,ax                ; source address.
    mov	ah,dh                ; row count.
    sub	ah,bl                ; rows to move.
n2:	; row loop.
    call	n10                ; move one row.
    add	si,bp
    add	di,bp                ; next line.
    dec	ah                ; more lines to move?
    jnz	n2                ; continue.
n3:	; clear path.
    pop	ax                ; restore fill attribute.
    mov	al,' '                ; fill with blanks.
n4:	; clear loop.
    call	n11                ; clear one row.
    add	di,bp                ; next line.
    dec	bl                ; more lines to blank?
    jnz	n4                ; continue.
n5:
    call	dds
    cmp	crt_mode,7            ; bw card?
    je	n6                ; skip mode reset.
    mov	al,crt_mode_set            ; current mode set.
    mov	dx,03D8h            ; color-card mode register.
    out	dx,al
n6:	; return.
    jmp	v_ret
n7:	; blank field.
    mov	bl,dh                ; row count.
    jmp	n3                ; clear the whole area.

;--- Shared scroll setup.

scroll_position:
    test	info,4
    jz	n9

    push	dx
    mov	dh,3
    mov	dl,0DAh                ; color card here
    push	ax
n8:	; wait_disp_enable
    in	al,dx
    test	al,8                ; wait for vert retrace
    jz	n8                ; wait_disp_enable
    mov	al,25h
    mov	dl,0D8h                ; DX=3d8
    out	dx,al                ; turn off video
    pop	ax                ;  during vertical retrace
    pop	dx
n9:
    call	position            ; convert to regen pointer
    add	ax,crt_start            ; of active page
    mov	di ,ax                ; to address for scroll
    mov	si ,ax                ; from address for scroll
    sub	dx,cx                ; DX = #rows, #cols
    inc	dh
    inc	dl                ; increment for 0 origin
    xor	ch,ch                ; zero high byte of count
    mov	bp,crt_cols            ; num of cols in display
    add	bp,bp                ; times 2 for attr byte
    mov	al,bl                ; get line count
    mul	byte [crt_cols_addr]        ; to from address
    add	ax,ax                ; *2 for attribute byte
    push	es                ; establish addressing
    pop	ds                ; for both pointers
    cmp	bl,0                ; 0 means blank field
    ret	; return with flags set

n10:
    mov	cl,dl                ; get # of cols to move
    push	si
    push	di                ; save start address
    rep movsw                ; move that line on screen
    pop	di
    pop	si                ; recover addresses
    ret

n11:
    mov	cl,dl                ; get # columns to clear
    push	di
    rep stosw                ; store the fill character
    pop	di
    ret

;--- Scroll a text window downward.
scroll_down:
    std	; scroll down
    mov	bl,al                ; line count to BL
    call	mk_es
    push	bx                ; save attribute in BH
    mov	ax,dx                ; lower right corner
    call	scroll_position            ; get regen location
    jz	n16
    sub	si,ax                ; SI is from address
    mov	ah,dh                ; get total # rows
    sub	ah,bl                ; count to move in scroll
n13:
    call	n10                ; move one row
    sub	si,bp
    sub	di,bp
    dec	ah
    jnz	n13
n14:
    pop	ax                ; recover attribute in AH
    mov	al,' '
n15:
    call	n11                ; clear one row
    sub	di,bp                ; go to next row
    dec	bl
    jnz	n15
    jmp	n5                ; scroll_end
n16:
    mov	bl,dh
    jmp	n14

;--- Scroll a graphics window upward.
graphics_up:
    mov	bl,al                ; save line count in BL
    mov	ax,cx                ; get upper left position
                        ;  into AX reg

    call	graph_posn
    mov	di,ax                ; save result as
                        ;  destination address

    sub	dx,cx
    add	dx,101h                ; adjust values
    sal	dh,1                ; multiply # rows by 4
                        ; since 8 vert dots/char
    sal	dh,1                ; and even/odd rows

    cmp	crt_mode,6            ; test for medium res
    jnc	r7                ; find_source

    sal	dl,1                ; * 2
    sal	di,1                ;  since 2 bytes/char

r7:	; find_source
    push	es                ; get segments both
    pop	ds                ;  pointing to regen
    sub	ch,ch                ; 0 to high of count reg
    sal	bl,1                ; number of lines *4
    sal	bl,1
    jz	r11_lbl                ; if 0, blank entire field
    mov	al,bl                ; number of lines in AL
    mov	ah,80                ; 80 bytes/row
    mul	ah                ; to source
    mov	si,di                ; set up source
    add	si,ax                ;  add in to it
    mov	ah,dh                ; number of rows in field
    sub	ah,bl                ; determine number to move

r8_lbl:
    call	r17                ; move one row
    sub	si,2000h-80            ; move to next row
    sub	di,2000h-80
    dec	ah                ; number of rows to move
    jnz	r8_lbl                ; continue till all moved

r9_lbl:
    mov	al,bh                ; attribute to fill with
r10_lbl:
    call	r18                ; clear that row
    sub	di,2000h-80            ; point to next line
    dec	bl                ; number of lines to fill
    jnz	r10_lbl                ; clear_loop
    jmp	v_ret
r11_lbl:
    mov	bl,dh                ; set blank count to
                        ;  everything in field
    jmp	r9_lbl                ; clear the field

r17:
    mov	cl,dl                ; num of bytes in the row
    push	si
    push	di                ; save pointers
    rep movsb                ; move the even field
    pop	di
    pop	si
    add	si,2000h
    add	di,2000h            ; point to the odd field
    push	si
    push	di                ; save the pointers
    mov	cl,dl                ; count back
    rep movsb                ; move the odd field
    pop	di
    pop	si                ; pointers back
    ret	; return to caller

r18:
    mov	cl,dl                ; number of bytes in field
    push	di                ; save pointer
    rep stosb                ; store the new value
    pop	di                ; pointer back
    add	di,2000h            ; point to odd field
    push	di
    mov	cl,dl
    rep stosb                ; fill the odd field
    pop	di
    ret	; return to caller

mem_det:
    push	ax
    push	ds
    call	dds
    mov	ah,info
    and	ah,060h
    pop	ds
    pop	ax
    jz	min
    stc
    ret
min:
    clc
    ret

;--- Scroll active page up.

sc_2:
    jmp	scroll_up

ah6:
    call	flta
    mov	ah,crt_mode            ; get current mode
    cmp	ah,07h
    jbe	sc_2                ; any of the old modes
    cmp	ah,0Dh
    jae	graphics_up_2            ; new graphics modes
    jmp	v_ret                ; not a recognized mode

gr_st_1:
    mov	dx,0A000h            ; regen buffer
    mov	bp,0511h            ; graphics write mode
    cmp	ah,0Fh
    jb	vv1
    call	mem_det
    jnc	vv1
    mov	bp,0501h            ; graphics write mode
vv1:
    ret

graphics_up_2:
    push	dx
    call	gr_st_1                ; set segment, write mode
    srload	es                ; set regen
    pop	dx
    mov	bl,al                ; number of lines
    mov	ax,cx                ; upper left corner
    push	bx
    mov	bh,active_page            ; active page for scroll
    call	grx_psn                ; address in regen
    pop	bx
    mov	di,ax                ; seg pointer
    sub	dx,cx                ; determine window
    add	dx,0101h            ; adjust
    sub	ah,ah                ; zero high byte
    mov	al,bl                ; line count
    push	dx
    mul	points                ; bytes per character
    mul	crt_cols            ; columns
    mov	si,di                ; set up source index
    add	si,ax                ; adjust
    push	es
    pop	ds
    pop	dx
    or	bl,bl                ; line count
    jz	ar9
    mov	cl,dh
    sub	cl,bl
    sub	ch,ch

    push	ds
    call	dds                ; low memory segment
    push	ax
    push	dx
    mov	ax,cx
    mul	points                ; bytes per char
    mov	cx,ax                ; set the count
    pop	dx
    pop	ax
    pop	ds

    push	dx
    mov	ax,bp
    mov	dh,3
    mov	dl,graph_addr            ; graphics
    call	out_dx
    mov	dl,seq_addr            ; sequencer
    mov	ax,020Fh            ; enable all maps
    call	out_dx
    pop	dx
    call	crank                ; scroll the screen

    push	dx
    dec	bp
    mov	ax,bp
    mov	dh,3
    mov	dl,graph_addr
    call	out_dx
    pop	dx
ar10:
    call	blnk_3
    jmp	v_ret
ar9:
    mov	bl,dh                ; blank entire window
    jmp	ar10

;--- Scroll active page down.

sc_3:
    jmp	scroll_down

ah7:
    call	flta
    mov	ah,crt_mode
    cmp	ah,03h                ; old color alpha
    jbe	sc_3
    cmp	ah,07h                ; monochrome alpha
    je	sc_3

    cmp	ah,0Dh                ; new graphics modes
    jae	graphics_dn_2
    cmp	ah,06h                ; old graphics modes
    ja	m_o
    mov	ah,07h
    int	42h
m_o:
    jmp	v_ret

graphics_dn_2:
    std	; direction to decrement
    mov	bl,al                ; line count
    push	dx                ; save lower right
    call	gr_st_1                ; set regen segment
    srload	es
    pop	dx
    mov	ax,dx
    inc	ah                ; mov char row up by one
    push	bx
    mov	bh,active_page
    call	grx_psn                ; address in regen
    pop	bx
    sub	ax,crt_cols            ; one scan overshoot
    mov	di,ax
    sub	dx,cx                ; calculate window
    add	dx,0101h            ; adjust count
    sub	ah,ah
    mov	al,bl
    push	dx
    mul	points                ; bytes per char
    mul	crt_cols            ; bytes per row
    mov	si,di
    sub	si,ax
    push	es                ; set DS to
    pop	ds                ;  the regen segment
    pop	dx
    or	bl,bl                ; scroll count
    jz	dxr9                ; blank entire window
    mov	cl,dh
    sub	cl,bl
    sub	ch,ch

    push	ds
    call	dds
    push	ax
    push	dx
    mov	ax,cx
    mul	points                ; bytes per char
    mov	cx,ax
    pop	dx
    pop	ax
    pop	ds

    push	dx
    mov	ax,bp
    mov	dh,3
    mov	dl,graph_addr            ; graphics
    call	out_dx
    mov	dl,seq_addr            ; sequencer
    mov	ax,020Fh            ; enable all maps
    call	out_dx
    pop	dx
    call	crank_4                ; scroll the screen

    push	dx
    dec	bp
    mov	ax,bp
    mov	dh,3
    mov	dl,graph_addr
    call	out_dx
    pop	dx
dxr10:
    call	blnk_4
    cld
    jmp	v_ret
dxr9:
    mov	bl,dh                ; blank entire window
    jmp	dxr10

find_position:
    mov	cl,bh                ; display page to CX
    xor	ch,ch
    mov	si,cx                ; move to SI for index
    sal	si,1                ; * 2 for word offset
    mov	ax,[si+cursor_posn]    ; row/column of that page
    xor	bx,bx                ; set start address to 0
    jcxz	p5                ; no_page
p4:	; page_loop
    add	bx,crt_len            ; length of buffer
    loop	p4
p5:	; no_page
    call	position            ; determine loc in regen
    add	bx,ax                ; add to start of regen
    ret

;--- Replicate a 2-bit medium-resolution color across BX.
s19:
    and	bl,3                ; isolate the color bits
    mov	al,bl                ; copy to AL
    push	cx                ; save register
    mov	cx,3                ; number of times
s20:
    sal	al,1
    sal	al,1                ; left shift by 2
    or	bl,al                ; another color version
                        ;  into BL
    loop	s20                ; fill all of BL
    mov	bh,bl                ; fill upper portion
    pop	cx                ; register back
    ret	; all done
;--- Duplicate each bit in AL, producing a 16-bit expanded value in AX.
s21:
    push	dx                ; save registers
    push	cx
    push	bx
    sub	dx,dx                ; result register
    mov	cx,1                ; mask register
s22:
    mov	bx,ax                ; base into temp
    and	bx,cx                ; use mask to extract bit
    or	dx,bx                ; put into result register
    shl	ax,1
    shl	cx,1                ; shift base and mask by 1
    mov	bx,ax                ; base to temp
    and	bx,cx                ; extract the same bit
    or	dx,bx                ; put into result
    shl	cx,1                ; shift only mask now,
                        ;  moving to next base
    jnc	s22                ; use mask bit coming out
                        ;  to terminate
    mov	ax,dx                ; move result to AX
    pop	bx
    pop	cx                ; recover registers
    pop	dx
    ret	; all done

s26:
    mov	ax,[cursor_posn]            ; get current cursor
graph_posn:
    push	bx                ; save register
    mov	bx,ax                ; save a copy of cursor
    mov	al,ah                ; get rows to AL
    mul	byte [crt_cols_addr]        ; multiply by bytes/column
    shl	ax,1                ; *4 since 4 rows/byte
    shl	ax,1
    sub	bh,bh                ; isolate column value
    add	ax,bx                ; determine offset
    pop	bx                ; recover pointer
    ret	; all done

;--- Return cursor position for BH page.
gr_cur:
    push	bx                ; save register
    mov	bl,bh                ; get to low byte
    sub	bh,bh                ; zero high byte
    sal	bx,1                ; *2 for word count
    mov	ax,[bx + cursor_posn]    ; cursor, requested page
    pop	bx                ; recover register
;--- Convert a graphics cursor position to a regen-buffer offset.
grx_psn:
    push	bx                ; save
    push	cx                ; save
    push	dx                ; save
    sub	ch,ch                ; zero
    mov	cl,bh                ; page number
    mov	bx,ax                ; row, column
    mov	al,ah                ; row
    mul	byte [crt_cols_addr]        ; row * columns/row
    mul	points                ; bytes per row
    sub	bh,bh                ; zero to leave col value
    add	ax,bx                ; add in column
    mov	bx,crt_len            ; page length
    jcxz	gp_2                ; no page offset
gp_3:
    add	ax,bx                ; add in the page length
    loop	gp_3                ; do for number of pages
gp_2:
    pop	dx                ; recover
    pop	cx                ; recover
    pop	bx                ; restore BX.
    ret

mk_es:
    mov	si,0B800h
    mov	di,equip_flag
    and	di,030h
    cmp	di,030h
    jne	p6_a
    mov	si,0B000h
p6_a:
    mov	es,si
    ret

;--- Read the character and attribute at the current cursor position.
read_ac_current:
    call	mk_es
    call	find_position
    mov	si,bx                ; addressing in SI

    mov	dx,addr_6845            ; get base address
    add	dx,6                ; point at status port

    test	info,4

    push	es
    pop	ds                ; segment for quick access

    jz	p3a

p2:	; wait for retrace low
    in	al,dx                ; get status
    test	al,1                ; is horz retrace low
    jnz	p2                ; wait until it is
    cli	; no more interrupts
p3:	; wait for retrace high
    in	al,dx                ; get status
    test	al,1                ; is it high
    jz	p3                ; wait until it is
p3a:
    lodsw	; get the char/attr
    jmp	v_ret

;--- Collapse two medium-resolution bytes into one font-compare byte.
s23:
    mov	ah,[si]                ; get first byte
    mov	al,[si+1]            ; get second byte
    mov	cx,0C000h            ; 2 bit mask to test
                        ;  the entries
    mov	dl,0                ; result register
s24:
    test	ax,cx                ; is this background?
    clc	; clear carry in hopes
                        ;  that it is
    jz	s25                ; if 0, it is background
    stc	; wasn't, so set carry
s25:
    rcl	dl,1                ; move that bit into the
    shr	cx,1                ;  result
    shr	cx,1                ; move the mask to the
                        ;  right by 2 bits
    jnc	s24                ; do it again if mask
                        ;  didn't fall out
    mov	[bp],dl                ; store result in save
    inc	bp                ; adjust pointer
    ret	; all done


graphics_read:
    call	mk_es
    call	s26                ; converted to offset
    mov	si,ax                ; save in SI
    sub	sp,8                ; allocate space to save
                        ;  the read code point
    mov	bp,sp                ; pointer to save area

    cmp	crt_mode,6
    push	es
    pop	ds                ; point to regen segment
    jc	s13p                ; medium resolution

    mov	dh,4                ; number of passes
s12p:
    mov	al,[si]                ; get first byte
    mov	[bp],al                ; save in storage area
    inc	bp                ; next location
    mov	al,[si+2000h]            ; get lower region byte
    mov	[bp],al                ; adjust and store
    inc	bp
    add	si,80                ; pointer into regen
    dec	dh                ; loop control
    jnz	s12p                ; do it some more
    jmp	s15p                ; go match the saved code
                        ;  points

s13p:	; med_res_read
    sal	si,1                ; off5et*2, 2 bytes/char
    mov	dh,4                ; number of passes
s14p:
    call	s23                ; get pair bytes
                        ;  into single save
    add	si,2000h            ; go to lower region
    call	s23                ; get this pair into save
    sub	si ,2000h-80            ; adjust pointer back into
    dec	dh                ; upper
    jnz	s14p                ; keep going until 8 done

s15p:	; find_char
    push	ds
    call	dds
    les	di,[grx_set]            ; establish addressing
    pop	ds
    sub	bp,8                ; adjust pointer to
                        ;  beginning of save area
    mov	si,bp
    cld	; ensure direction
    mov	al,0                ; current code point being
s16p:	;  matched
    push	ss                ; addressing to stack
    pop	ds                ; for the string compare
    mov	dx,128                ; number to test against
s17p:
    push	si                ; save save area pointer
    push	di                ; save code pointer
    mov	cx,8                ; number of bytes to match
    repe CMPSB                ; compare the 8 bytes
    pop	di                ; recover the pointers
    pop	si
    jz	s18p                ; if zero flag set,
                        ;  then match occurred
    inc	al                ; no match, move to next
    add	di,8                ; next code point
    dec	dx                ; loop control
    jnz	s17p                ; do all of them

    cmp	al,0                ; AL <> 0 if only 1st
                        ;  half scanned
    je	s18p                ; if = 0, then all has
                        ;  been scanned
    call	dds
    les	di,[ext_ptr]            ; get pointer
    mov	ax,es                ; see if the pntr exists
    or	ax,di                ; if all 0, doesn't exist
    jz	s18p                ; no sense looking
    mov	al,128                ; origin for second half
    jmp	s16p                ; go back and try for it

s18p:
    add	sp,8                ; readjust the stack,
                        ;  throw away save
    jmp	v_ret                ; all done


ah8s:
    jmp	read_ac_current

ah8:
    mov	ah,crt_mode            ; get the current mode
    cmp	ah,07h
    je	ah8s
    cmp	ah,03h
    jbe	ah8s
    cmp	ah,06h
    ja	z_1
    jmp	graphics_read
z_1:
    cmp	ah,0Fh
    jb	grx_rd2
    call	mem_det
    jc	grx_rd2
    jmp	short grx_rd1
    cmp	ah,0Dh                ; range test
    jae	grx_rd2                ; four map read
    mov	al,0
    jmp	v_ret

grx_rd1:
    srload	es,0A000h            ; regen segment
    call	gr_cur                ; byte into regen
    mov	si,ax                ; save in SI
    mov	bx,points            ; bytes per character
    sub	sp,bx                ; allocate space to save
                        ;  the read code point
    mov	bp,sp                ; pointer to save area

; read regen data and convert it back to a code point.

    push	bx                ; save bytes per character.
    and	al,1                ; odd or even byte.
    mov	cl,al                ; shift count.
    mov	al,5                ; color-compare value.
    shl	al,cl                ; adjust for odd bytes.
    mov	ah,g_color            ; color-compare register.
    mov	dh,3
    mov	dl,graph_addr
    call	out_dx                ; program graphics controller.
    mov	ax,518h                ; read mode.
    call	out_dx                ; program graphics controller.
s12_1:
    mov	al,[es:si]            ; read the next byte.
    not	al
    mov	[ss:bp],al            ; save in the temp area.
    inc	bp                ; next location.
    add	si,crt_cols            ; next regen row.
    dec	bx                ; loop control.
    jnz	s12_1                ; continue.
    pop	bx                ; restore bytes per char.
    mov	ax,510h                ; undo read mode.
    jmp	grx_recg            ; run character recognition.

grx_rd2:
    srload	es,0A000h            ; regen segment
    call	gr_cur                ; byte into regen
    mov	si,ax                ; save in SI
    mov	bx,points            ; bytes per character
    sub	sp,bx                ; allocate space to save
                        ;  the read code point
    mov	bp,sp                ; pointer to save area

; read regen data and convert it back to a code point.

    mov	dh,3
    mov	dl,graph_addr            ; graphics controller.
    mov	ax,508h                ; color compare.
    call	out_dx                ; program it.
    push	bx                ; save bytes per character.
s12:
    mov	al,[es:si]            ; read compared byte.
    not	al                ; invert it.
    mov	[ss:bp],al            ; save in the temp area.
    inc	bp                ; next location.
    add	si,crt_cols            ; next regen row.
    dec	bx                ; loop control.
    jnz	s12                ; continue.
    pop	bx                ; restore bytes per char.
    mov	ax,500h                ; undo read mode.

grx_recg:

; match the saved image against the loaded font.

    call	out_dx                ; restore read mode.
    les	di,[grx_set]            ; font definitions.
    sub	bp,bx                ; rewind to the temp buffer start.
    mov	si,bp
    cld	; ensure forward scan.
    mov	al,0                ; candidate code point.
    push	ss                ; compare against stack data.
    pop	ds
    mov	dx,256                ; character count.
s17_5:
    push	si                ; save temp-buffer pointer.
    push	di                ; save font pointer.
    mov	cx,bx                ; bytes to compare.
    repe CMPSB                ; compare them.
    pop	di                ; restore pointers.
    pop	si
    jz	s18_5                ; match.
    inc	al                ; try the next code point.
    add	di,bx                ; next glyph.
    dec	dx                ; loop control.
    jnz	s17_5                ; continue.
s18_5:	; AL=char, 0 if not found
    add	sp,bx                ; release temp space.
    jmp	v_ret

;----- write character/attribute at current cursor position

;--- Write character and attribute at the current cursor position.
ah9:
    call	dds
    mov	ah,crt_mode

    cmp	ah,4                ; graphics mode?
    jc	p6
    cmp	ah,7                ; bw card?
    je	p6
    jmp	graphics_write
p6:	; text write path.
    call	mk_es
    mov	ah,bl                ; attribute to AH.
    push	ax                ; save AX.
    push	cx                ; save write count.
    call	find_position
    mov	di,bx                ; destination pointer.
    pop	cx                ; restore write count.
    pop	bx                ; character/attribute pair.
    mov	dx,addr_6845            ; base address.
    add	dx,6                ; status port.

p7:
    test	info,4
    jz	p9a
p8:
    in	al,dx                ; read status.
    test	al,1                ; display enable low?
    jnz	p8                ; wait until it is.
    cli	; hold off interrupts.
p9:
    in	al,dx                ; read status.
    test	al,1                ; display enable high?
    jz	p9                ; wait until it is.
p9a:
    mov	ax,bx                ; restore char/attr.
    stosw	; write it.
    sti	; re-enable interrupts.
    loop	p7                ; continue.
    jmp	v_ret

;--- Write character only at the current cursor position.
aha:
    call	dds
    mov	ah,crt_mode

    cmp	ah,4                ; graphics mode?
    jc	p10
    cmp	ah,7                ; bw card?
    je	p10

    jmp	graphics_write
p10:
    call	mk_es
    push	ax                ; save on stack
    push	cx                ; save write count
    call	find_position
    mov	di,bx                ; address to DI
    pop	cx                ; write count
    pop	bx                ; BL has char to write

    mov	dx,addr_6845            ; get base address
    add	dx,6                ; point at status port
p11:
    test	info,4
    jz	p13a
p12:
    in	al,dx                ; get status
    test	al,1                ; is it low
    jnz	p12                ; wait until it is
    cli	; no more interrupts
p13:
    in	al,dx                ; get status
    test	al,1                ; is it high
    jz	p13                ; wait until it is
p13a:
    mov	al,bl                ; recover char
    stosb	; put the char/attr
    sti	; interrupts back on
    inc	di                ; bump pointer past attr
    loop	p11                ;  as requested
    jmp	v_ret

;--- Graphics character write/read helpers.
; use the built-in font for chars 0-127 and `ext_ptr` for the upper half.
graphics_write:
    cmp	ah,7
    jb	s1_a
    jmp	grx_wrt
s1_a:
    call	mk_es
    mov	ah,0                ; 0 to high of code point
    push	ax                ; save code point value

    call	s26                ; loc in regen buffer
    mov	di,ax                ; regen pointer in DI

    pop	ax                ; recover code point
    cmp	al,80h                ; is it in second half
    jae	s1                ; yes

    lds	si,[grx_set]
    jmp	short s2            ; determine_mode

s1:	; extend_char
    sub	al,80h                ; 0 origin for second half
    lds	si,[ext_ptr]

s2:	; determine_mode
    sal	ax,1                ; multiply code point
    sal	ax,1                ;  value by 8
    sal	ax,1
    add	si,ax                ; SI has of
    push	ds                ;  desires codes
    call	dds
    cmp	crt_mode,6
    pop	ds
    jc	s7                ; test for medium res mode

s3:	; high_char
    push	di                ; save regen pointer
    push	si                ; save code pointer
    mov	dh,4                ; number of times through
s4:	; loop
    lodsb	; get byte from code point
    test	bl,80h                ; should we use the
    jnz	s6                ;  function to put char in
    stosb	; store in regen buffer
    lodsb
s5:
    mov	[es:di+2000h-1],al        ; store in second half
    add	di,79                ; move to next row in regen
    dec	dh                ; done with loop
    jnz	s4
    pop	si
    pop	di                ; recover regen pointer
    inc	di                ; point to next char pos
    loop	s3                ; more chars to write
    jmp	v_ret
s6:
    xor	al,[es:di]            ; xor with current
    stosb	; store the code point
    lodsb	; again for odd field
    xor	al,[es:di+2000h-1]
    jmp	s5                ; back to mainstream

s7:	; med_res_write
    mov	dl,bl                ; save high color bit
    sal	di,1                ; offset*2, 2 bytes/char
    call	s19                ; expand BL to full word
s8:	;  of color
    push	di                ; save regen pointer
    push	si                ; save the code pointer
    mov	dh,4                ; number of loops
s9:
    lodsb	; get code point
    call	s21                ; double up all the bits
    and	ax,bx                ; convert them to fore-
                        ;  ground color (0 back)
    test	dl,80h                ; is this xor function
    jz	s10                ; no, store it in as it is
    xor	ah,[es:di]            ; do function with half
    xor	al,[es:di+1]            ;  and with other half
s10:
    mov	[es:di],ah            ; store first byte
    mov	[es:di+1],al            ; store second byte
    lodsb	; get code point
    call	s21
    and	ax,bx                ; convert to color
    test	dl,80h                ; is this xor function
    jz	s11                ; no, just store the value
    xor	ah,[es:di+2000h]        ; function with first half
    xor	al,[es:di+2001h]        ;  and with second half
s11:
    mov	[es:di+2000h],ah
    mov	[es:di+2000h+1],al        ; store in second portion
    add	di,80                ; point to next location
    dec	dh
    jnz	s9                ; keep going
    pop	si                ; recover code ponter
    pop	di                ; recover regen pointer
    inc	di                ; point to next char
    inc	di
    loop	s8                ; more to write
    jmp	v_ret

;--- Graphics write path for 640x350 modes.
grx_wrt:
    cmp	ah,0Fh                ; 640x350 graphics
    jb	no_adj1
    call	mem_det                ; base card
    jc	no_adj1
    and	bl,10000101B            ; 85h, xor c2 c0 mask
    mov	ah,bl
    shl	ah,1                ; expand c0 to c1, c2 to c3
    or	bl,ah                ; build ?(80h) + (0,3,c,f)
no_adj1:
    sub	ah,ah                ; zero
    mul	points                ; font table base
    push	ax                ; font table displacement
    call	gr_cur                ; get into regen
    mov	di,ax                ;  into destination
    mov	bp,points            ; bytes per char
    srload	es,0A000h            ; regen segemnt
    lds	si,[grx_set]            ; addressing to fonts
    pop	ax                ; recover offset
    add	si,ax                ; character in table
    mov	dh,3
s20a:
    test	bl,080h                ; test for xor
    jz	no_xor                ; no xor
    mov	dl,graph_addr
    mov	ax,0318h            ; graphics chip xor
    call	out_dx                ; set register
    jmp	f_2                ; skip blank
no_xor:	; blank box for char
    push	di                ; save regen pointer
    mov	dl,seq_addr
    mov	ax,020Fh            ; enable all maps
    call	out_dx
    sub	ax,ax                ; store zero
    push	cx                ; save character count
    mov	cx,bp                ; get byte count
    push	ds
    call	dds
s13a:
    stosb	; zero regen byte
    add	di,crt_cols            ; next byte of box
    dec	di                ; adjust
    loop	s13a                ; next byte
    pop	ds
    pop	cx                ; recover character count
    pop	di                ; recover regen pointer
f_2:
    mov	dl,seq_addr
    mov	ah,02h                ; set map mask
    mov	al,bl                ;  for color
    call	out_dx                ; set the chip
    push	di                ; save in regen
    push	bx                ; save color value
    push	cx                ; save character count
    mov	bx,bp                ; loop control, bytes/char
    push	ds                ; save font segment
    call	dds                ; set low RAM segment
    mov	cx,crt_cols            ; get column count
    pop	ds                ; restore font segment
s1k:	; write out the character
    mov	al,[ds:si]            ; code point
    mov	ah,[es:di]            ; latch data
    mov	[es:di],al            ; write one byte of font
    inc	si                ; next font point
    add	di,cx                ; one row below last point
    dec	bx                ; bytes per char counter
    jnz	s1k                ; do next row of character

    pop	cx                ; character count
    pop	bx                ; color value
    sub	si,bp                ; adjust ptr to font table
    pop	di                ; regen pointer
    inc	di                ; next char posn in regen
    loop	s20a                ; write another character

    mov	dl,graph_addr
    mov	ax,0300h            ; normal write, no rotate
    call	out_dx                ; set the chip
    mov	dl,seq_addr
    mov	ax,020Fh            ; enable all maps
    call	out_dx                ; set the chip
    jmp	v_ret

;--- Set color palette.

ahb:
    cmp	byte [addr_6845_addr],0B4h
    je	m21_b                ; call valid only for color
    test	info,2                ; see if its the old color card
    jz	m21_a                ; if not, handle it here
    int	42h                ; old code call
m21_b:
    jmp	v_ret                ; back to caller
m21_a:
    sub	ax,ax
    mov	bp,ax
    les	di,[save_ptr]
    add	di,4
    les	di,[es:di]
    mov	ax,es
    or	ax,di
    jz	not4ahb
    inc	bp
not4ahb:
    call	pal_init
    or	bh,bh
    jnz	m20

; BH=0 updates overscan/background color and shifts the compatibility intensity bit.

    mov	bh,bl
    mov	al,crt_palette
    and	al,0E0h
    and	bl,01Fh
    or	al,bl
    mov	crt_palette,al
    mov	bl,bh
    and	bh,08h
    shl	bh,1
    mov	ch,al
    and	ch,0EFh
    or	ch,ch
    and	bl,0Fh
    mov	bh,bl
    shl	bl,1
    and	bl,010h
    and	bh,07h
    or	bl,bh

    mov	al,crt_mode
    cmp	al,3
    jbe	m21

    mov	ah,0
    push	bx
    call	cga_to_ega
    call	pal_set
    pop	bx

    or	bp,bp
    jz	m21
    mov	[es:di],bl

m21:
    cmp	crt_mode,3            ; check for an enhanced mode
    ja	set_ovrsc            ; no chance
    call	brst_det            ; see if we are enhanced
    jc	skip_ovrsc            ; there is no border
set_ovrsc:
    mov	ah,011h                ; overscan register
    push	bx
    call	cga_to_ega
    call	pal_set                ; set the border
    pop	bx
skip_ovrsc:
    or	bp,bp
    jz	m21y
    mov	[es:di+16],bl
m21y:
    mov	bl,ch
    and	bl,020h
    mov	cl,5
    shr	bl,cl

; BH=1 selects the four-color graphics palette.

m20:
    cmp	crt_mode,3
    jbe	m80

    mov	al,crt_palette
    and	al,0DFh
    and	bl,1
    jz	m22
    or	al,020h
m22:
    mov	crt_palette,al
    and	al,010h
    or	al,2
    or	bl,al
    mov	ah,1
    push	bx
    call	cga_to_ega
    call	pal_set
    pop	bx

    or	bp,bp
    jz	m22y
    mov	[es:di+1],bl
m22y:

    inc	bl
    inc	bl
    mov	ah,2
    push	bx
    call	cga_to_ega
    call	pal_set
    pop	bx

    or	bp,bp
    jz	m27y
    mov	[es:di+2],bl
m27y:

    inc	bl
    inc	bl
    mov	ah,3
    push	bx
    call	cga_to_ega
    call	pal_set
    pop	bx

    or	bp,bp
    jz	m80
    mov	[es:di+3],bl

m80:
    call	pal_on
    jmp	v_ret

;--- Translate a CGA-style palette value in BL (0x00..0x07 / 0x10..0x17)
;    into the matching 64-color EGA ECD index, returning it in AL.
;    Preserves BX/CX/DX so it can be inserted between INC BL pairs.
cga_to_ega:
    push	bx
    push	ds
    mov	al,bl
    and	al,07h
    test	bl,10h
    jz	cga_to_ega_lo
    or	al,08h
cga_to_ega_lo:
    push	cs
    pop	ds
    mov	bx,cga_ega_tbl
    xlat
    pop	ds
    pop	bx
    ret

cga_ega_tbl:
    db	000h,001h,002h,003h,004h,005h,014h,007h
    db	038h,039h,03Ah,03Bh,03Ch,03Dh,03Eh,03Fh

;--- Compute the graphics byte offset and bit mask for DX=row, CX=column, BH=page.
dot_sup_1:

    mul	word [crt_cols_addr]        ; row * bytes/row
    push	cx                ; save column value
    shr	cx,1                ; divide by eight to
    shr	cx,1                ;  determine the byte that
    shr	cx,1                ;  this dot is in
                        ;  (8 bits/byte)
    add	ax,cx                ; byte into page
    mov	bl,bh                ; get page into BL
    sub	bh,bh                ; zero
    mov	cx,bx                ; count value
    mov	bx,crt_len            ; length of one page
    jcxz	ds_2                ; page zero
ds_3:
    add	ax,bx                ; bump to next page
    loop	ds_3                ; do for the rest
ds_2:
    pop	cx                ; recover column value
    mov	bx,ax                ; regen offset
    and	cl,07h                ; shift count for bit mask
    mov	al,080h                ; mask bit
    shr	al,cl                ; position mask bit
    ret

;--- Resolve the graphics byte, mask, and shift count for the current mode.
r3:
    push	bx            ; save BX during operation
    push	ax            ; will save AL during operation

    mov	al,40
    push	dx            ; save row value
    and	dl,0FEh            ; strip off odd/even bit
    mul	dl            ; AX has address of 1st byte
                    ;  of indicated row
    pop	dx            ; recover it
    test	dl,1            ; test for even/odd
    jz	r4            ; jump if even row
    add	ax,2000h        ; to location of odd rows
r4:	; even_row
    mov	si,ax            ; move pointer to SI
    pop	ax            ; recover AL value
    mov	dx,cx            ; column value to DX

; start with medium-resolution masks and switch to high-resolution values if needed.
    mov	bx,2C0h
    mov	cx,302h            ; medium-resolution parameters.
    cmp	crt_mode,6
    jc	r5            ; keep medium-resolution values.
    mov	bx,180h
    mov	cx,703h            ; high-resolution parameters.

r5:
    and	ch,dl            ; pixel position within the byte.
    shr	dx,cl            ; convert column to byte offset.
    add	si,dx            ; advance the pointer.
    mov	dh,bh            ; number of bits in the result.

    sub	cl,cl            ; clear the shift counter.
                        ; convert the bit offset into the right-justify shift count.
r6:
    ror	al,1            ; left-justify the write value.
    add	cl,ch            ; accumulate shift count.
    dec	bh            ; loop control.
    jnz	r6            ; continue.
    mov	ah,bl            ; move mask to AH.
    shr	ah,cl            ; position mask.
    pop	bx            ; restore BX.
    ret	; return.

;--- Write or read a graphics dot.

ahc:
    cmp	crt_mode,7
    ja	write_dot_2

write_dot:
    push	dx
    srload	es,0B800h
    pop	dx
    push	ax            ; save dot value.
    push	ax            ; save it twice.
    call	r3            ; compute byte position.
    shr	al,cl            ; align output bits.
    and	al,ah            ; keep only the target bits.
    mov	cl,[es:si]        ; current byte.
    pop	bx            ; recover xor flag.
    test	bl,80h            ; xor write?
    jnz	r2            ; yes.
    not	ah            ; clear the target bits.
    and	cl,ah
    or	al,cl            ; merge the new value.
r1:	; finish_dot
    mov	[es:si],al        ; write the updated byte.
    pop	ax
    jmp	v_ret
r2:	; xor_dot
    xor	al,cl            ; xor the dot bits.
    jmp	r1            ; finish the write.

write_dot_2:
    cmp	crt_mode,0Fh
    jb	no_adj2
    call	mem_det                ; base-card memory layout?
    jc	no_adj2
    and	al,10000101B            ; keep xor plus c2/c0.
    mov	ah,al
    shl	ah,1                ; expand c0 to c1 and c2 to c3.
    or	al,ah                ; build the planar color mask.
no_adj2:
    push	ax
    mov	ax,dx                ; row value.
    call	dot_sup_1            ; returns BX=offset, AL=mask.
    mov	dh,3
    mov	dl,graph_addr            ; graphics controller.
    mov	ah,g_bit_mask            ; bit-mask register.
    call	out_dx                ; program it.
    push	dx
    srload	es,0A000h            ; regen segment
    pop	dx
    pop	ax                ; restore color.
    mov	ch,al                ; save it.
    test	ch,080h                ; xor write?
    jz	wd_a                ; no.
    mov	ah,g_data_rot            ; data-rotate register.
    mov	al,018h                ; xor function.
    call	out_dx                ; program it.
    jmp	wd_b                ; skip the clear.
wd_a:	; blank the dot
    mov	dl,seq_addr            ; sequencer.
    mov	ah,s_map            ; map mask.
    mov	al,0FFh                ; enable all maps.
    call	out_dx                ; program it.
    mov	al,[es:bx]            ; latch data.
    sub	al,al                ; zero.
    mov	[es:bx],al            ; clear the dot.
wd_b:	; set the color map mask
    mov	dl,seq_addr            ; sequencer.
    mov	ah,s_map            ; map mask register.
    mov	al,ch                ; color value.
    and	al,0Fh                ; keep 0-15.
    call	out_dx                ; program it.
    mov	al,[es:bx]            ; latch data.
    mov	al,0FFh                ; write value.
    mov	[es:bx],al            ; set the dot.

; restore the default graphics register state.

    call	out_dx                ; re-enable all maps.
    mov	dl,graph_addr            ; graphics controller.
    mov	ah,g_data_rot            ; data-rotate register.
    sub	al,al                ; normal writes.
    call	out_dx                ; program it.
    mov	ah,g_bit_mask            ; bit-mask register.
    mov	al,0FFh                ; all bits enabled.
    call	out_dx                ; program it.
    jmp	v_ret                ; done.

rd_s:
    push	ax
    push	dx
    srload	es,0A000h
    pop	dx
    pop	ax
    mov	ax,dx
    call	dot_sup_1
    mov	ch,7
    sub	ch,cl
    sub	dx,dx
    mov	al,0
    ret

rd_1s:
    mov	cl,ch
    mov	ah,4
    push	dx
    mov	dh,3
    mov	dl,graph_addr
    call	out_dx
    pop	dx
    mov	ah,[es:bx]
    shr	ah,cl
    and	ah,1
    ret

;--- Read a graphics dot.

ahd:
    cmp	crt_mode,7
    ja	r_1

read_dot:
    push	dx
    srload	es,0B800h
    pop	dx
    call	r3            ; determine byte position of dot
    mov	al,[es:si]        ; get the byte
    and	al,ah            ; mask off the other bits in the byte
    shl	al,cl            ; left justify the value
    mov	cl,dh            ; get number of bits in result
    rol	al,cl            ; right justify the result
    jmp	v_ret

r_1:
    cmp	crt_mode,0Fh
    jb	read_dot_2
    call	mem_det
    jc	read_dot_2

read_dot_1:
    call	rd_s
    call	rd_1s
    or	dl,ah
    shl	ah,1
    or	dl,ah
    mov	al,2
    call	rd_1s
    shl	ah,1
    shl	ah,1
    or	dl,ah
    shl	ah,1
    or	dl,ah
    mov	al,dl
    jmp	v_ret

read_dot_2:
    call	rd_s
rd_2a:
    call	rd_1s
    mov	cl,al
    shl	ah,cl
    or	dl,ah
    inc	al
    cmp	al,3
    jbe	rd_2a
    mov	al,dl
    jmp	v_ret

;--- Teletype output on the active page.
ahe:
    push	ax                ; save registers
    mov	bh,active_page            ; get the active page
    push	bx                ; save
    mov	bl,bh                ; get page to BL
    xor	bh,bh                ; clear high byte
    sal	bx,1                ; *2 for word offset
    mov	dx,[bx + cursor_posn]    ; cursor, active page
    pop	bx                ; recover

    cmp	al,0Dh                ; carriage return?
    je	u9
    cmp	al,0Ah                ; line feed?
    je	u10
    cmp	al,08h                ; backspace?
    je	u8
    cmp	al,07h                ; bell?
    je	u11

; write the character at the current cursor position.

    mov	ah,10                ; write char only.
    mov	cx,1                ; one character.
    int	10h                ; emit it.

; advance the cursor, scrolling if needed.

    inc	dl
    cmp	dl,byte [crt_cols_addr]        ; column overflow?
    jnz	u7
    sub	dl,dl                ; wrap to column zero.
    cmp	dh,rows
    jnz	u6

u1:
    call	set_cpos            ; update the cursor.

    mov	al,crt_mode            ; current mode.
    cmp	al,4
    jb	u2
    sub	bh,bh                ; fill with background.
    cmp	al,7
    jne	u3
u2:	; read cursor attribute.
    mov	ah,8
    int	10h                ; read char/attr.
    mov	bh,ah                ; save attribute.
u3:	; scroll up.
    mov	ax,601h                ; scroll one line.
    sub	cx,cx                ; upper-left corner.
    mov	dh,rows                ; lower-right row.
    mov	dl,byte [crt_cols_addr]        ; lower-right column.
    dec	dl
u4:	; video-call return.
    int	10h                ; scroll the screen.
u5:	; tty return.
    pop	ax                ; restore the character.
    jmp	v_ret                ; return.
u6:	; set cursor, next row.
    inc	dh                ; advance row.
u7:	; set cursor.
    mov	ah,2
    jmp	u4                ; apply the new cursor.

u8:
    or	dl,dl                ; already at column zero?
    jz	u7
    dec	dl                ; move back one column.
    jmp	u7

u9:
    sub	dl,dl                ; move to first column.
    jmp	u7

u10:
    cmp	dh,rows                ; bottom of screen?
    jne	u6                ; no, just advance.
    jmp	u1                ; yes, scroll.

u11:
    mov	bl,2                ; beep count.
    call	beep                ; sound bell.
    jmp	u5


;--- Return current video state.

ahf:
    mov	ah,byte [crt_cols_addr]        ; column count.
    mov	bh,active_page
    mov	al,info
    and	al,080h
    or	al,crt_mode
    pop	di
    pop	si
    pop	cx                ; discard BX.
    pop	cx
    pop	dx
    pop	ds
    pop	es
    pop	bp
    iret


pal_set:
    push	ax
    call	what_base
    cli
vr:
    in	al,dx
    test	al,08h                ; wait for vertical retrace.
    jz	vr
    pop	ax
    mov	dl,attr_write
    xchg	al,ah
    out	dx,al
    xchg	al,ah
    out	dx,al
    mov	al,020h
    out	dx,al
    sti
    ret

pal_on:
    call	pal_init
    mov	dl,attr_write
    mov	al,020h
    out	dx,al
    ret

pal_init:
    call	what_base
    in	al,dx
    ret

;--- Palette register services.

ah10:
    test	info,2
    jnz	bm_ok                ; in monochrome mode

    cmp	byte [addr_6845_addr],0B4h
    je	bm_out
bm_ok:
    mov	ah,al
    or	ah,ah
    jnz	bm_1

; AL=0 sets one palette register.

    sub	bp,bp
    les	di,[save_ptr]
    add	di,4
    les	di,[es:di]
    mov	ax,es
    or	ax,di
    jz	tlo_1
    inc	bp
tlo_1:

    call	pal_init
    mov	ah,bl
    mov	al,bh
    call	pal_set
    call	pal_on
    or	bp,bp
    jz	bm_out
    mov	al,bh
    sub	bh,bh
    add	di,bx
    mov	[es:di],al
bm_out:
    jmp	v_ret

bm_1:
    dec	ah
    jnz	bm_2

    sub	bp,bp
    les	di,[save_ptr]
    add	di,4
    les	di,[es:di]
    mov	ax,es
    or	ax,di
    jz	tlo_2
    inc	bp
tlo_2:

; AL=1 sets the overscan register.

    call	pal_init
    mov	ah,011h
    mov	al,bh
    call	pal_set
    call	pal_on

    or	bp,bp
    jz	bm_out
    add	di,011h
    mov	[es:di],bh

    jmp	v_ret

bm_2:
    dec	ah
    jnz	bm_3

; AL=2 loads all 16 palette registers plus overscan.

    push	ds
    push	es

    les	di,[save_ptr]
    add	di,4
    les	di,[es:di]        ; ES:DI ptr to pal save area
    mov	ax,es
    or	ax,di
    jz	tlo_3

    pop	ds                ; parameter ES
    push	ds
    mov	si,dx                ; parameter offset
    mov	cx,17
	rep movsb

tlo_3:
    pop	es
    pop	ds

    mov	bx,dx
    call	pal_init
    sub	ah,ah
bm_2a:
    mov	al,[es:bx]
    call	pal_set
    inc	ah
    inc	bx
    cmp	ah,010h
    jb	bm_2a
    inc	ah
    mov	al,[es:bx]
    call	pal_set
    call	pal_on
    jmp	v_ret

bm_3:
    dec	ah
    jnz	bm_4

; AL=3 toggles the intensify/blink bit.

    push	bx
    call	make_base
    add	bx,010h + ln_4
    mov	al,[es:bx]
    pop	bx

    or	bl,bl
    jnz	bm_6

    and	crt_mode_set,11011111B
    and	al,0F7h
    jmp	bm_7
bm_6:
    dec	bl
    jnz	bm_7

    or	crt_mode_set,020h
    or	al,08h
bm_7:
    mov	ah,p_mode
    call	pal_set
bm_4:
    jmp	v_ret

;--- Load a font into map 2. AL selects user, 8x14, or 8x8 double-dot data.
ch_gen:
    push	ax                ; save the involved regs
    push	bp
    push	bx
    push	cx
    push	dx
    push	es

    call	dds                ; set data segment
    mov	al,crt_mode            ; get the current mode
    push	ax                ; save it
    cmp	al,7                ; is this monochrome
    je	h14                ; monochrome values
    mov	crt_mode,0Bh            ; color values
    jmp	short h15            ; skip
h14:
    mov	crt_mode,0Ch            ; monochrome values
h15:
    call	set_regs
    call	dds                ; reset the data segment
    pop	ax                ; recover old mode value
    mov	crt_mode,al            ; return to low memory

    pop	es                ; restore regs that were
    pop	dx                ;  used by the mode set
    pop	cx                ;  routines
    pop	bx
    pop	bp
    pop	ax

    or	al,al                ; set flags
    jz	do_map2                ; user specified font
    push	cs                ; set segment to
    pop	es                ;  this module
    sub	dx,dx                ; zero out start offset
    mov	cx,0256            ; char count (full set)
    dec	al                ; which parameter
    jnz	h7                ; must be one
    mov	bh,014                ; bytes per character
    mov	bp,cgmn            ; 8 x 14 table offset
    jmp	short do_map2            ; store it
h7:
    mov	bh,8                ; 8 x 8 font
    mov	bp,cgddot        ; ROM 8 x 8 double dot

;--- Copy character data into font map 2.
do_map2:
    push	es                ; font table segment
    pop	ds                ; addressing to table
    push	dx                ; save register
    srload	es,0A000h            ; addressing to map 2
    pop	dx                ; recover register
    push	cx                ; multiply by 020h since
    mov	cl,5                ;  maximum bytes per
    shl	dx,cl                ;  character is 32=020h
    pop	cx                ; recover
    or	bl,bl                ; which 16k block to load
    jz	h3                ; block zero
h4:
    add	dx,04000h            ; increment to next block
    dec	bl                ; any more
    jnz	h4                ; do another
h3:
    mov	al,bh                ; bytes per character
    sub	ah,ah                ; zero
    mov	di,dx                ; into map
    mov	si,bp                ; into table
    jcxz	ld_over                ; character count
ld:
    push	cx                ; save character count
    mov	cx,ax                ; one entire character
    rep movsb                ;  at a time
    sub	di,ax                ; adjust offset
    add	di,020h                ; next character position
    pop	cx                ; recover character count
    loop	ld                ; do the rest
ld_over:
    ret

brk_1:
    call	dds                ; set low memory segment
    mov	points,ax            ; get bytes/character
    mov	dx,addr_6845            ; CRTC register
    cmp	crt_mode,7
    jne	h11a
    mov	ah,c_underln_loc        ; r14h
    call	out_dx                ; set the underline loc
h11a:
    dec	al                ; points - 1.
    mov	ah,c_max_scan_ln        ; r09h
    call	out_dx                ; program character height.
    dec	al                ; points - 2.

    mov	ch,al                ; cursor start.
    mov	cl,al                ; cursor end.
    inc	cl                ; adjust end.
    mov	ah,1                ; set cursor type.
    int	10h                ; program the cursor.

    mov	bl,crt_mode            ; current mode.
    mov	ax,350                ; default scan height.
    cmp	bl,3                ; 640x200 alpha modes?
    ja	h11                ; keep 350-line timing.
    call	brst_det
    jc	h11
    mov	ax,200                ; use 200-line timing.
h11:
    cwd	; prepare to divide.
    div	points                ; max rows on screen.
    dec	ax                ; adjust.
    mov	rows,al                ; save row count.
    inc	al                ; readjust.
    sub	ah,ah                ; clear high byte.
    mul	points                ; rows * bytes/char.
    dec	ax                ; adjust.
    mov	dx,addr_6845            ; CRTC address.
    mov	ah,c_vrt_dsp_end        ; vertical displayed register.
    call	out_dx                ; program it.
    mov	al,rows                ; character rows.
    inc	al                ; adjust.
    mul	byte [crt_cols_addr]        ; rows * columns.
    shl	ax,1                ; two bytes per cell.
    add	ax,256                ; gap between pages.
    mov	crt_len,ax            ; page length.
    call	ph_5                ; video on.
    jmp	v_ret                ; return.

;--- Loadable character generator services.

ah11:
    cmp	al,010h                ; check parameter.
    jae	ah11_alpha1            ; next stage.

    cmp	al,03h                ; range check.
    jae	h1                ; next stage.
    call	ch_gen                ; load the font.
    call	set_regs
    call	ph_5                ; video on.
    call	dds                ; restore DS.
    mov	cx,cursor_mode            ; current cursor mode.
    mov	ah,1                ; set cursor type.
    int	10h                ; match expected cursor shape.
    jmp	v_ret                ; return.

;--- Set the character generator block select register.

h1:
    jne	h2                ; not in range
    mov	dh,3
    mov	dl,seq_addr            ; sequencer

    mov	ax,1                ; AH=s_reset, AL=1
    call	out_dx

    mov	ah,s_cgen            ; char block register
    mov	al,bl                ; get the value
    call	out_dx                ; set it

    mov	ax,3                ; AH=s_reset, AL=3
    call	out_dx
h2:
    jmp	v_ret                ; return

ah11_alpha1:
    cmp	al,020h
    jae	ah11_graphics

    sub	al,010h                ; adjust to 0 - n
    cmp	al,02h                ; range check
    ja	h2                ; invalid call
    push	ax                ; save
    push	bx
    call	ch_gen                ; load the char gen
    call	set_regs
    pop	bx
    pop	ax                ; restore
    mov	ah,al                ; calling parameter
    or	ah,ah                ; user mode
    mov	al,bh
    jz	h13                ; do not set bytes/char
    mov	al,8                ; 8 x 8 font
    cmp	ah,1                ; is this call for monoc
    jne	h13                ; no, leave it at 8
    mov	al,14                ; monoc set
h13:
    sub	ah,ah                ; clear upper byte
    jmp	brk_1                ; continue

;--- Graphics-mode character generator services.

ah11_graphics:
    cmp	al,030h
    jae	ah11_inform
    sub	al,020h
    jnz	f10

; save the compatibility pointer for the upper-half graphics character set.

    srload	ds,0
    cli
    mov	word [ext_ptr] , bp
    mov	word [ext_ptr+2] , es
    sti
f11:
    jmp	v_ret
f10:
    push	dx
    srload	ds,0
    pop	dx
    cmp	al,03h                ; range check
    ja	f11
    dec	al
    jz	f19
    push	cs
    pop	es
    dec	al
    jnz	f13
    mov	cx,14
    mov	bp,cgmn            ; ROM 8 x 14 character set
    jmp	short f19
f13:
    mov	cx,8
    mov	bp,cgddot        ; ROM 8 x 8 double dot
f19:
    cli
    mov	word [grx_set] , bp
    mov	word [grx_set+2] , es
    sti
    call	dds
    mov	points,cx
    mov	al,bl
    mov	bx,rt
    or	al,al
    jnz	dr_3
    mov	al,dl
    jmp	dr_1
dr_3:
    cmp	al,3
    jbe	dr_2
    mov	al,2
dr_2:
    push	ds
    push	cs
    pop	ds
    xlat
    pop	ds
dr_1:
    dec	al
    mov	rows,al
    jmp	v_ret

rt:
    db	00,14,25,43


;--- Return character-generator information.

ah11_inform:
    cmp	al,030h
    je	f6
f5:
    jmp	v_ret
f6:
    mov	cx,points
    mov	dl,rows
    cmp	bh,7
    ja	f5
    cmp	bh,1
    ja	f7

    push	dx
    srload	ds,0
    pop	dx
    or	bh,bh
    jnz	f9
    les	bp,[ext_ptr]
    jmp	inform_out
f9:
    les	bp,[grx_set]
    jmp	inform_out

; BH=2..5 returns ROM table pointers.

f7:
    sub	bh,2
    mov	bl,bh
    sub	bh,bh
    sal	bx,1
    add	bx,tbl_5
    mov	bp,[cs:bx]
    push	cs
    pop	es

inform_out:
    pop	di
    pop	si
    pop	bx
    pop	ax                ; discard saved CX
    pop	ax                ; discard saved DX
    pop	ds
    pop	ax                ; discard saved ES
    pop	ax                ; discard saved BP
    iret

;--- Character generator table offsets.

tbl_5:
    dw	cgmn
    dw	cgddot
    dw	int_1f_1
    dw	cgmn_fdg

;--- Alternate select.

ah12:
    cmp	bl,010h                ; return active state
    jb	act_1
    je	act_3
    cmp	bl,020h                ; alternate print-screen hook
    je	act_2
    jmp	v_ret                ; invalid call
act_2:	; install new print-screen hook
    srload	ds,0
    cli
    mov	word [int5_ptr], print_screen
    mov	word [int5_ptr+2], cs
    sti
    jmp	v_ret
act_3:
    mov	bh,info                ; looking for monochrome bit
    and	bh,2                ; isolate
    shr	bh,1                ; adjust

    mov	al,info                ; looking for memory
    and	al,01100000B            ; memory bits
    mov	cl,5                ; shift count
    shr	al,cl                ; adjust mem value
    mov	bl,al                ; return register

    mov	cl,info_3            ; feature/switch
    mov	ch,cl                ; duplicate in CH
    and	cl,0Fh                ; mask off switch value
    shr	ch,1                ; move feature value
    shr	ch,1
    shr	ch,1
    shr	ch,1
    and	ch,0Fh                ; mask it

    pop	di
    pop	si
    pop	dx                ; discard BX
    pop	dx                ; discard CX
    pop	dx
    pop	ds
    pop	es
    pop	bp
    iret
ah12_x:
    jmp	v_ret                ; return
act_1:
str_outz:
    jmp	v_ret                ; return to caller

;--- Write string.

ah13:
    cmp	al,04                ; range check
    jae	str_outz            ; invalid parameter
    jcxz	str_outz
    push	bx                ; save register
    mov	bl,bh                ; get page to low byte
    sub	bh,bh
    sal	bx,1                ; word offset.
    mov	si,[bx + cursor_posn]    ; current cursor position.
    pop	bx                ; restore BX.
    push	si                ; save current position.

    push	ax
    mov	ax,0200h            ; set cursor position.
    int	10h
    pop	ax
str_1:
    push	cx
    push	bx
    push	ax
    xchg	ah,al
    mov	al,[es:bp]            ; next character.
    inc	bp
    cmp	al,0Dh                ; carriage return?
    je	str_cr_lf
    cmp	al,0Ah                ; line feed?
    je	str_cr_lf
    cmp	al,08h                ; backspace?
    je	str_cr_lf
    cmp	al,07h                ; bell?
    je	str_cr_lf
    mov	cx,1                ; one character.
    cmp	ah,2                ; attribute stored in string?
    jb	do_str                ; no.
    mov	bl,[es:bp]            ; attribute byte.
    inc	bp                ; next item in string.
do_str:
    mov	ah,09h                ; write char/attr.
    int	10h
    inc	dl                ; advance cursor column.
    cmp	dl,byte [crt_cols_addr]        ; column overflow?
    jb	str_2                ; not yet.
    cmp	dh,rows
    jne	str_3
    mov	ax,0E0Ah
    int	10h
    dec	dh
str_3:
    inc	dh                ; next row.
    sub	dl,dl                ; column zero.
str_2:
    mov	ax,0200h            ; set cursor.
    int	10h
    jmp short str_4
str_cr_lf:
    mov	ah,0Eh
    int	10h
    mov	bl,bh
    sub	bh,bh
    sal	bx,1                ; word offset.
    mov	dx,[bx + cursor_posn]    ; current cursor position.
str_4:
    pop	ax
    pop	bx
    pop	cx
    loop	str_1

    pop	dx                ; restore cursor position.
    cmp	al,1
    je	str_out
    cmp	al,3
    je	str_out
    mov	ax,0200h            ; set cursor position.
    int	10h
str_out:

                        ; fall through

v_ret:
    pop	di
    pop	si
    pop	bx
    pop	cx
    pop	dx
    pop	ds
    pop	es
    pop	bp
    iret


;--- INT 5 print screen. `status_byte`: 0=idle/success, 1=busy, FFh=printer error.
print_screen:
    sti	; Must run with interrupts enabled.
    push	ds            ; need low memory for status byte.
    push	ax            ; save scratch registers.
    push	bx
    push	cx            ; needed for screen bounds.
    push	dx            ; holds cursor position.
    call	dds
    cmp	status_byte,1        ; print already in progress?
    jz	exit            ; yes.
    mov	status_byte,1        ; mark print in progress.
    mov	ah,15            ; query current mode.
    int	10h            ; returns columns in AH and page in BH.
    mov	cl,ah            ; column count.
    mov	ch,rows            ; row count.
    inc	ch            ; convert to 1-based limit.
    call	crlf            ; prime printer with cr/lf.
    push	cx            ; save screen bounds.
    mov	ah,3            ; read current cursor.
    int	10h            ; preserve the position.
    pop	cx            ; restore screen bounds.
    push	dx            ; save original cursor position.
    xor	dx,dx            ; start at 0,0.
pri10:
    mov	ah,2            ; set cursor.
    int	10h
    mov	ah,8            ; read character.
    int	10h
    or	al,al            ; valid char?
    jnz	pri15            ; yes.
    mov	al,' '            ; substitute blank.
pri15:
    push	dx            ; save cursor position
    xor	dx,dx            ; indicate printer 1
    xor	ah,ah            ; print char in AL
    int	17h            ; print the character
    pop	dx            ; recall cursor position
    test	ah,029h            ; printer error?
    jnz	err10            ; jump if error detected
    inc	dl            ; advance to next column
    cmp	cl,dl            ; see if at end of line
    jnz	pri10            ; if not proceed
    xor	dl,dl            ; back to column 0
    mov	ah,dl            ; [AH]=0
    push	dx            ; save new cursor position
    call	crlf            ; line feed carriage return
    pop	dx            ; recall cursor position
    inc	dh            ; advance to next line
    cmp	ch,dh            ; finished?
    jnz	pri10            ; if not continue

    pop	dx            ; recall cursor position
    mov	ah,2            ; restore cursor
    int	10h            ; cursor position restored
    mov	status_byte,0        ; indicate finished
    jmp	short exit        ; exit the routine
err10:
    pop	dx            ; get cursor position
    mov	ah,2            ; restore cursor
    int	10h            ; cursor position restored
    mov	status_byte,0FFh    ; indicate error
exit:
    pop	dx            ; restore all the registers used
    pop	cx
    pop	bx
    pop	ax
    pop	ds
    iret

;--- Printer CR/LF helper.

crlf:
    xor	dx,dx            ; printer 0
    xor	ah,ah            ; send initial CR/LF
    mov	al,0Dh            ; CR
    int	17h            ; send it
    xor	ah,ah            ; now LF
    mov	al,0Ah            ; LF
    int	17h            ; send it
    ret
cgmn:
                            ; 8x14 font data
    db	000h,000h,000h,000h,000h,000h,000h,000h ; th_00
    db	000h,000h,000h,000h,000h,000h        ; bt_00
    db	000h,000h,07Eh,081h,0A5h,081h,081h,0BDh ; th_01
    db	099h,081h,07Eh,000h,000h,000h        ; bt_01
    db	000h,000h,07Eh,0FFh,0DBh,0FFh,0FFh,0C3h ; th_02
    db	0E7h,0FFh,07Eh,000h,000h,000h        ; bt_02
    db	000h,000h,000h,06Ch,0FEh,0FEh,0FEh,0FEh ; th_03
    db	07Ch,038h,010h,000h,000h,000h        ; bt_03
    db	000h,000h,000h,010h,038h,07Ch,0FEh,07Ch ; th_04
    db	038h,010h,000h,000h,000h,000h        ; bt_04
    db	000h,000h,018h,03Ch,03Ch,0E7h,0E7h,0E7h ; th_05
    db	018h,018h,03Ch,000h,000h,000h        ; bt_05
    db	000h,000h,018h,03Ch,07Eh,0FFh,0FFh,07Eh ; th_06
    db	018h,018h,03Ch,000h,000h,000h        ; bt_06
    db	000h,000h,000h,000h,000h,018h,03Ch,03Ch ; th_07
    db	018h,000h,000h,000h,000h,000h        ; bt_07
    db	0FFh,0FFh,0FFh,0FFh,0FFh,0E7h,0C3h,0C3h ; th_08
    db	0E7h,0FFh,0FFh,0FFh,0FFh,0FFh        ; bt_08
    db	000h,000h,000h,000h,03Ch,066h,042h,042h ; th_09
    db	066h,03Ch,000h,000h,000h,000h        ; bt_09
    db	0FFh,0FFh,0FFh,0FFh,0C3h,099h,0BDh,0BDh ; th_0a
    db	099h,0C3h,0FFh,0FFh,0FFh,0FFh        ; bt_0a
    db	000h,000h,01Eh,00Eh,01Ah,032h,078h,0CCh ; th_0b
    db	0CCh,0CCh,078h,000h,000h,000h        ; bt_0b
    db	000h,000h,03Ch,066h,066h,066h,03Ch,018h ; th_0c
    db	07Eh,018h,018h,000h,000h,000h        ; bt_0c
    db	000h,000h,03Fh,033h,03Fh,030h,030h,030h ; th_0d
    db	070h,0F0h,0E0h,000h,000h,000h        ; bt_0d
    db	000h,000h,07Fh,063h,07Fh,063h,063h,063h ; th_0e
    db	067h,0E7h,0E6h,0C0h,000h,000h        ; bt_0e
    db	000h,000h,018h,018h,0DBh,03Ch,0E7h,03Ch ; th_0f
    db	0DBh,018h,018h,000h,000h,000h        ; bt_0f

    db	000h,000h,080h,0C0h,0E0h,0F8h,0FEh,0F8h ; th_10
    db	0E0h,0C0h,080h,000h,000h,000h        ; bt_10
    db	000h,000h,002h,006h,00Eh,03Eh,0FEh,03Eh ; th_11
    db	00Eh,006h,002h,000h,000h,000h        ; bt_11
    db	000h,000h,018h,03Ch,07Eh,018h,018h,018h ; th_12
    db	07Eh,03Ch,018h,000h,000h,000h        ; bt_12
    db	000h,000h,066h,066h,066h,066h,066h,066h ; th_13
    db	000h,066h,066h,000h,000h,000h        ; bt_13
    db	000h,000h,07Fh,0DBh,0DBh,0DBh,07Bh,01Bh ; th_14
    db	01Bh,01Bh,01Bh,000h,000h,000h        ; bt_14
    db	000h,07Ch,0C6h,060h,038h,06Ch,0C6h,0C6h ; th_15
    db	06Ch,038h,00Ch,0C6h,07Ch,000h        ; bt_15
    db	000h,000h,000h,000h,000h,000h,000h,000h ; th_16
    db	0FEh,0FEh,0FEh,000h,000h,000h        ; bt_16
    db	000h,000h,018h,03Ch,07Eh,018h,018h,018h ; th_17
    db	07Eh,03Ch,018h,07Eh,000h,000h        ; bt_17
    db	000h,000h,018h,03Ch,07Eh,018h,018h,018h ; th_18
    db	018h,018h,018h,000h,000h,000h        ; bt_18
    db	000h,000h,018h,018h,018h,018h,018h,018h ; th_19
    db	07Eh,03Ch,018h,000h,000h,000h        ; bt_19
    db	000h,000h,000h,000h,018h,00Ch,0FEh,00Ch ; th_1a
    db	018h,000h,000h,000h,000h,000h        ; bt_1a
    db	000h,000h,000h,000h,030h,060h,0FEh,060h ; th_1b
    db	030h,000h,000h,000h,000h,000h        ; bt_1b
    db	000h,000h,000h,000h,000h,0C0h,0C0h,0C0h ; th_1c
    db	0FEh,000h,000h,000h,000h,000h        ; bt_1c
    db	000h,000h,000h,000h,028h,06Ch,0FEh,06Ch ; th_1d
    db	028h,000h,000h,000h,000h,000h        ; bt_1d
    db	000h,000h,000h,010h,038h,038h,07Ch,07Ch ; th_1e
    db	0FEh,0FEh,000h,000h,000h,000h        ; bt_1e
    db	000h,000h,000h,0FEh,0FEh,07Ch,07Ch,038h ; th_1f
    db	038h,010h,000h,000h,000h,000h        ; bt_1f

    db	000h,000h,000h,000h,000h,000h,000h,000h ; th_20 space
    db	000h,000h,000h,000h,000h,000h        ; bt_20 space
    db	000h,000h,018h,03Ch,03Ch,03Ch,018h,018h ; th_21 !
    db	000h,018h,018h,000h,000h,000h        ; bt_21 !
    db	000h,066h,066h,066h,024h,000h,000h,000h ; th_22 "
    db	000h,000h,000h,000h,000h,000h        ; bt_22 "
    db	000h,000h,06Ch,06Ch,0FEh,06Ch,06Ch,06Ch ; th_23 #
    db	0FEh,06Ch,06Ch,000h,000h,000h        ; bt_23 #
    db	018h,018h,07Ch,0C6h,0C2h,0C0h,07Ch,006h ; th_24 $
    db	086h,0C6h,07Ch,018h,018h,000h        ; bt_24 $
    db	000h,000h,000h,000h,0C2h,0C6h,00Ch,018h ; th_25 '%'
    db	030h,066h,0C6h,000h,000h,000h        ; bh_25 '%'
    db	000h,000h,038h,06Ch,06Ch,038h,076h,0DCh ; th_26 &
    db	0CCh,0CCh,076h,000h,000h,000h        ; bt_26 &
    db	000h,030h,030h,030h,060h,000h,000h,000h ; th_27 '
    db	000h,000h,000h,000h,000h,000h        ; bt_27 '
    db	000h,000h,00Ch,018h,030h,030h,030h,030h ; th_28 (
    db	030h,018h,00Ch,000h,000h,000h        ; bt_28 (
    db	000h,000h,030h,018h,00Ch,00Ch,00Ch,00Ch ; th_29 )
    db	00Ch,018h,030h,000h,000h,000h        ; bt_29 )
    db	000h,000h,000h,000h,066h,03Ch,0FFh,03Ch ; th_2a *
    db	066h,000h,000h,000h,000h,000h        ; bt_2a *
    db	000h,000h,000h,000h,018h,018h,07Eh,018h ; th_2b +
    db	018h,000h,000h,000h,000h,000h        ; bt_28 +
    db	000h,000h,000h,000h,000h,000h,000h,000h ; th_2c ,
    db	018h,018h,018h,030h,000h,000h        ; bt_2c ,
    db	000h,000h,000h,000h,000h,000h,0FEh,000h ; th_2d -
    db	000h,000h,000h,000h,000h,000h        ; bt_2d -
    db	000h,000h,000h,000h,000h,000h,000h,000h ; th_2e .
    db	000h,018h,018h,000h,000h,000h        ; bt_2e .
    db	000h,000h,002h,006h,00Ch,018h,030h,060h ; th_2f /
    db	0C0h,080h,000h,000h,000h,000h        ; bt_2f /

    db	000h,000h,07Ch,0C6h,0CEh,0DEh,0F6h,0E6h ; th_30 0
    db	0C6h,0C6h,07Ch,000h,000h,000h        ; bt_30 0
    db	000h,000h,018h,038h,078h,018h,018h,018h ; th_31 1
    db	018h,018h,07Eh,000h,000h,000h        ; bt_31 1
    db	000h,000h,07Ch,0C6h,006h,00Ch,018h,030h ; th_32 2
    db	060h,0C6h,0FEh,000h,000h,000h        ; bt_32 2
    db	000h,000h,07Ch,0C6h,006h,006h,03Ch,006h ; th_33 3
    db	006h,0C6h,07Ch,000h,000h,000h        ; bt_33 3
    db	000h,000h,00Ch,01Ch,03Ch,06Ch,0CCh,0FEh ; th_34 4
    db	00Ch,00Ch,01Eh,000h,000h,000h        ; bt_34 4
    db	000h,000h,0FEh,0C0h,0C0h,0C0h,0FCh,006h ; th_35 5
    db	006h,0C6h,07Ch,000h,000h,000h        ; bt_35 5
    db	000h,000h,038h,060h,0C0h,0C0h,0FCh,0C6h ; th_36 6
    db	0C6h,0C6h,07Ch,000h,000h,000h        ; bt_36 6
    db	000h,000h,0FEh,0C6h,006h,00Ch,018h,030h ; th_37 7
    db	030h,030h,030h,000h,000h,000h        ; bt_37 7
    db	000h,000h,07Ch,0C6h,0C6h,0C6h,07Ch,0C6h ; th_38 8
    db	0C6h,0C6h,07Ch,000h,000h,000h        ; bt_38 8
    db	000h,000h,07Ch,0C6h,0C6h,0C6h,07Eh,006h ; th_39 9
    db	006h,00Ch,078h,000h,000h,000h        ; bt_39 9
    db	000h,000h,000h,018h,018h,000h,000h,000h ; th_3a :
    db	018h,018h,000h,000h,000h,000h        ; bt_3a :
    db	000h,000h,000h,018h,018h,000h,000h,000h ; th_38 ;
    db	018h,018h,030h,000h,000h,000h        ; bt_38 ;
    db	000h,000h,006h,00Ch,018h,030h,060h,030h ; th_3c <
    db	018h,00Ch,006h,000h,000h,000h        ; bt_3c <
    db	000h,000h,000h,000h,000h,07Eh,000h,000h ; th_3d =
    db	07Eh,000h,000h,000h,000h,000h        ; bt_3d =
    db	000h,000h,060h,030h,018h,00Ch,006h,00Ch ; th_3e >
    db	018h,030h,060h,000h,000h,000h        ; bt_3e >
    db	000h,000h,07Ch,0C6h,0C6h,00Ch,018h,018h ; th_3f ?
    db	000h,018h,018h,000h,000h,000h        ; bt_3f ?

    db	000h,000h,07Ch,0C6h,0C6h,0DEh,0DEh,0DEh ; th_40 @
    db	0DCh,0C0h,07Ch,000h,000h,000h        ; bt_40 @
    db	000h,000h,010h,038h,06Ch,0C6h,0C6h,0FEh ; th_41 A
    db	0C6h,0C6h,0C6h,000h,000h,000h        ; bt_41 A
    db	000h,000h,0FCh,066h,066h,066h,07Ch,066h ; th_42 8
    db	066h,066h,0FCh,000h,000h,000h        ; bt_42 B
    db	000h,000h,03Ch,066h,0C2h,0C0h,0C0h,0C0h ; th_43 C
    db	0C2h,066h,03Ch,000h,000h,000h        ; bt_43 C
    db	000h,000h,0F8h,06Ch,066h,066h,066h,066h ; th_44 D
    db	066h,06Ch,0F8h,000h,000h,000h        ; bt_44 D
    db	000h,000h,0FEh,066h,062h,068h,078h,068h ; th_45 E
    db	062h,066h,0FEh,000h,000h,000h        ; bt_45 E
    db	000h,000h,0FEh,066h,062h,068h,078h,068h ; th_46 F
    db	060h,060h,0F0h,000h,000h,000h        ; bt_46 F
    db	000h,000h,03Ch,066h,0C2h,0C0h,0C0h,0DEh ; th_47 G
    db	0C6h,066h,03Ah,000h,000h,000h        ; bt_47 G
    db	000h,000h,0C6h,0C6h,0C6h,0C6h,0FEh,0C6h ; th_48 H
    db	0C6h,0C6h,0C6h,000h,000h,000h        ; bt_48 H
    db	000h,000h,03Ch,018h,018h,018h,018h,018h ; th_49 I
    db	018h,018h,03Ch,000h,000h,000h        ; bt_49 I
    db	000h,000h,01Eh,00Ch,00Ch,00Ch,00Ch,00Ch ; th_4a J
    db	0CCh,0CCh,078h,000h,000h,000h        ; bt_4a J
    db	000h,000h,0E6h,066h,06Ch,06Ch,078h,06Ch ; th_4b K
    db	06Ch,066h,0E6h,000h,000h,000h        ; bt_4b K
    db	000h,000h,0F0h,060h,060h,060h,060h,060h ; th_4c L
    db	062h,066h,0FEh,000h,000h,000h        ; bt_4c L
    db	000h,000h,0C6h,0EEh,0FEh,0FEh,0D6h,0C6h ; th_4d M
    db	0C6h,0C6h,0C6h,000h,000h,000h        ; bt_4d M
    db	000h,000h,0C6h,0E6h,0F6h,0FEh,0DEh,0CEh ; th_4e N
    db	0C6h,0C6h,0C6h,000h,000h,000h        ; bt_4e N
    db	000h,000h,038h,06Ch,0C6h,0C6h,0C6h,0C6h ; th_4f 0
    db	0C6h,06Ch,038h,000h,000h,000h        ; bt_4f 0

    db	000h,000h,0FCh,066h,066h,066h,07Ch,060h ; th_50 P
    db	060h,060h,0F0h,000h,000h,000h        ; bt_50 P
    db	000h,000h,07Ch,0C6h,0C6h,0C6h,0C6h,0D6h ; th_51 Q
    db	0DEh,07Ch,00Ch,00Eh,000h,000h        ; bt_51 Q
    db	000h,000h,0FCh,066h,066h,066h,07Ch,06Ch ; th_52 R
    db	066h,066h,0E6h,000h,000h,000h        ; bt_52 R
    db	000h,000h,07Ch,0C6h,0C6h,060h,038h,00Ch ; th_53 S
    db	0C6h,0C6h,07Ch,000h,000h,000h        ; bt_53 S
    db	000h,000h,07Eh,07Eh,05Ah,018h,018h,018h ; th_54 T
    db	018h,018h,03Ch,000h,000h,000h        ; bt_54 T
    db	000h,000h,0C6h,0C6h,0C6h,0C6h,0C6h,0C6h ; th_55 U
    db	0C6h,0C6h,07Ch,000h,000h,000h        ; bt_55 U
    db	000h,000h,0C6h,0C6h,0C6h,0C6h,0C6h,0C6h ; th_56 V
    db	06Ch,038h,010h,000h,000h,000h        ; bt_56 V
    db	000h,000h,0C6h,0C6h,0C6h,0C6h,0D6h,0D6h ; th_57 W
    db	0FEh,07Ch,06Ch,000h,000h,000h        ; bt_57 W
    db	000h,000h,0C6h,0C6h,06Ch,038h,038h,038h ; th_58 X
    db	06Ch,0C6h,0C6h,000h,000h,000h        ; bt_58 X
    db	000h,000h,066h,066h,066h,066h,03Ch,018h ; th_59 Y
    db	018h,018h,03Ch,000h,000h,000h        ; bt_59 Y
    db	000h,000h,0FEh,0C6h,08Ch,018h,030h,060h ; th_5a Z
    db	0C2h,0C6h,0FEh,000h,000h,000h        ; bt_5a Z
    db	000h,000h,03Ch,030h,030h,030h,030h,030h ; th_5b [
    db	030h,030h,03Ch,000h,000h,000h        ; bt_5b [
    db	000h,000h,080h,0C0h,0E0h,070h,038h,01Ch ; th_5c
    db	00Eh,006h,002h,000h,000h,000h        ; bt_5c
    db	000h,000h,03Ch,00Ch,00Ch,00Ch,00Ch,00Ch ; th_5d
    db	00Ch,00Ch,03Ch,000h,000h,000h        ; bt_5d
    db	010h,038h,06Ch,0C6h,000h,000h,000h,000h ; th_5e
    db	000h,000h,000h,000h,000h,000h        ; bt_5e
    db	000h,000h,000h,000h,000h,000h,000h,000h ; th_5f _
    db	000h,000h,000h,-000h,0FFh,000h        ; bt_5f _

    db	030h,030h,018h,000h,000h,000h,000h,000h ; th_60
    db	000h,000h,000h,000h,000h,000h        ; bt_60
    db	000h,000h,000h,000h,000h,078h,00Ch,07Ch ; th_61 lowercase a
    db	0CCh,0CCh,076h,000h,000h,000h        ; bt_61 lowercase a
    db	000h,000h,0E0h,060h,060h,078h,06Ch,066h ; th_62 lowercase b
    db	066h,066h,07Ch,000h,000h,000h        ; bt_62 lowercase b
    db	000h,000h,000h,000h,000h,07Ch,0C6h,0C0h ; th_63 lowercase c
    db	0C0h,0C6h,07Ch,000h,000h,000h        ; bt_63 lowercase c
    db	000h,000h,01Ch,00Ch,00Ch,03Ch,06Ch,0CCh ; th_64 lowercase d
    db	0CCh,0CCh,076h,000h,000h,000h        ; bt_64 lowercase d
    db	000h,000h,000h,000h,000h,07Ch,0C6h,0FEh ; th_65 lowercase e
    db	0C0h,0C6h,07Ch,000h,000h,000h        ; bt_65 lowercase e
    db	000h,000h,038h,06Ch,064h,060h,0F0h,060h ; th_66 lowercase f
    db	060h,060h,0F0h,000h,000h,000h        ; bt_66 lowercase f
    db	000h,000h,000h,000h,000h,076h,0CCh,0CCh ; th_67 lowercase g
    db	0CCh,07Ch,00Ch,0CCh,078h,000h        ; bt_67 lowercase g
    db	000h,000h,0E0h,060h,060h,06Ch,076h,066h ; th_68 lowercase h
    db	066h,066h,0E6h,000h,000h,000h        ; bt_68 lowercase h
    db	000h,000h,018h,018h,000h,038h,018h,018h ; th_69 lowercase i
    db	018h,018h,03Ch,000h,000h,000h        ; bt_69 lowercase i
    db	000h,000h,006h,006h,000h,00Eh,006h,006h ; th_6a lowercase j
    db	006h,006h,066h,066h,03Ch,000h        ; bt_6a lowercase j
    db	000h,000h,0E0h,060h,060h,066h,06Ch,078h ; th_6b lowercase k
    db	06Ch,066h,0E6h,000h,000h,000h        ; bt_6b lowercase k
    db	000h,000h,038h,018h,018h,018h,018h,018h ; th_6c lowercase l
    db	018h,018h,03Ch,000h,000h,000h        ; bt_6c lowercase l
    db	000h,000h,000h,000h,000h,0ECh,0FEh,0D6h ; th_6d lowercase m
    db	0D6h,0D6h,0C6h,000h,000h,000h        ; bt_6d lowercase m
    db	000h,000h,000h,000h,000h,0DCh,066h,066h ; th_6e lowercase n
    db	066h,066h,066h,000h,000h,000h        ; bt_6e lowercase n
    db	000h,000h,000h,000h,000h,07Ch,0C6h,0C6h ; th_6f lowercase o
    db	0C6h,0C6h,07Ch,000h,000h,000h        ; bt_6f lowercase o

    db	000h,000h,000h,000h,000h,0DCh,066h,066h ; th_70 lowercase p
    db	066h,07Ch,060h,060h,0F0h,000h        ; bt_70 lowercase p
    db	000h,000h,000h,000h,000h,076h,0CCh,0CCh ; th_71 lowercase q
    db	0CCh,07Ch,00Ch,00Ch,01Eh,000h        ; bt_71 lowercase q
    db	000h,000h,000h,000h,000h,0DCh,076h,066h ; th_72 lowercase r
    db	060h,060h,0F0h,000h,000h,000h        ; bt_72 lowercase r
    db	000h,000h,000h,000h,000h,07Ch,0C6h,070h ; th_73 lowercase s
    db	01Ch,0C6h,07Ch,000h,000h,000h        ; bt_73 lowercase s
    db	000h,000h,010h,030h,030h,0FCh,030h,030h ; th_74 lowercase t
    db	030h,036h,01Ch,000h,000h,000h        ; bt_74 lowercase t
    db	000h,000h,000h,000h,000h,0CCh,0CCh,0CCh ; th_75 lowercase u
    db	0CCh,0CCh,076h,000h,000h,000h        ; bt_75 lowercase u
    db	000h,000h,000h,000h,000h,066h,066h,066h ; th_76 lowercase v
    db	066h,03Ch,018h,000h,000h,000h        ; bt_76 lowercase v
    db	000h,000h,000h,000h,000h,0C6h,0C6h,0D6h ; th_77 lowercase w
    db	0D6h,0FEh,06Ch,000h,000h,000h        ; bt_77 lowercase w
    db	000h,000h,000h,000h,000h,0C6h,06Ch,038h ; th_78 lowercase x
    db	038h,06Ch,0C6h,000h,000h,000h        ; bt_78 lowercase x
    db	000h,000h,000h,000h,000h,0C6h,0C6h,0C6h ; th_79 lowercase y
    db	0C6h,07Eh,006h,00Ch,0F8h,000h        ; bt_79 lowercase y
    db	000h,000h,000h,000h,000h,0FEh,0CCh,018h ; th_7a lowercase z
    db	030h,066h,0FEh,000h,000h,000h        ; bt_7a lowercase z
    db	000h,000h,00Eh,018h,018h,018h,070h,018h ; th_7b left brace
    db	018h,018h,00Eh,000h,000h,000h        ; bt_7b left brace
    db	000h,000h,018h,018h,018h,018h,000h,018h ; th_7c |
    db	018h,018h,018h,000h,000h,000h        ; bt_7c |
    db	000h,000h,070h,018h,018h,018h,00Eh,018h ; th_7d right brace
    db	018h,018h,070h,000h,000h,000h        ; bt_7d right brace
    db	000h,000h,076h,0DCh,000h,000h,000h,000h ; th_7e tilde
    db	000h,000h,000h,000h,000h,000h        ; bt_7e tilde
    db	000h,000h,000h,000h,010h,038h,06Ch,0C6h ; th_7f delta
    db	0C6h,0FEh,000h,000h,000h,000h        ; bt_7f delta

    db	000h,000h,03Ch,066h,0C2h,0C0h,0C0h,0C2h ; th_80
    db	066h,03Ch,00Ch,006h,07Ch,000h        ; bt_80
    db	000h,000h,0CCh,0CCh,000h,0CCh,0CCh,0CCh ; th_81
    db	0CCh,0CCh,076h,000h,000h,000h        ; bt_81
    db	000h,00Ch,018h,030h,000h,07Ch,0C6h,0FEh ; th_82
    db	0C0h,0C6h,07Ch,000h,000h,000h        ; bt_82
    db	000h,010h,038h,06Ch,000h,078h,00Ch,07Ch ; th_83
    db	0CCh,0CCh,076h,000h,000h,000h        ; bt_83
    db	000h,000h,0CCh,0CCh,000h,078h,00Ch,07Ch ; th_84
    db	0CCh,0CCh,076h,000h,000h,000h        ; bt_84
    db	000h,060h,030h,018h,000h,078h,00Ch,07Ch ; th_85
    db	0CCh,0CCh,076h,000h,000h,000h        ; bt_85
    db	000h,038h,06Ch,038h,000h,078h,00Ch,07Ch ; th_86
    db	0CCh,0CCh,076h,000h,000h,000h        ; bt_86
    db	000h,000h,000h,000h,03Ch,066h,060h,066h ; th_87
    db	03Ch,00Ch,006h,03Ch,000h,000h        ; bt_87
    db	000h,010h,038h,06Ch,000h,07Ch,0C6h,0FEh ; th_88
    db	0C0h,0C6h,07Ch,000h,000h,000h        ; bt_88
    db	000h,000h,0CCh,0CCh,000h,07Ch,0C6h,0FEh ; th_89
    db	0C0h,0C6h,07Ch,000h,000h,000h        ; bt_89
    db	000h,060h,030h,018h,000h,07Ch,0C6h,0FEh ; th_8a
    db	0C0h,0C6h,07Ch,000h,000h,000h        ; bt_8a
    db	000h,000h,066h,066h,000h,038h,018h,018h ; th_8b
    db	018h,018h,03Ch,000h,000h,000h        ; bt_8b
    db	000h,018h,03Ch,066h,000h,038h,018h,018h ; th_8c
    db	018h,018h,03Ch,000h,000h,000h        ; bt_8c
    db	000h,060h,030h,018h,000h,038h,018h,018h ; th_8d
    db	018h,018h,03Ch,000h,000h,000h        ; bt_8d
    db	000h,0C6h,0C6h,010h,038h,06Ch,0C6h,0C6h ; th_8e
    db	0FEh,0C6h,0C6h,000h,000h,000h        ; bt_8e
    db	038h,06Ch,038h,000h,038h,06Ch,0C6h,0C6h ; th_8f
    db	0FEh,0C6h,0C6h,000h,000h,000h        ; bt_8f

    db	018h,030h,060h,000h,0FEh,066h,060h,07Ch ; th_90
    db	060h,066h,0FEh,000h,000h,000h        ; bt_90
    db	000h,000h,000h,000h,0CCh,076h,036h,07Eh ; th_91
    db	0D8h,0D8h,06Eh,000h,000h,000h        ; bt_91
    db	000h,000h,03Eh,06Ch,0CCh,0CCh,0FEh,0CCh ; th_92
    db	0CCh,0CCh,0CEh,000h,000h,000h        ; bt_92
    db	000h,010h,038h,06Ch,000h,07Ch,0C6h,0C6h ; th_93
    db	0C6h,0C6h,07Ch,000h,000h,000h        ; bt_93
    db	000h,000h,0C6h,0C6h,000h,07Ch,0C6h,0C6h ; th_94
    db	0C6h,0C6h,07Ch,000h,000h,000h        ; bt_94
    db	000h,060h,030h,018h,000h,07Ch,0C6h,0C6h ; th_95
    db	0C6h,0C6h,07Ch,000h,000h,000h        ; bt_95
    db	000h,030h,078h,0CCh,000h,0CCh,0CCh,0CCh ; th_96
    db	0CCh,0CCh,076h,000h,000h,000h        ; bt_96
    db	000h,060h,030h,018h,000h,0CCh,0CCh,0CCh ; th_97
    db	0CCh,0CCh,076h,000h,000h,000h        ; bt_97
    db	000h,000h,0C6h,0C6h,000h,0C6h,0C6h,0C6h ; th_98
    db	0C6h,07Eh,006h,00Ch,078h,000h        ; bt_98
    db	000h,0C6h,0C6h,038h,06Ch,0C6h,0C6h,0C6h ; th_99
    db	0C6h,06Ch,038h,000h,000h,000h        ; bt_99
    db	000h,0C6h,0C6h,000h,0C6h,0C6h,0C6h,0C6h ; th_9a
    db	0C6h,0C6h,07Ch,000h,000h,000h        ; bt_9a
    db	000h,018h,018h,03Ch,066h,060h,060h,066h ; th_9b
    db	03Ch,018h,018h,000h,000h,000h        ; bt_98
    db	000h,038h,06Ch,064h,060h,0F0h,060h,060h ; th_9c
    db	060h,0E6h,0FCh,000h,000h,000h        ; bt_9c
    db	000h,000h,066h,066h,03Ch,018h,07Eh,018h ; th_9d
    db	07Eh,018h,018h,000h,000h,000h        ; bt_9d
    db	000h,0F8h,0CCh,0CCh,0F8h,0C4h,0CCh,0DEh ; th_9e
    db	0CCh,0CCh,0C6h,000h,000h,000h        ; bt_9e
    db	000h,00Eh,01Bh,018h,018h,018h,07Eh,018h ; th_9f
    db	018h,018h,018h,0D8h,070h,000h        ; bt_9f

    db	000h,018h,030h,060h,000h,078h,00Ch,07Ch ; th_a0
    db	0CCh,0CCh,076h,000h,000h,000h        ; bt_a0
    db	000h,00Ch,018h,030h,000h,038h,018h,018h ; th_a1
    db	018h,018h,03Ch,000h,000h,000h        ; bt_a1
    db	000h,018h,030h,060h,000h,07Ch,0C6h,0C6h ; th_a2
    db	0C6h,0C6h,07Ch,000h,000h,000h        ; bt_a2
    db	000h,018h,030h,060h,000h,0CCh,0CCh,0CCh ; th_a3
    db	0CCh,0CCh,076h,000h,000h,000h        ; bt_a3
    db	000h,000h,076h,0DCh,000h,0DCh,066h,066h ; th_a4
    db	066h,066h,066h,000h,000h,000h        ; bt_a4
    db	076h,0DCh,000h,0C6h,0E6h,0F6h,0FEh,0DEh ; th_a5
    db	0CEh,0C6h,0C6h,000h,000h,000h        ; bt_a5
    db	000h,03Ch,06Ch,06Ch,03Eh,000h,07Eh,000h ; th_a6
    db	000h,000h,000h,000h,000h,000h        ; bt_a6
    db	000h,038h,06Ch,06Ch,038h,000h,07Ch,000h ; th_a7
    db	000h,000h,000h,000h,000h,000h        ; bt_a7
    db	000h,000h,030h,030h,000h,030h,030h,060h ; th_a8
    db	0C6h,0C6h,07Ch,000h,000h,000h        ; bt_ab
    db	000h,000h,000h,000h,000h,000h,0FEh,0C0h ; th_a9
    db	0C0h,0C0h,000h,000h,000h,000h        ; bt_a9
    db	000h,000h,000h,000h,000h,000h,0FEh,006h ; th_aa
    db	006h,006h,000h,000h,000h,000h        ; bt_aa
    db	000h,0C0h,0C0h,0C6h,0CCh,0D8h,030h,060h ; th_ab
    db	0DCh,086h,00Ch,018h,03Eh,000h        ; bt_ab
    db	000h,0C0h,0C0h,0C6h,0CCh,0D8h,030h,066h ; th_ac
    db	0CEh,09Eh,03Eh,006h,006h,000h        ; bt_ac
    db	000h,000h,018h,018h,000h,018h,018h,03Ch ; th_ad
    db	03Ch,03Ch,018h,000h,000h,000h        ; bt_ad
    db	000h,000h,000h,000h,036h,06Ch,0D8h,06Ch ; th_ae
    db	036h,000h,000h,000h,000h,000h        ; bt_ae
    db	000h,000h,000h,000h,0D8h,06Ch,036h,06Ch ; th_af
    db	0D8h,000h,000h,000h,000h,000h        ; bt_af

    db	011h,044h,011h,044h,011h,044h,011h,044h ; th_b0
    db	011h,044h,011h,044h,011h,044h        ; bt_b0
    db	055h,0AAh,055h,0AAh,055h,0AAh,055h,0AAh ; th_b1
    db	055h,0AAh,055h,0AAh,055h,0AAh        ; bt_b1
    db	0DDh,077h,0DDh,077h,0DDh,077h,0DDh,077h ; th_b2
    db	0DDh,077h,0DDh,077h,0DDh,077h        ; bt_b2
    db	018h,018h,018h,018h,018h,018h,018h,018h ; th_b3
    db	018h,018h,018h,018h,018h,018h        ; bt_b3
    db	018h,018h,018h,018h,018h,018h,018h,0F8h ; th_b4
    db	018h,018h,018h,018h,018h,018h        ; bt_b4
    db	018h,018h,018h,018h,018h,0F8h,018h,0F8h ; th_b5
    db	018h,018h,018h,018h,018h,018h        ; bt_b5
    db	036h,036h,036h,036h,036h,036h,036h,0F6h ; th_b6
    db	036h,036h,036h,036h,036h,036h        ; bt_b6
    db	000h,000h,000h,000h,000h,000h,000h,0FEh ; th_b7
    db	036h,036h,036h,036h,036h,036h        ; bt_b7
    db	000h,000h,000h,000h,000h,0F8h,018h,0F8h ; th_b8
    db	018h,018h,018h,018h,018h,018h        ; bt_b8
    db	036h,036h,036h,036h,036h,0F6h,006h,0F6h ; th_b9
    db	036h,036h,036h,036h,036h,036h        ; bt_b9
    db	036h,036h,036h,036h,036h,036h,036h,036h ; th_ba
    db	036h,036h,036h,036h,036h,036h        ; bt_ba
    db	000h,000h,000h,000h,000h,0FEh,006h,0F6h ; th_bb
    db	036h,036h,036h,036h,036h,036h        ; bt_bb
    db	036h,036h,036h,036h,036h,0F6h,006h,0FEh ; th_bc
    db	000h,000h,000h,000h,000h,000h        ; bt_bc
    db	036h,036h,036h,036h,036h,036h,036h,0FEh ; th_bd
    db	000h,000h,000h,000h,000h,000h        ; bt_bd
    db	018h,018h,018h,018h,018h,0F8h,018h,0F8h ; th_be
    db	000h,000h,000h,000h,000h,000h        ; bt_be
    db	000h,000h,000h,000h,000h,000h,000h,0F8h ; th_bf
    db	018h,018h,018h,018h,018h,018h        ; bt_bf

    db	018h,018h,018h,018h,018h,018h,018h,01Fh ; th_c0
    db	000h,000h,000h,000h,000h,000h        ; bt_c0
    db	018h,018h,018h,018h,018h,018h,018h,0FFh ; th_c1
    db	000h,000h,000h,000h,000h,000h        ; bt_c1
    db	000h,000h,000h,000h,000h,000h,000h,0FFh ; th_c2
    db	018h,018h,018h,018h,018h,018h        ; bt_c2
    db	018h,018h,018h,018h,018h,018h,018h,01Fh ; th_c3
    db	018h,018h,018h,018h,018h,018h        ; bt_c3
    db	000h,000h,000h,000h,000h,000h,000h,0FFh ; th_c4
    db	000h,000h,000h,000h,000h,000h        ; bt_c4
    db	018h,018h,018h,018h,018h,018h,018h,0FFh ; th_c5
    db	018h,018h,018h,018h,018h,018h        ; bt_c5
    db	018h,018h,018h,018h,018h,01Fh,018h,01Fh ; th_c6
    db	018h,018h,018h,018h,018h,018h        ; bt_c6
    db	036h,036h,036h,036h,036h,036h,036h,037h ; th_c7
    db	036h,036h,036h,036h,036h,036h        ; bt_c7
    db	036h,036h,036h,036h,036h,037h,030h,03Fh ; th_c8
    db	000h,000h,000h,000h,000h,000h        ; bt_c8
    db	000h,000h,000h,000h,000h,03Fh,030h,037h ; th_c9
    db	036h,036h,036h,036h,036h,036h        ; bt_c9
    db	036h,036h,036h,036h,036h,0F7h,000h,0FFh ; th_ca
    db	000h,000h,000h,000h,000h,000h        ; bt_ca
    db	000h,000h,000h,000h,000h,0FFh,000h,0F7h ; th_cb
    db	036h,036h,036h,036h,036h,036h        ; bt_cb
    db	036h,036h,036h,036h,036h,037h,030h,037h ; th_cc
    db	036h,036h,036h,036h,036h,036h        ; bt_cc
    db	000h,000h,000h,000h,000h,0FFh,000h,0FFh ; th_cd
    db	000h,000h,000h,000h,000h,000h        ; bt_cd
    db	036h,036h,036h,036h,036h,0F7h,000h,0F7h ; th_ce
    db	036h,036h,036h,036h,036h,036h        ; bt_ce
    db	018h,018h,018h,018h,018h,0FFh,000h,0FFh ; th_cf
    db	000h,000h,000h,000h,000h,000h        ; bt_cf

    db	036h,036h,036h,036h,036h,036h,036h,0FFh ; th_d0
    db	000h,000h,000h,000h,000h,000h        ; bt_d0
    db	000h,000h,000h,000h,000h,0FFh,000h,0FFh ; th_d1
    db	018h,018h,018h,018h,018h,018h        ; bt_d1
    db	000h,000h,000h,000h,000h,000h,000h,0FFh ; th_d2
    db	036h,036h,036h,036h,036h,036h        ; bt_d2
    db	036h,036h,036h,036h,036h,036h,036h,03Fh ; th_d3
    db	000h,000h,000h,000h,000h,000h        ; bt_03
    db	018h,018h,018h,018h,018h,01Fh,018h,01Fh ; th_d4
    db	000h,000h,000h,000h,000h,000h        ; bt_d4
    db	000h,000h,000h,000h,000h,01Fh,018h,01Fh ; th_d5
    db	018h,018h,018h,018h,018h,018h        ; bt_d5
    db	000h,000h,000h,000h,000h,000h,000h,03Fh ; th_d6
    db	036h,036h,036h,036h,036h,036h        ; bt_d6
    db	036h,036h,036h,036h,036h,036h,036h,0FFh ; th_d7
    db	036h,036h,036h,036h,036h,036h        ; bt_d7
    db	018h,018h,018h,018h,018h,0FFh,018h,0FFh ; th_d8
    db	018h,018h,018h,018h,018h,018h        ; bt_d8
    db	018h,018h,018h,018h,018h,018h,018h,0F8h ; th_d9
    db	000h,000h,000h,000h,000h,000h        ; bt_d9
    db	000h,000h,000h,000h,000h,000h,000h,01Fh ; th_da
    db	018h,018h,018h,018h,018h,018h        ; bt_da
    db	0FFh,0FFh,0FFh,0FFh,0FFh,0FFh,0FFh,0FFh ; th_db
    db	0FFh,0FFh,0FFh,0FFh,0FFh,0FFh        ; bt_db
    db	000h,000h,000h,000h,000h,000h,000h,0FFh ; th_dc
    db	0FFh,0FFh,0FFh,0FFh,0FFh,0FFh        ; bt_dc
    db	0F0h,0F0h,0F0h,0F0h,0F0h,0F0h,0F0h,0F0h ; th_dd
    db	0F0h,0F0h,0F0h,0F0h,0F0h,0F0h        ; bt_dd
    db	00Fh,00Fh,00Fh,00Fh,00Fh,00Fh,00Fh,00Fh ; th_de
    db	00Fh,00Fh,00Fh,00Fh,00Fh,00Fh        ; bt_de
    db	0FFh,0FFh,0FFh,0FFh,0FFh,0FFh,0FFh,000h ; th_df
    db	000h,000h,000h,000h,000h,000h        ; bt_df

    db	000h,000h,000h,000h,000h,076h,0DCh,0D8h ; th_e0
    db	0D8h,0DCh,076h,000h,000h,000h        ; bt_e0
    db	000h,000h,000h,000h,07Ch,0C6h,0FCh,0C6h ; th_e1
    db	0C6h,0FCh,0C0h,0C0h,040h,000h        ; bt_e1
    db	000h,000h,0FEh,0C6h,0C6h,0C0h,0C0h,0C0h ; th_e2
    db	0C0h,0C0h,0C0h,000h,000h,000h        ; bt_e2
    db	000h,000h,000h,000h,0FEh,06Ch,06Ch,06Ch ; th_e3
    db	06Ch,06Ch,06Ch,000h,000h,000h        ; bt_e3
    db	000h,000h,0FEh,0C6h,060h,030h,018h,030h ; th_e4
    db	060h,0C6h,0FEh,000h,000h,000h        ; bt_e4
    db	000h,000h,000h,000h,000h,07Eh,0D8h,0D8h ; th_e5
    db	0D8h,0D8h,070h,000h,000h,000h        ; bt_e5
    db	000h,000h,000h,000h,066h,066h,066h,066h ; th_e6
    db	07Ch,060h,060h,0C0h,000h,000h        ; bt_e6
    db	000h,000h,000h,000h,076h,0DCh,018h,018h ; th_e7
    db	018h,018h,018h,000h,000h,000h        ; bt_e7
    db	000h,000h,07Eh,018h,03Ch,066h,066h,066h ; th_e8
    db	03Ch,018h,07Eh,000h,000h,000h        ; bt_e8
    db	000h,000h,038h,06Ch,0C6h,0C6h,0FEh,0C6h ; th_e9
    db	0C6h,06Ch,038h,000h,000h,000h        ; bt_e9
    db	000h,000h,038h,06Ch,0C6h,0C6h,0C6h,06Ch ; th_ea
    db	06Ch,06Ch,0EEh,000h,000h,000h        ; bt_ea
    db	000h,000h,01Eh,030h,018h,00Ch,03Eh,066h ; th_eb
    db	066h,066h,03Ch,000h,000h,000h        ; bt_eb
    db	000h,000h,000h,000h,000h,07Eh,0DBh,0DBh ; th_ec
    db	07Eh,000h,000h,000h,000h,000h        ; bt_ec
    db	000h,000h,003h,006h,07Eh,0DBh,0DBh,0F3h ; th_ed
    db	07Eh,060h,0C0h,000h,000h,000h        ; bt_ed
    db	000h,000h,01Ch,030h,060h,060h,07Ch,060h ; th_ee
    db	060h,030h,01Ch,000h,000h,000h        ; bt_ee
    db	000h,000h,000h,07Ch,0C6h,0C6h,0C6h,0C6h ; th_ef
    db	0C6h,0C6h,0C6h,000h,000h,000h        ; bt_ef

    db	000h,000h,000h,0FEh,000h,000h,0FEh,000h ; th_f0
    db	000h,0FEh,000h,000h,000h,000h        ; bt_f0
    db	000h,000h,000h,018h,018h,07Eh,018h,018h ; th_f1
    db	000h,000h,0FFh,000h,000h,000h        ; bt_f1
    db	000h,000h,030h,018h,00Ch,006h,00Ch,018h ; th_f2
    db	030h,000h,07Eh,000h,000h,000h        ; bt_f2
    db	000h,000h,00Ch,018h,030h,060h,030h,018h ; th_f3
    db	00Ch,000h,07Eh,000h,000h,000h        ; bt_f3
    db	000h,000h,00Eh,01Bh,01Bh,018h,018h,018h ; th_f4
    db	018h,018h,018h,018h,018h,018h        ; bt_f4
    db	018h,018h,018h,018h,018h,018h,018h,018h ; th_f5
    db	0D8h,0D8h,070h,000h,000h,000h        ; bt_f5
    db	000h,000h,000h,018h,018h,000h,07Eh,000h ; th_f6
    db	018h,018h,000h,000h,000h,000h        ; bt_f6
    db	000h,000h,000h,000h,076h,0DCh,000h,076h ; th_f7
    db	0DCh,000h,000h,000h,000h,000h        ; bt_f7
    db	000h,038h,06Ch,06Ch,038h,000h,000h,000h ; th_f8
    db	000h,000h,000h,000h,000h,000h        ; bt_f8
    db	000h,000h,000h,000h,000h,000h,018h,018h ; th_f9
    db	000h,000h,000h,000h,000h,000h        ; bt_f9
    db	000h,000h,000h,000h,000h,000h,000h,018h ; th_fa
    db	000h,000h,000h,000h,000h,000h        ; bt_fa
    db	000h,00Fh,00Ch,00Ch,00Ch,00Ch,00Ch,0ECh ; th_fb
    db	06Ch,03Ch,01Ch,000h,000h,000h        ; bt_fb
    db	000h,0D8h,06Ch,06Ch,06Ch,06Ch,06Ch,000h ; th_fc
    db	000h,000h,000h,000h,000h,000h        ; bt_fc
    db	000h,070h,0D8h,030h,060h,0C8h,0F8h,000h ; th_fd
    db	000h,000h,000h,000h,000h,000h        ; bt_fd
    db	000h,000h,000h,000h,07Ch,07Ch,07Ch,07Ch ; th_fe
    db	07Ch,07Ch,000h,000h,000h,000h        ; bt_fe
    db	000h,000h,000h,000h,000h,000h,000h,000h ; th_ff
    db	000h,000h,000h,000h,000h,000h        ; bt_ff
cgmn_fdg:

; Replacement table format
;    db    xxh    where xx is the hex code for the following char
;    db    [bytes 0 - 13 of that character]
;    ...
;    db    00h    indicates no more replacements


    db	01Dh                    ;
    db	000h,000h,000h,000h,024h,066h,0FFh,066h ; th_1d
    db	024h,000h,000h,000h,000h,000h        ; bt_1d
    db	022h                    ;
    db	000h,063h,063h,063h,022h,000h,000h,000h ; th_22 "
    db	000h,000h,000h,000h,000h,000h        ; bt_22 "
    db	02Bh                    ;
    db	000h,000h,000h,018h,018h,018h,0FFh,018h ; th_2b +
    db	018h,018h,000h,000h,000h,000h        ; bt_2b +
    db	02Dh                    ;
    db	000h,000h,000h,000h,000h,000h,0FFh,000h ; th_2d -
    db	000h,000h,000h,000h,000h,000h        ; bt_2d -
    db	04Dh                    ;
    db	000h,000h,0C3h,0E7h,0FFh,0DBh,0C3h,0C3h ; th_4d M
    db	0C3h,0C3h,0C3h,000h,000h,000h        ; bt_4d M
    db	054h                    ;
    db	000h,000h,0FFh,0DBh,099h,018h,018h,018h ; th_54 T
    db	018h,018h,03Ch,000h,000h,000h        ; bt_54 T
    db	056h                    ;
    db	000h,000h,0C3h,0C3h,0C3h,0C3h,0C3h,0C3h ; th_56 V
    db	066h,03Ch,018h,000h,000h,000h        ; bt_56 V
    db	057h                    ;
    db	000h,000h,0C3h,0C3h,0C3h,0C3h,0DBh,0DBh ; th_57 W
    db	0FFh,066h,066h,000h,000h,000h        ; bt_57 W
    db	058h                    ;
    db	000h,000h,0C3h,0C3h,066h,03Ch,018h,03Ch ; th_58 X
    db	066h,0C3h,0C3h,000h,000h,000h        ; bt_58 X
    db	059h                    ;
    db	000h,000h,0C3h,0C3h,0C3h,066h,03Ch,018h ; th_59 Y
    db	018h,018h,03Ch,000h,000h,000h        ; bt_59 Y
    db	05Ah                    ;
    db	000h,000h,0FFh,0C3h,086h,00Ch,018h,030h ; th_5a Z
    db	061h,0C3h,0FFh,000h,000h,000h        ; bt_5a Z
    db	06Dh                    ;
    db	000h,000h,000h,000h,000h,0E6h,0FFh,0DBh ; th_60 lowercase m
    db	0DBh,0DBh,0DBh,000h,000h,000h        ; bt_60 lowercase m
    db	076h                    ;
    db	000h,000h,000h,000h,000h,0C3h,0C3h,0C3h ; th_76 lowercase v
    db	066h,03Ch,018h,000h,000h,000h        ; bt_76 lowercase v
    db	077h                    ;
    db	000h,000h,000h,000h,000h,0C3h,0C3h,0DBh ; th_77 lowercase w
    db	0DBh,0FFh,066h,000h,000h,000h        ; bt_77 lowercase w
    db	091h                    ;
    db	000h,000h,000h,000h,06Eh,03Bh,01Bh,07Eh ; th_91
    db	0D8h,0DCh,077h,000h,000h,000h        ; bt_91
    db	09Bh                    ;
    db	000h,018h,018h,07Eh,0C3h,0C0h,0C0h,0C3h ; th_9b
    db	07Eh,018h,018h,000h,000h,000h        ; bt_98
    db	09Dh                    ;
    db	000h,000h,0C3h,066h,03Ch,018h,0FFh,018h ; th_9d
    db	0FFh,018h,018h,000h,000h,000h        ; bt_9d
    db	09Eh                    ;
    db	000h,0FCh,066h,066h,07Ch,062h,066h,06Fh ; th_9e
    db	066h,066h,0F3h,000h,000h,000h        ; bt_9e
    db	0F1h                    ;
    db	000h,000h,018h,018h,018h,0FFh,018h,018h ; th_f1
    db	018h,000h,0FFh,000h,000h,000h        ; bt_f1
    db	0F6h                    ;
    db	000h,000h,018h,018h,000h,000h,0FFh,000h ; th_f6
    db	000h,018h,018h,000h,000h,000h        ; bt_f6
    db	000h                    ; no more
cgddot:
                            ; 8x8 double-dot font data
    db	000h,000h,000h,000h,000h,000h,000h,000h ; d_00
    db	07Eh,081h,0A5h,081h,0BDh,099h,081h,07Eh ; d_01
    db	07Eh,0FFh,0DBh,0FFh,0C3h,0E7h,0FFh,07Eh ; d_02
    db	06Ch,0FEh,0FEh,0FEh,07Ch,038h,010h,000h ; d_03
    db	010h,038h,07Ch,0FEh,07Ch,038h,010h,000h ; d_04
    db	038h,07Ch,038h,0FEh,0FEh,07Ch,038h,07Ch ; d_05
    db	010h,010h,038h,07Ch,0FEh,07Ch,038h,07Ch ; d_06
    db	000h,000h,018h,03Ch,03Ch,018h,000h,000h ; d_07
    db	0FFh,0FFh,0E7h,0C3h,0C3h,0E7h,0FFh,0FFh ; d_08
    db	000h,03Ch,066h,042h,042h,066h,03Ch,000h ; d_09
    db	0FFh,0C3h,099h,0BDh,0BDh,099h,0C3h,0FFh ; d_0a
    db	00Fh,007h,00Fh,07Dh,0CCh,0CCh,0CCh,078h ; d_0b
    db	03Ch,066h,066h,066h,03Ch,018h,07Eh,018h ; d_0c
    db	03Fh,033h,03Fh,030h,030h,070h,0F0h,0E0h ; d_0d
    db	07Fh,063h,07Fh,063h,063h,067h,0E6h,0C0h ; d_0e
    db	099h,05Ah,03Ch,0E7h,0E7h,03Ch,05Ah,099h ; d_0f

    db	080h,0E0h,0F8h,0FEh,0F8h,0E0h,080h,000h ; d_10
    db	002h,00Eh,03Eh,0FEh,03Eh,00Eh,002h,000h ; d_11
    db	018h,03Ch,07Eh,018h,018h,07Eh,03Ch,018h ; d_12
    db	066h,066h,066h,066h,066h,000h,066h,000h ; d_13
    db	07Fh,0DBh,0DBh,07Bh,01Bh,01Bh,01Bh,000h ; d_14
    db	03Eh,063h,038h,06Ch,06Ch,038h,0CCh,078h ; d_15
    db	000h,000h,000h,000h,07Eh,07Eh,07Eh,000h ; d_16
    db	018h,03Ch,07Eh,018h,07Eh,03Ch,018h,0FFh ; d_17
    db	018h,03Ch,07Eh,018h,018h,018h,018h,000h ; d_18
    db	018h,018h,018h,018h,07Eh,03Ch,018h,000h ; d_19
    db	000h,018h,00Ch,0FEh,00Ch,018h,000h,000h ; d_1a
    db	000h,030h,060h,0FEh,060h,030h,000h,000h ; d_1b
    db	000h,000h,0C0h,0C0h,0C0h,0FEh,000h,000h ; d_1c
    db	000h,024h,066h,0FFh,066h,024h,000h,000h ; d_1d
    db	000h,018h,03Ch,07Eh,0FFh,0FFh,000h,000h ; d_1e
    db	000h,0FFh,0FFh,07Eh,03Ch,018h,000h,000h ; d_1f

    db	000h,000h,000h,000h,000h,000h,000h,000h ; space d_20
    db	030h,078h,078h,030h,030h,000h,030h,000h ; ! d_21
    db	06Ch,06Ch,06Ch,000h,000h,000h,000h,000h ; " d_22
    db	06Ch,06Ch,0FEh,06Ch,0FEh,06Ch,06Ch,000h ; # d_23
    db	030h,07Ch,0C0h,078h,00Ch,0F8h,030h,000h ; $ d_24
    db	000h,0C6h,0CCh,018h,030h,066h,0C6h,000h ; percent d_25
    db	038h,06Ch,038h,076h,0DCh,0CCh,076h,000h ; & d_26
    db	060h,060h,0C0h,000h,000h,000h,000h,000h ; ' d_27
    db	018h,030h,060h,060h,060h,030h,018h,000h ; ( d_28
    db	060h,030h,018h,018h,018h,030h,060h,000h ; ) d_29
    db	000h,066h,03Ch,0FFh,03Ch,066h,000h,000h ; * d_2a
    db	000h,030h,030h,0FCh,030h,030h,000h,000h ; + d_2b
    db	000h,000h,000h,000h,000h,030h,030h,060h ; , d_2c
    db	000h,000h,000h,0FCh,000h,000h,000h,000h ; - d_2d
    db	000h,000h,000h,000h,000h,030h,030h,000h ; . d_2e
    db	006h,00Ch,018h,030h,060h,0C0h,080h,000h ; / d_2f

    db	07Ch,0C6h,0CEh,0DEh,0F6h,0E6h,07Ch,000h ; 0 d_30
    db	030h,070h,030h,030h,030h,030h,0FCh,000h ; 1 d_31
    db	078h,0CCh,00Ch,038h,060h,0CCh,0FCh,000h ; 2 d_32
    db	078h,0CCh,00Ch,038h,00Ch,0CCh,078h,000h ; 3 d_33
    db	01Ch,03Ch,06Ch,0CCh,0FEh,00Ch,01Eh,000h ; 4 d_34
    db	0FCh,0C0h,0F8h,00Ch,00Ch,0CCh,078h,000h ; 5 d_35
    db	038h,060h,0C0h,0F8h,0CCh,0CCh,078h,000h ; 6 d_36
    db	0FCh,0CCh,00Ch,018h,030h,030h,030h,000h ; 7 d_37
    db	078h,0CCh,0CCh,078h,0CCh,0CCh,078h,000h ; 8 d_38
    db	078h,0CCh,0CCh,07Ch,00Ch,018h,070h,000h ; 9 d_39
    db	000h,030h,030h,000h,000h,030h,030h,000h ; : d_3a
    db	000h,030h,030h,000h,000h,030h,030h,060h ; ; d_3b
    db	018h,030h,060h,0C0h,060h,030h,018h,000h ; < d_3c
    db	000h,000h,0FCh,000h,000h,0FCh,000h,000h ; = d_3d
    db	060h,030h,018h,00Ch,018h,030h,060h,000h ; > d_3e
    db	078h,0CCh,00Ch,018h,030h,000h,030h,000h ; ? d_3f

    db	07Ch,0C6h,0DEh,0DEh,0DEh,0C0h,078h,000h ; @ d_40
    db	030h,078h,0CCh,0CCh,0FCh,0CCh,0CCh,000h ; A d_41
    db	0FCh,066h,066h,07Ch,066h,066h,0FCh,000h ; B d_42
    db	03Ch,066h,0C0h,0C0h,0C0h,066h,03Ch,000h ; C d_43
    db	0F8h,06Ch,066h,066h,066h,06Ch,0F8h,000h ; 0 d_44
    db	0FEh,062h,068h,078h,068h,062h,0FEh,000h ; E d_45
    db	0FEh,062h,068h,078h,068h,060h,0F0h,000h ; F d_46
    db	03Ch,066h,0C0h,0C0h,0CEh,066h,03Eh,000h ; G d_47
    db	0CCh,0CCh,0CCh,0FCh,0CCh,0CCh,0CCh,000h ; H d_48
    db	078h,030h,030h,030h,030h,030h,078h,000h ; I d_49
    db	01Eh,00Ch,00Ch,00Ch,0CCh,0CCh,078h,000h ; J d_4a
    db	0E6h,066h,06Ch,078h,06Ch,066h,0E6h,000h ; K d_4b
    db	0F0h,060h,060h,060h,062h,066h,0FEh,000h ; L d_4c
    db	0C6h,0EEh,0FEh,0FEh,0D6h,0C6h,0C6h,000h ; M d_4d
    db	0C6h,0E6h,0F6h,0DEh,0CEh,0C6h,0C6h,000h ; N d_4e
    db	038h,06Ch,0C6h,0C6h,0C6h,06Ch,038h,000h ; O d_4f

    db	0FCh,066h,066h,07Ch,060h,060h,0F0h,000h ; P d_50
    db	078h,0CCh,0CCh,0CCh,0DCh,078h,01Ch,000h ; Q d_51
    db	0FCh,066h,066h,07Ch,06Ch,066h,0E6h,000h ; R d_52
    db	078h,0CCh,0E0h,070h,01Ch,0CCh,078h,000h ; S d_53
    db	0FCh,0B4h,030h,030h,030h,030h,078h,000h ; T d_54
    db	0CCh,0CCh,0CCh,0CCh,0CCh,0CCh,0FCh,000h ; u d 55
    db	0CCh,0CCh,0CCh,0CCh,0CCh,078h,030h,000h ; V d_56
    db	0C6h,0C6h,0C6h,0D6h,0FEh,0EEh,0C6h,000h ; W d_57
    db	0C6h,0C6h,06Ch,038h,038h,06Ch,0C6h,000h ; X d_58
    db	0CCh,0CCh,0CCh,078h,030h,030h,078h,000h ; Y d_59
    db	0FEh,0C6h,08Ch,018h,032h,066h,0FEh,000h ; Z d_5a
    db	078h,060h,060h,060h,060h,060h,078h,000h ; [ d_5b
    db	0C0h,060h,030h,018h,00Ch,006h,002h,000h ; backslash d_5c
    db	078h,018h,018h,018h,018h,018h,078h,000h ; ] d_5d
    db	010h,038h,06Ch,0C6h,000h,000h,000h,000h ; circumflex d_5e
    db	000h,000h,000h,000h,000h,000h,000h,0FFh ; _ d_5f

    db	030h,030h,018h,000h,000h,000h,000h,000h ; ' d_60
    db	000h,000h,078h,00Ch,07Ch,0CCh,076h,000h ; lower case a d_61
    db	0E0h,060h,060h,07Ch,066h,066h,0DCh,000h ; lowercase b d_62
    db	000h,000h,078h,0CCh,0C0h,0CCh,078h,000h ; lowercase c d_63
    db	01Ch,00Ch,00Ch,07Ch,0CCh,0CCh,076h,000h ; lowercase d d_64
    db	000h,000h,078h,0CCh,0FCh,0C0h,078h,000h ; lowercase e d_65
    db	038h,06Ch,060h,0F0h,060h,060h,0F0h,000h ; lowercase f d_66
    db	000h,000h,076h,0CCh,0CCh,07Ch,00Ch,0F8h ; lowercase g d_67
    db	0E0h,060h,06Ch,076h,066h,066h,0E6h,000h ; lowercase h d_68
    db	030h,000h,070h,030h,030h,030h,078h,000h ; lowercase i d_69
    db	00Ch,000h,00Ch,00Ch,00Ch,0CCh,0CCh,078h ; lowercase j d_6a
    db	0E0h,060h,066h,06Ch,078h,06Ch,0E6h,000h ; lowercase k d_6b
    db	070h,030h,030h,030h,030h,030h,078h,000h ; lowercase l d_6c
    db	000h,000h,0CCh,0FEh,0FEh,0D6h,0C6h,000h ; lowercase m d_6d
    db	000h,000h,0F8h,0CCh,0CCh,0CCh,0CCh,000h ; lowercase n d_6e
    db	000h,000h,078h,0CCh,0CCh,0CCh,078h,000h ; lowercase 0 d_6f

    db	000h,000h,0DCh,066h,066h,07Ch,060h,0F0h ; lowercase p d_70
    db	000h,000h,076h,0CCh,0CCh,07Ch,00Ch,01Eh ; lowercase q d_71
    db	000h,000h,0DCh,076h,066h,060h,0F0h,000h ; lowercase r d_72
    db	000h,000h,07Ch,0C0h,078h,00Ch,0F8h,000h ; lowercase s d_73
    db	010h,030h,07Ch,030h,030h,034h,018h,000h ; lowercase t d_74
    db	000h,000h,0CCh,0CCh,0CCh,0CCh,076h,000h ; lowercase u d_75
    db	000h,000h,0CCh,0CCh,0CCh,078h,030h,000h ; lowercase v d_76
    db	000h,000h,0C6h,0D6h,0FEh,0FEh,06Ch,000h ; lowercase w d_77
    db	000h,000h,0C6h,06Ch,038h,06Ch,0C6h,000h ; lowercase x d_78
    db	000h,000h,0CCh,0CCh,0CCh,07Ch,00Ch,0F8h ; lowercase y d_79
    db	000h,000h,0FCh,098h,030h,064h,0FCh,000h ; lowercase z d_7a
    db	01Ch,030h,030h,0E0h,030h,030h,01Ch,000h ; left brace d_78
    db	018h,018h,018h,000h,018h,018h,018h,000h ; | d_7c
    db	0E0h,030h,030h,01Ch,030h,030h,0E0h,000h ; right brace d_7d
    db	076h,0DCh,000h,000h,000h,000h,000h,000h ; tilde d_7e
    db	000h,010h,038h,06Ch,0C6h,0C6h,0FEh,000h ; delta d_7f

int_1f_1:
    db	078h,0CCh,0C0h,0CCh,078h,018h,00Ch,078h ;  d_80
    db	000h,0CCh,000h,0CCh,0CCh,0CCh,07Eh,000h ;  d_81
    db	01Ch,000h,078h,0CCh,0FCh,0C0h,078h,000h ;  d_82
    db	07Eh,0C3h,03Ch,006h,03Eh,066h,03Fh,000h ;  d_83
    db	0CCh,000h,078h,00Ch,07Ch,0CCh,07Eh,000h ;  d_84
    db	0E0h,000h,078h,00Ch,07Ch,0CCh,07Eh,000h ;  d_85
    db	030h,030h,078h,00Ch,07Ch,0CCh,07Eh,000h ;  d_86
    db	000h,000h,078h,0C0h,0C0h,078h,00Ch,038h ;  d_87
    db	07Eh,0C3h,03Ch,066h,07Eh,060h,03Ch,000h ;  d_88
    db	0CCh,000h,078h,0CCh,0FCh,0C0h,078h,000h ;  d_89
    db	0E0h,000h,078h,0CCh,0FCh,0C0h,078h,000h ;  d_8a
    db	0CCh,000h,070h,030h,030h,030h,078h,000h ;  d_8b
    db	07Ch,0C6h,038h,018h,018h,018h,03Ch,000h ;  d_8c
    db	0E0h,000h,070h,030h,030h,030h,078h,000h ;  d_8d
    db	0C6h,038h,06Ch,0C6h,0FEh,0C6h,0C6h,000h ;  d_8e
    db	030h,030h,000h,078h,0CCh,0FCh,0CCh,000h ;  d_8f

    db	01Ch,000h,0FCh,060h,078h,060h,0FCh,000h ;  d_90
    db	000h,000h,07Fh,00Ch,07Fh,0CCh,07Fh,000h ;  d_91
    db	03Eh,06Ch,0CCh,0FEh,0CCh,0CCh,0CEh,000h ;  d_92
    db	078h,0CCh,000h,078h,0CCh,0CCh,078h,000h ;  d_93
    db	000h,0CCh,000h,078h,0CCh,0CCh,078h,000h ;  d_94
    db	000h,0E0h,000h,078h,0CCh,0CCh,078h,000h ;  d_95
    db	078h,0CCh,000h,0CCh,0CCh,0CCh,07Eh,000h ;  d_96
    db	000h,0E0h,000h,0CCh,0CCh,0CCh,07Eh,000h ;  d_97
    db	000h,0CCh,000h,0CCh,0CCh,07Ch,00Ch,0F8h ;  d_98
    db	0C3h,018h,03Ch,066h,066h,03Ch,018h,000h ;  d_99
    db	0CCh,000h,0CCh,0CCh,0CCh,0CCh,078h,000h ;  d_9a
    db	018h,018h,07Eh,0C0h,0C0h,07Eh,018h,018h ;  d_9b
    db	038h,06Ch,064h,0F0h,060h,0E6h,0FCh,000h ;  d_9c
    db	0CCh,0CCh,078h,0FCh,030h,0FCh,030h,030h ;  d_9d
    db	0F8h,0CCh,0CCh,0FAh,0C6h,0CFh,0C6h,0C7h ;  d_9e
    db	00Eh,01Bh,018h,03Ch,018h,018h,0D8h,070h ;  d_9f

    db	01Ch,000h,078h,00Ch,07Ch,0CCh,07Eh,000h ;  d_a0
    db	038h,000h,070h,030h,030h,030h,078h,000h ;  d_a1
    db	000h,01Ch,000h,078h,0CCh,0CCh,078h,000h ;  d_a2
    db	000h,01Ch,000h,0CCh,0CCh,0CCh,07Eh,000h ;  d_a3
    db	000h,0F8h,000h,0F8h,0CCh,0CCh,0CCh,000h ;  d_a4
    db	0FCh,000h,0CCh,0ECh,0FCh,0DCh,0CCh,000h ;  d_a5
    db	03Ch,06Ch,06Ch,03Eh,000h,07Eh,000h,000h ;  d_a6
    db	038h,06Ch,06Ch,038h,000h,07Ch,000h,000h ;  d_a7
    db	030h,000h,030h,060h,0C0h,0CCh,078h,000h ;  d_a8
    db	000h,000h,000h,0FCh,0C0h,0C0h,000h,000h ;  d_a9
    db	000h,000h,000h,0FCh,00Ch,00Ch,000h,000h ;  d_aa
    db	0C3h,0C6h,0CCh,0DEh,033h,066h,0CCh,00Fh ;  d_ab
    db	0C3h,0C6h,0CCh,0DBh,037h,06Fh,0CFh,003h ;  d_ac
    db	018h,018h,000h,018h,018h,018h,018h,000h ;  d_ad
    db	000h,033h,066h,0CCh,066h,033h,000h,000h ;  d_ae
    db	000h,0CCh,066h,033h,066h,0CCh,000h,000h ;  d_af

    db	022h,088h,022h,088h,022h,088h,022h,088h ;  d_b0
    db	055h,0AAh,055h,0AAh,055h,0AAh,055h,0AAh ;  d_b1
    db	0DBh,077h,0DBh,0EEh,0DBh,077h,0DBh,0EEh ;  d_b2
    db	018h,018h,018h,018h,018h,018h,018h,018h ;  d_b3
    db	018h,018h,018h,018h,0F8h,018h,018h,018h ;  d_b4
    db	018h,018h,0F8h,018h,0F8h,018h,018h,018h ;  d_b5
    db	036h,036h,036h,036h,0F6h,036h,036h,036h ;  d_b6
    db	000h,000h,000h,000h,0FEh,036h,036h,036h ;  d_b7
    db	000h,000h,0F8h,018h,0F8h,018h,018h,018h ;  d_b8
    db	036h,036h,0F6h,006h,0F6h,036h,036h,036h ;  d_b9
    db	036h,036h,036h,036h,036h,036h,036h,036h ;  d_ba
    db	000h,000h,0FEh,006h,0F6h,036h,036h,036h ;  d_bb
    db	036h,036h,0F6h,006h,0FEh,000h,000h,000h ;  d_bc
    db	036h,036h,036h,036h,0FEh,000h,000h,000h ;  d_bd
    db	018h,018h,0F8h,018h,0F8h,000h,000h,000h ;  d_be
    db	000h,000h,000h,000h,0F8h,018h,018h,018h ;  d_bf

    db	018h,018h,018h,018h,01Fh,000h,000h,000h ;  d_c0
    db	018h,018h,018h,018h,0FFh,000h,000h,000h ;  d c1
    db	000h,000h,000h,000h,0FFh,018h,018h,018h ;  d_c2
    db	018h,018h,018h,018h,01Fh,018h,018h,018h ;  d_c3
    db	000h,000h,000h,000h,0FFh,000h,000h,000h ;  d_c4
    db	018h,018h,018h,018h,0FFh,018h,018h,018h ;  d_c5
    db	018h,018h,01Fh,018h,01Fh,018h,018h,018h ;  d_c6
    db	036h,036h,036h,036h,037h,036h,036h,036h ;  d_c7
    db	036h,036h,037h,030h,03Fh,000h,000h,000h ;  d_cb
    db	000h,000h,03Fh,030h,037h,036h,036h,036h ;  d_c9
    db	036h,036h,0F7h,000h,0FFh,000h,000h,000h ;  d_ca
    db	000h,000h,0FFh,000h,0F7h,036h,036h,036h ;  d_cb
    db	036h,036h,037h,030h,037h,036h,036h,036h ;  d_cc
    db	000h,000h,0FFh,000h,0FFh,000h,000h,000h ;  d_cd
    db	036h,036h,0F7h,000h,0F7h,036h,036h,036h ;  d_ce
    db	018h,018h,0FFh,000h,0FFh,000h,000h,000h ;  d_cf

    db	036h,036h,036h,036h,0FFh,000h,000h,000h ;  d_d0
    db	000h,000h,0FFh,000h,0FFh,018h,018h,018h ;  d_d1
    db	000h,000h,000h,000h,0FFh,036h,036h,036h ;  d_d2
    db	036h,036h,036h,036h,03Fh,000h,000h,000h ;  d_d3
    db	018h,018h,01Fh,018h,01Fh,000h,000h,000h ;  d_d4
    db	000h,000h,01Fh,018h,01Fh,018h,018h,018h ;  d_d5
    db	000h,000h,000h,000h,03Fh,036h,036h,036h ;  d_d6
    db	036h,036h,036h,036h,0FFh,036h,036h,036h ;  d_d7
    db	018h,018h,0FFh,018h,0FFh,018h,018h,018h ;  d_d8
    db	018h,018h,018h,018h,0F8h,000h,000h,000h ;  d_d9
    db	000h,000h,000h,000h,01Fh,018h,018h,018h ;  d_da
    db	0FFh,0FFh,0FFh,0FFh,0FFh,0FFh,0FFh,0FFh ;  d_db
    db	000h,000h,000h,000h,0FFh,0FFh,0FFh,0FFh ;  d_dc
    db	0F0h,0F0h,0F0h,0F0h,0F0h,0F0h,0F0h,0F0h ;  d_dd
    db	00Fh,00Fh,00Fh,00Fh,00Fh,00Fh,00Fh,00Fh ;  d_de
    db	0FFh,0FFh,0FFh,0FFh,000h,000h,000h,000h ;  d_df

    db	000h,000h,076h,0DCh,0C8h,0DCh,076h,000h ;  d_e0
    db	000h,078h,0CCh,0F8h,0CCh,0F8h,0C0h,0C0h ;  d_e1
    db	000h,0FCh,0CCh,0C0h,0C0h,0C0h,0C0h,000h ;  d_e2
    db	000h,0FEh,06Ch,06Ch,06Ch,06Ch,06Ch,000h ;  d_e3
    db	0FCh,0CCh,060h,030h,060h,0CCh,0FCh,000h ;  d_e4
    db	000h,000h,07Eh,0D8h,0D8h,0D8h,070h,000h ;  d_e5
    db	000h,066h,066h,066h,066h,07Ch,060h,0C0h ;  d_e6
    db	000h,076h,0DCh,018h,018h,018h,018h,000h ;  d_e7
    db	0FCh,030h,078h,0CCh,0CCh,078h,030h,0FCh ;  d_e8
    db	038h,06Ch,0C6h,0FEh,0C6h,06Ch,038h,000h ;  d_e9
    db	038h,06Ch,0C6h,0C6h,06Ch,06Ch,0EEh,000h ;  d_ea
    db	01Ch,030h,018h,07Ch,0CCh,0CCh,078h,000h ;  d_eb
    db	000h,000h,07Eh,0DBh,0DBh,07Eh,000h,000h ;  d_ec
    db	006h,00Ch,07Eh,0DBh,0DBh,07Eh,060h,0C0h ;  d_ed
    db	038h,060h,0C0h,0F8h,0C0h,060h,038h,000h ;  d_ee
    db	078h,0CCh,0CCh,0CCh,0CCh,0CCh,0CCh,000h ;  d_ef

    db	000h,0FCh,000h,0FCh,000h,0FCh,000h,000h ;  d_f0
    db	030h,030h,0FCh,030h,030h,000h,0FCh,000h ;  d_f1
    db	060h,030h,018h,030h,060h,000h,0FCh,000h ;  d_f2
    db	018h,030h,060h,030h,018h,000h,0FCh,000h ;  d_f3
    db	00Eh,01Bh,01Bh,018h,018h,018h,018h,018h ;  d_f4
    db	018h,018h,018h,018h,018h,0D8h,0D8h,070h ;  d_f5
    db	030h,030h,000h,0FCh,000h,030h,030h,000h ;  d_f6
    db	000h,076h,0DCh,000h,076h,0DCh,000h,000h ;  d_f7
    db	038h,06Ch,06Ch,038h,000h,000h,000h,000h ;  d_fb
    db	000h,000h,000h,018h,018h,000h,000h,000h ;  d_f9
    db	000h,000h,000h,000h,018h,000h,000h,000h ;  d_fa
    db	00Fh,00Ch,00Ch,00Ch,0ECh,06Ch,03Ch,01Ch ;  d_fb
    db	078h,06Ch,06Ch,06Ch,06Ch,000h,000h,000h ;  d_fc
    db	070h,018h,030h,060h,078h,000h,000h,000h ;  d_fd
    db	000h,000h,03Ch,03Ch,03Ch,03Ch,000h,000h ;  d_fe
    db	000h,000h,000h,000h,000h,000h,000h,000h ;  d_ff

end_address:

times 0x4000 - ($-$$) - 1 db 0
checksum	db 0
