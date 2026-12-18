#ifndef MX_SETJMP_H
#define MX_SETJMP_H
/* Native MCC i386 context. Valid only while the saving frame is alive. */
typedef unsigned int jmp_buf[6];
int setjmp(jmp_buf);
void longjmp(jmp_buf,int);
#endif
