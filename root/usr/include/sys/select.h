#ifndef MX_SYS_SELECT_H
#define MX_SYS_SELECT_H
#include <sys/time.h>
#ifndef MX_FD_SET_DEFINED
#define MX_FD_SET_DEFINED
#define FD_SETSIZE 32
typedef struct { unsigned int bits; } fd_set;
#define FD_ZERO(p) ((p)->bits=0U)
#define FD_SET(n,p) ((p)->bits|=1U<<(n))
#define FD_CLR(n,p) ((p)->bits&=~(1U<<(n)))
#define FD_ISSET(n,p) (!!((p)->bits&(1U<<(n))))
#endif
int select(int,fd_set*,fd_set*,fd_set*,struct timeval*);
#endif
