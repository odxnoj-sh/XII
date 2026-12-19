#ifndef MX_SETJMP_H
#define MX_SETJMP_H

typedef unsigned int jmp_buf[6];
int setjmp(jmp_buf);
void longjmp(jmp_buf,int);
#endif
