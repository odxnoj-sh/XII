/* El Torito CD or HDD second stage. Each BIOS transfer supplies 2 KiB. */
#ifdef DISK_BOOT
#define BIOS_COUNT 4
#define KERNEL_LBA 5
#else
#define BIOS_COUNT 1
#define KERNEL_LBA 24
#endif
#if !defined(KBLOCKS) || !defined(KEND)
#error KBLOCKS and KEND are required
#endif
#if KBLOCKS < 1 || KBLOCKS > 8192
#error kernel image must be between 1 byte and 16 MiB
#endif
.set load_end, 0x100000 + KBLOCKS * 2048
.set required_end, load_end
.if KEND > load_end
.set required_end, KEND
.endif
.if required_end > 0x10000000
.error "kernel exceeds managed physical address space"
.endif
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
 movl $0x7c00,%esp
 cld
 sti
 mov %dl,drive
 mov $3,%ax
 int $0x10
 xor %ax,%ax
 mov %ax,%ds
 mov %ax,%es
 mov $0x5000,%di
 xor %ebx,%ebx
 xor %bp,%bp
map:
 mov $0xe820,%eax
 mov $0x534d4150,%edx
 mov $20,%ecx
 push %di
 push %bp
 push %ds
 push %es
 int $0x15
 pop %es
 pop %ds
 pop %bp
 pop %di
 jc done
 cmp $0x534d4150,%eax
 jne fail
 cmp $20,%cx
 jb fail
 add $20,%di
 inc %bp
 test %ebx,%ebx
 jz done
 cmp $64,%bp
 jb map
 jmp fail
done:
 mov %bp,0x4ffc
#ifdef DISK_BOOT
 movw $1,0x4ffa
#else
 movw $0,0x4ffa
#endif
 test %bp,%bp
 jz fail
 /* Require a contiguous usable interval covering the image AND BSS.
  * Any overlapping non-usable interval wins. Ignore empty ranges. */
 mov %bp,%cx
 xor %bp,%bp
 mov $0x5000,%si
memcheck:
 cmpl $0,4(%si)
 jne nextregion
 movl (%si),%eax
 cmpl $required_end,%eax
 jae nextregion
 movl 8(%si),%edx
 movl 12(%si),%ebx
 movl %edx,%edi
 orl %ebx,%edi
 jz nextregion
 addl %eax,%edx
 adcl $0,%ebx
 jc memfail
 test %ebx,%ebx
 jnz overlaps
 cmpl $0x100000,%edx
 jbe nextregion
overlaps:
 cmpl $1,16(%si)
 jne memfail
 cmpl $0x100000,%eax
 ja nextregion
 test %ebx,%ebx
 jnz covered
 cmpl $required_end,%edx
 jb nextregion
covered:
 mov $1,%bp
nextregion:
 add $20,%si
 loop memcheck
 test %bp,%bp
 jz memfail
 /* Ask BIOS to enable A20; the fast gate and alias check below verify it. */
 mov $0x2401,%ax
 int $0x15
 xor %ax,%ax
 mov %ax,%ds
 mov %ax,%es
read:
 cld
 movw $BIOS_COUNT,packet+2
 mov $packet,%si
 mov drive,%dl
 mov $0x42,%ah
 push %ds
 push %es
 int $0x13
 pop %es
 pop %ds
 jc fail
 cmpw $BIOS_COUNT,packet+2
 jne fail
 cli
 in $0x92,%al
 and $0xfe,%al
 or $2,%al
 out %al,$0x92
 /* A20 alias test. Restore both bytes, including an already loaded byte. */
 push %es
 mov $0xffff,%ax
 mov %ax,%es
 movb 0x500,%al
 movb %es:0x510,%ah
 movb $0,0x500
 movb $0xff,%es:0x510
 cmpb $0xff,0x500
 movb %ah,%es:0x510
 movb %al,0x500
 pop %es
 je a20fail
 lgdt gd
 mov %cr0,%eax
 or $1,%eax
 mov %eax,%cr0
 ljmpl $8,$pmcopy
/* Return from the 16-bit protected-mode trampoline. */
resume:
 xor %ax,%ax
 mov %ax,%ds
 mov %ax,%es
 mov %ax,%ss
 mov %ax,%fs
 mov %ax,%gs
 cld
 sti
 addl $BIOS_COUNT,packet+8
 decw blocks
 jnz read
 cli
 lgdt gd
 mov %cr0,%eax
 or $1,%eax
 mov %eax,%cr0
 ljmpl $8,$pmstart
memfail:
 mov $memmsg,%si
 jmp print
 a20fail:
 mov $a20msg,%si
 jmp print
fail:
 mov $errmsg,%si
print:
 xor %ax,%ax
 mov %ax,%ds
 cld
 sti
 mov $7,%bx
1: lodsb
 test %al,%al
 jz 2f
 mov $14,%ah
 int $0x10
 jmp 1b
2: cli
 hlt
 jmp 2b
.code32
pmcopy:
 mov $16,%ax
 mov %ax,%ds
 mov %ax,%es
 mov %ax,%ss
 mov %ax,%fs
 mov %ax,%gs
 cld
 mov $0x10000,%esi
 mov destination,%edi
 mov $512,%ecx
 rep movsl
 mov %edi,destination
 ljmp $24,$pm16
.code16
pm16:
 mov $32,%ax
 mov %ax,%ds
 mov %ax,%es
 mov %ax,%ss
 mov %ax,%fs
 mov %ax,%gs
 mov %cr0,%eax
 and $0xfffffffe,%eax
 mov %eax,%cr0
 ljmp $0,$resume
.code32
pmstart:
 mov $16,%ax
 mov %ax,%ds
 mov %ax,%es
 mov %ax,%ss
 mov %ax,%fs
 mov %ax,%gs
 mov $0x90000,%esp
 cld
 mov $0x100000,%eax
 jmp *%eax
.align 8
gdt: .quad 0,0x00cf9a000000ffff,0x00cf92000000ffff
     .quad 0x00009a000000ffff,0x000092000000ffff
gd: .word 39
.long gdt
errmsg: .asciz "MINIXEL: BIOS read or E820 failure"
memmsg: .asciz "MINIXEL: insufficient contiguous kernel RAM"
a20msg: .asciz "MINIXEL: A20 gate failure"
drive: .byte 0
blocks: .word KBLOCKS
.align 4
destination: .long 0x100000
packet: .byte 16,0
.word BIOS_COUNT,0,0x1000
.long KERNEL_LBA,0
