#ifndef MX_SYS_SELECT_H
#define MX_SYS_SELECT_H
#include <sys/time.h>
#define FD_SETSIZE 64
typedef struct { unsigned int bits[FD_SETSIZE/32]; } fd_set;
#define FD_ZERO(p) ((p)->bits[0]=(p)->bits[1]=0U)
#define FD_SET(n,p) ((p)->bits[(n)/32]|=1U<<((n)%32))
#define FD_CLR(n,p) ((p)->bits[(n)/32]&=~(1U<<((n)%32)))
#define FD_ISSET(n,p) (!!((p)->bits[(n)/32]&(1U<<((n)%32))))
int select(int,fd_set*,fd_set*,fd_set*,struct timeval*);
#endif
