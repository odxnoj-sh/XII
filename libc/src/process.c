#include <unistd.h>
#include <sys/wait.h>
#include <signal.h>
#include <minixel.h>
#include <mxabi.h>
#include <errno.h>
#define result mx_result
pid_t getppid(void){return result(mx_call(MX_SYS_GETPPID,0,0,0));}
pid_t getpgid(pid_t p){return result(mx_call(MX_SYS_GETPGID,p,0,0));}
pid_t getpgrp(void){return getpgid(0);}
pid_t getsid(pid_t p){return result(mx_call(MX_SYS_GETSID,p,0,0));}
pid_t setsid(void){return result(mx_call(MX_SYS_SETSID,0,0,0));}
int setpgid(pid_t p,pid_t g){return result(mx_call(MX_SYS_SETPGID,p,g,0));}
pid_t waitpid(pid_t p,int *s,int o){if(o&~(WNOHANG|WUNTRACED|WCONTINUED)){errno=EINVAL;return -1;}return result(mx_call(MX_SYS_WAITX,p,(unsigned)s,o));}
pid_t wait(int*s){return waitpid(-1,s,0);}
int kill(pid_t p,int s){if(s<0||s>=32){errno=EINVAL;return -1;}int r=mx_call(MX_SYS_SIGSEND,p,s,0);if(r==-1){errno=EPERM;return -1;}return result(r);}
int raise(int s){return kill(getpid(),s);}
unsigned int umask(unsigned int m){return mx_call(MX_SYS_UMASK,m,0,0);}
