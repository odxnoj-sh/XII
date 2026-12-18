#include <signal.h>
#include <errno.h>
#include <minixel.h>
#include <mxabi.h>
struct action_wire { unsigned int handler,mask,restorer,flags; };
static void trampoline(int sig,sighandler_t handler){handler(sig);mx_call(MX_SYS_SIGRETURN,0,0,0);_exit(127);}
static int res(int r){return mx_result(r); }
int sigaction(int sig,const struct sigaction*a,struct sigaction*old){
 struct action_wire x,y;
 if(a){if((a->sa_flags&~7)||a->sa_handler==SIG_ERR){errno=EINVAL;return -1;}x.handler=(unsigned int)a->sa_handler;x.mask=a->sa_mask;x.restorer=(unsigned int)trampoline;x.flags=a->sa_flags;}
 if(res(mx_call(MX_SYS_SIGACTIONX,sig,a?(unsigned int)&x:0,old?(unsigned int)&y:0))<0)return -1;
 if(old){old->sa_handler=(sighandler_t)y.handler;old->sa_mask=y.mask;old->sa_flags=y.flags;}return 0;
}
sighandler_t signal(int sig,sighandler_t handler){struct sigaction a,old;a.sa_handler=handler;a.sa_mask=0;a.sa_flags=0;if(sigaction(sig,&a,&old)<0)return SIG_ERR;return old.sa_handler;}
static int check(const sigset_t*s,int sig){if(!s||sig<1||sig>31){errno=EINVAL;return 0;}return 1;}
int sigemptyset(sigset_t*s){if(!s){errno=EINVAL;return -1;}*s=0;return 0;}
int sigfillset(sigset_t*s){if(!s){errno=EINVAL;return -1;}*s=0x7fffffffU;return 0;}
int sigaddset(sigset_t*s,int sig){if(!check(s,sig))return -1;*s|=1U<<(sig-1);return 0;}
int sigdelset(sigset_t*s,int sig){if(!check(s,sig))return -1;*s&=~(1U<<(sig-1));return 0;}
int sigismember(const sigset_t*s,int sig){if(!check(s,sig))return -1;return !!(*s&(1U<<(sig-1)));}
int sigprocmask(int how,const sigset_t*s,sigset_t*old){return res(mx_call(MX_SYS_SIGMASK,how,(unsigned int)s,(unsigned int)old));}
int sigpending(sigset_t*s){return res(mx_call(MX_SYS_SIGPENDING,(unsigned int)s,0,0));}
unsigned int alarm(unsigned int sec){int r=res(mx_call(MX_SYS_ALARM,sec,0,0));return (unsigned int)r;}
