#include <pty.h>
#include <minixel.h>
#include <mxabi.h>
#include <stdarg.h>
#include <errno.h>
#include <string.h>
int ioctl(int f,unsigned long req,...){if(req==TIOCSCTTY){int r=mx_call(MX_SYS_PTYWIN,f,0,2);if(r<0){errno=-r;return -1;}return r;}if(req!=TIOCGWINSZ&&req!=TIOCSWINSZ){errno=EINVAL;return -1;}va_list a;va_start(a,req);void*p=va_arg(a,void*);va_end(a);int r=mx_call(MX_SYS_PTYWIN,f,(unsigned)p,req==TIOCSWINSZ);if(r<0){errno=-r;return -1;}return r;}
int openpty(int*m,int*s,char*name,const struct termios*t,const struct winsize*w){int fds[2];char path[11];if(!m||!s||m==s){errno=EINVAL;return -1;}int r=mx_call(MX_SYS_PTYOPEN,(unsigned)fds,(unsigned)path,sizeof(path));if(r<0){errno=-r;return -1;}
if((t&&tcsetattr(fds[1],TCSANOW,t)<0)||(w&&ioctl(fds[1],TIOCSWINSZ,w)<0)){int e=errno;close(fds[0]);close(fds[1]);errno=e;return -1;}
*m=fds[0];*s=fds[1];if(name)memcpy(name,path,sizeof(path));return 0;}

int login_tty(int fd){if(setsid()<0||ioctl(fd,TIOCSCTTY)<0)return -1;for(int i=0;i<3;i++)if(dup2(fd,i)<0)return -1;if(fd>2)return close(fd);return 0;}
pid_t forkpty(int*m,char*name,const struct termios*t,const struct winsize*w){int master,slave;if(!m){errno=EINVAL;return -1;}if(openpty(&master,&slave,name,t,w)<0)return -1;pid_t p=fork();if(p<0){int e=errno;close(master);close(slave);errno=e;return -1;}if(!p){close(master);if(login_tty(slave)<0)_exit(127);return 0;}close(slave);*m=master;return p;}
