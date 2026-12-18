print('.text\n.code32')
for i in range(256):
    print('v%d:'%i)
    if i not in (8,10,11,12,13,14,17,21,29,30): print(' pushl $0')
    print(' pushl $%d\n jmp common'%i)
print('''common:
 cld
 push %ds
 push %es
 push %fs
 push %gs
 pushal
 mov $16,%ax
 mov %ax,%ds
 mov %ax,%es
 mov %ax,%fs
 mov %ax,%gs
 push %esp
 call trap
 add $4,%esp
 mov %eax,%esp
 jmp restore
.global enter
enter:
 mov 4(%esp),%esp
restore:
 popal
 pop %gs
 pop %fs
 pop %es
 pop %ds
 add $8,%esp
 iret
.section .rodata
.global vectors
vectors:''')
for i in range(256): print('.long v%d'%i)
