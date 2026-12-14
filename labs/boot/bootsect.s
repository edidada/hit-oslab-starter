! HITOS boot lab. The BIOS loads this sector at physical 0x7c00.
BOOTSEG = 0x07c0
SETUPSEG = 0x07e0
SETUP_SECTORS = 4

.text
entry _start
_start:
	jmpi start,BOOTSEG
start:
	cli
	mov ax,cs
	mov ds,ax
	xor ax,ax
	mov ss,ax
	mov sp,#0x7c00
	sti
	cld
	mov [drive],dl
	mov ax,#0x0003
	int 0x10
	mov si,#banner
	call puts

retry:
	mov ax,#SETUPSEG
	mov es,ax
	xor bx,bx
	xor dx,dx
	mov dl,[drive]
	mov cx,#0x0002
	mov ax,#0x0200+SETUP_SECTORS
	int 0x13
	jnc loaded
	xor ax,ax
	xor dx,dx
	mov dl,[drive]
	int 0x13
	decb [tries]
	jnz retry
	mov si,#disk_error
	call puts
	cli
halt:
	hlt
	jmp halt

loaded:
	mov dl,[drive]
	jmpi 0,SETUPSEG

puts:
	lodsb
	test al,al
	jz done
	mov ah,#0x0e
	mov bx,#0x0007
	int 0x10
	jmp puts
done:
	ret

drive: .byte 0
tries: .byte 3
banner: .ascii "HITOS Lab is booting..."
	.byte 13,10,0
disk_error: .ascii "Unable to read setup sectors"
	.byte 13,10,0

.org 510
.word 0xaa55
