.text
/* Single bootstrap task. Each task will need these slots when scheduling starts. */
.global enter_user, syscall_entry, leave_user
enter_user:
	push %rbp
	push %rbx
	push %r12
	push %r13
	push %r14
	push %r15
	mov %rsp,resume_sp(%rip)
	pushq $27
	push %rsi
	pushq $0x202
	pushq $35
	push %rdi
	mov $27,%eax
	mov %eax,%ds
	mov %eax,%es
	xor %eax,%eax
	xor %ebx,%ebx
	xor %ecx,%ecx
	xor %edx,%edx
	xor %edi,%edi
	xor %esi,%esi
	xor %ebp,%ebp
	xor %r8d,%r8d
	xor %r9d,%r9d
	xor %r10d,%r10d
	xor %r11d,%r11d
	xor %r12d,%r12d
	xor %r13d,%r13d
	xor %r14d,%r14d
	xor %r15d,%r15d
	iretq
syscall_entry:
	mov %rsp,user_sp(%rip)
	lea trap_top(%rip),%rsp
	pushq $27
	pushq user_sp(%rip)
	push %r11
	pushq $35
	push %rcx
	xor %r11d,%r11d
	jmp save_context
.global timer_entry, spurious_entry
spurious_entry:
	iretq
timer_entry:
	testb $3,8(%rsp)
	jnz user_tick
	/* Kernel IF is enabled only in the scheduler idle loop. */
	push %rax
	push %rcx
	push %rdx
	push %rsi
	push %rdi
	push %r8
	push %r9
	push %r10
	push %r11
	push %rbp
	mov %rsp,%rbp
	and $-16,%rsp
	call clock_tick
	mov %rbp,%rsp
	pop %rbp
	pop %r11
	pop %r10
	pop %r9
	pop %r8
	pop %rdi
	pop %rsi
	pop %rdx
	pop %rcx
	pop %rax
	iretq
user_tick:
	/* Save real user r11 before using it as the interrupt discriminator. */
	push %r11
	pushq $1
	jmp save_common
save_context:
	push %r11
	pushq $0
save_common:
	cld
	push %r15
	push %r14
	push %r13
	push %r12
	push %r10
	push %r9
	push %r8
	push %rdi
	push %rsi
	push %rbp
	push %rbx
	push %rdx
	push %rcx
	push %rax
	mov %rsp,%rdi
	sub $8,%rsp
	call handle_context
.global restore_context
restore_context:
	mov %rax,%rsp
	pop %rax
	pop %rcx
	pop %rdx
	pop %rbx
	pop %rbp
	pop %rsi
	pop %rdi
	pop %r8
	pop %r9
	pop %r10
	pop %r12
	pop %r13
	pop %r14
	pop %r15
	add $8,%rsp
	pop %r11
	iretq
leave_user:
	mov resume_sp(%rip),%rsp
	pop %r15
	pop %r14
	pop %r13
	pop %r12
	pop %rbx
	pop %rbp
	mov %edi,%eax
	ret

.altmacro
.macro vector n
vector_\n:
.if !(\n==8 || \n==10 || \n==11 || \n==12 || \n==13 || \n==14 || \n==17 || \n==21 || \n==29 || \n==30)
	pushq $0
.endif
	pushq $\n
	jmp trap
.endm
.set n,0
.rept 32
vector %n
.set n,n+1
.endr
trap:
	cld
	mov %rsp,%rdi
	and $-16,%rsp
	call exception
	jmp restore_context
.section .rodata
.global vectors
vectors:
.macro slot n
.quad vector_\n
.endm
.set n,0
.rept 32
slot %n
.set n,n+1
.endr
.bss
.balign 16
.skip 16384
.global trap_top
trap_top:
resume_sp: .quad 0
user_sp: .quad 0
.section .note.GNU-stack,"",@progbits
