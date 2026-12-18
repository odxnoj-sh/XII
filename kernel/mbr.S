/* BIOS first stage: load four sectors at LBA 1 to 0000:8000. */
.code16
.global _start
_start:
    ljmp $0,$start
start:
    cli
    xor %ax,%ax
    mov %ax,%ds
    mov %ax,%es
    mov %ax,%ss
    mov $0x7c00,%sp
    sti
    cld
    mov %dl,drive
    mov $packet,%si
    mov $0x42,%ah
    push %ds
    push %es
    int $0x13
    pop %es
    pop %ds
    jc fail
    cmpw $4,packet+2
    jne fail
    mov drive,%dl
    ljmp $0,$0x8000
fail:
    mov $message,%si
1:  lodsb
    test %al,%al
    jz 2f
    mov $0x0e,%ah
    mov $7,%bx
    int $0x10
    jmp 1b
2:  cli
    hlt
    jmp 2b
.align 4
packet: .byte 16,0
.word 4,0x8000,0
.long 1,0
drive: .byte 0
message: .asciz "MINIXEL: disk boot read failed"
.org 432
.ascii "MXDISK1"
.byte 0 /* dirty flag; maintained by kernel */
.org 446
.space 64 /* partition table filled by installer */
.word 0xaa55
