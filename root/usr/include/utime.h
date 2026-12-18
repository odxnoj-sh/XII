#ifndef MX_UTIME_H
#define MX_UTIME_H
#include <time.h>
#include <sys/time.h>
struct utimbuf { time_t actime; time_t modtime; };
#define UTIME_NOW ((1L << 30) - 1L)
#define UTIME_OMIT ((1L << 30) - 2L)
int utime(const char *,const struct utimbuf *);
int utimes(const char *,const struct timeval *);
int futimes(int,const struct timeval *);
int futimens(int,const struct timespec *);
int utimensat(int,const char *,const struct timespec *,int);
#endif
