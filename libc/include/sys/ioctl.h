#ifndef MX_SYS_IOCTL_H
#define MX_SYS_IOCTL_H
struct winsize { unsigned short ws_row,ws_col,ws_xpixel,ws_ypixel; };
#define TIOCSCTTY 0x540e
#define TIOCGWINSZ 0x5413
#define TIOCSWINSZ 0x5414
#define TIOCGPGRP 0x540f
#define TIOCSPGRP 0x5410
#define FIONREAD 0x541b
int ioctl(int,unsigned long,...);
int tcgetpgrp(int);int tcsetpgrp(int,int);
#endif
