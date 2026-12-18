#ifndef MX_MINIXEL_H
#define MX_MINIXEL_H
/* Private ABI bridge, deliberately not a POSIX syscall interface. */
int mx_call(int,unsigned int,unsigned int,unsigned int);
extern char **environ;
unsigned int mx_monoticks(void); /* wrapping 100 Hz counter */
int mx_result(int);
#endif
