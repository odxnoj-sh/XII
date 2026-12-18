#ifndef MX_PTY_H
#define MX_PTY_H
#include <termios.h>
#include <sys/ioctl.h>
/* name, when non-null, must hold at least 11 bytes. */
int openpty(int *,int *,char *,const struct termios *,const struct winsize *);
int login_tty(int);
pid_t forkpty(int*,char*,const struct termios*,const struct winsize*);
#endif
