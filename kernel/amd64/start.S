.section .multiboot,"a"
.balign 8
header:
.long 0xe85250d6,0,header_end-header,-(0xe85250d6+header_end-header)
.short 5,1
.long 20,800,600,32
.balign 8
.short 0,0
.long 8
header_end:

.section .text.start,"ax"
.code32
.global _start
_start:
	cli
	cld
	cmpl $0x36d76289,%eax
	jne halt
	mov %ebx,%esi
	mov $stack_top,%esp
	mov $0x80000000,%eax
	cpuid
	cmp $0x80000001,%eax
	jb halt
	mov $0x80000001,%eax
	cpuid
	bt $29,%edx
	jnc halt
	mov $0x100,%edi
	bt $20,%edx
	jnc 1f
	or $0x800,%edi
1:
	/* Four bootstrap directories identity-map the 32-bit loader address space. */
	mov $directories,%ebx
	mov $0x83,%eax
	mov $2048,%ecx
2:
	mov %eax,(%ebx)
	add $8,%ebx
	add $0x200000,%eax
	loop 2b
	mov $directories+3,%eax
	mov $pdpt,%ebx
	mov $4,%ecx
3:
	mov %eax,(%ebx)
	add $8,%ebx
	add $4096,%eax
	loop 3b
	movl $window_pd+3,pdpt+32
	movl $window_pt+3,window_pd
	movl $pdpt+7,pml4
	mov %cr4,%eax
	or $0x20,%eax
	mov %eax,%cr4
	mov $pml4,%eax
	mov %eax,%cr3
	mov $0xc0000080,%ecx
	rdmsr
	or %edi,%eax
	wrmsr
	lgdt gdt_ptr
	mov %cr0,%eax
	or $0x80010000,%eax
	mov %eax,%cr0
	ljmp $8,$long_entry
halt:
	hlt
	jmp halt
.code64
long_entry:
	mov $16,%ax
	mov %ax,%ds
	mov %ax,%es
	mov %ax,%ss
	mov $stack_top,%esp
	xor %ebp,%ebp
	mov %esi,%edi
	call amd64_boot
4:	cli
	hlt
	jmp 4b

.section .data
.balign 8
.global gdt
gdt:
.quad 0,0x00af9a000000ffff,0x00cf92000000ffff
.quad 0x00cff2000000ffff,0x00affa000000ffff,0,0
gdt_ptr:
.short .-gdt-1
.long gdt
.section .bss
.balign 4096
.global pml4
pml4: .skip 4096
.global pdpt
pdpt: .skip 4096
.global directories
directories: .skip 16384
window_pd: .skip 4096
.global window_pt
window_pt: .skip 4096
.balign 16
.skip 16384
stack_top:
.section .note.GNU-stack,"",@progbits
