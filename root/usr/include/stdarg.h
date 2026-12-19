#ifndef MX_STDARG_H
#define MX_STDARG_H

typedef char *va_list;
#define __va_size(T) ((sizeof(T)+3U)&~3U)
#define va_start(ap,last) ((ap)=(char *)&(last)+__va_size(last))
#define va_arg(ap,T) (*(T *)((ap+=__va_size(T))-__va_size(T)))
#define va_copy(dst,src) ((dst)=(src))
#define va_end(ap) ((ap)=(char *)0)
#endif
