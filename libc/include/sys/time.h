#ifndef MX_SYS_TIME_H
#define MX_SYS_TIME_H
#include <time.h>
struct timeval { time_t tv_sec; long tv_usec; };
struct timezone { int tz_minuteswest; int tz_dsttime; };
int gettimeofday(struct timeval *,void *);
int settimeofday(const struct timeval *,const void *);
int utimes(const char *,const struct timeval *);
int futimes(int,const struct timeval *);
#define FD_SETSIZE 32
#endif
