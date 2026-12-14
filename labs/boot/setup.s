! BIOS-only setup demonstration. Final parameters live at 0x90000.
PARAMSEG = 0x9000

.text
entry _start
_start:
	mov ax,cs
	mov ds,ax
	cld
	mov si,#banner
	call puts

	mov ah,#0x03
	xor bh,bh
	int 0x10
	mov [cursor],dx

	int 0x12
	mov [conventional],ax

	mov ah,#0x88
	int 0x15
	jnc have_extended
	mov ax,#0xffff
have_extended:
	mov [extended],ax

	mov ah,#0x0f
	int 0x10
	mov [video],ax

	mov ax,#PARAMSEG
	mov es,ax
	xor di,di
	mov si,#parameters
	mov cx,#4
	rep
	movw

	mov si,#cursor_label
	call puts
	mov dx,[cursor]
	call hexword
	mov si,#conv_label
	call puts
	mov dx,[conventional]
	call hexword
	mov si,#ext_label
	call puts
	mov dx,[extended]
	call hexword
	mov si,#video_label
	call puts
	mov dx,[video]
	call hexword
	mov si,#end_label
	call puts

	cli
	xchg bx,bx
halt:
	hlt
	jmp halt

puts:
	lodsb
	test al,al
	jz done
	call putc
	jmp puts
done:
	ret

! DX contains the word. Rotate left by one nibble per digit.
hexword:
	mov cx,#4
hex_digit:
	rol dx,#1
	rol dx,#1
	rol dx,#1
	rol dx,#1
	mov al,dl
	and al,#0x0f
	add al,#0x30
	cmp al,#0x39
	jbe hex_print
	add al,#7
hex_print:
	call putc
	loop hex_digit
	ret

putc:
	push cx
	push dx
	mov ah,#0x0e
	mov bx,#0x0007
	int 0x10
	pop dx
	pop cx
	ret

parameters:
cursor: .word 0
conventional: .word 0
extended: .word 0
video: .word 0

banner: .ascii "Now we are in SETUP"
	.byte 13,10,0
cursor_label: .ascii "Cursor row/column: 0x"
	.byte 0
conv_label: .byte 13,10
	.ascii "Conventional memory KiB: 0x"
	.byte 0
ext_label: .byte 13,10
	.ascii "Extended memory KiB: 0x"
	.byte 0
video_label: .byte 13,10
	.ascii "Video columns/mode: 0x"
	.byte 0
end_label: .byte 13,10
	.ascii "SETUP halted in real mode"
	.byte 13,10,0
