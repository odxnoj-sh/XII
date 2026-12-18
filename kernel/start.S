.section .entry,"ax"
.global _start
_start:
 cld
 mov $bstart,%edi
 mov $bend,%ecx
 sub %edi,%ecx
 xor %eax,%eax
 rep stosb
 mov $bootstacktop,%esp
 call main
1: cli
 hlt
 jmp 1b
.section .bss
.align 16
.space 8192
bootstacktop:
