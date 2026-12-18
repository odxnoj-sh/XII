#include <setjmp.h>
int setjmp(jmp_buf env){return __mx_setjmp_save(env);}
void longjmp(jmp_buf env,int val){__mx_longjmp_restore(env,val);}
