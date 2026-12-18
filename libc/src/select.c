#include <sys/select.h>
#include <poll.h>
#include <errno.h>
#include <limits.h>
int select(int nfds,fd_set*r,fd_set*w,fd_set*x,struct timeval*t){
 struct pollfd p[FD_SETSIZE];int n=0,timeout=-1;
 if(nfds<0||nfds>FD_SETSIZE){errno=EINVAL;return -1;}
 if(t){if(t->tv_sec<0||t->tv_usec<0||t->tv_usec>=1000000||t->tv_sec>INT_MAX/1000){errno=EINVAL;return -1;}
 int ms=(t->tv_usec+999)/1000;if(t->tv_sec*1000>INT_MAX-ms){errno=EINVAL;return -1;}timeout=t->tv_sec*1000+ms;}
 unsigned int rb=r?r->bits:0,wb=w?w->bits:0,xb=x?x->bits:0;
 if(xb){errno=ENOSYS;return -1;}
 for(int i=0;i<nfds;i++){unsigned int bit=1U<<i;if(!((rb|wb|xb)&bit))continue;p[n].fd=i;p[n].events=((rb&bit)?POLLIN:0)|((wb&bit)?POLLOUT:0);p[n].revents=0;n++;}
 int rc=poll(p,n,timeout);if(rc<0)return -1;
 for(int i=0;i<n;i++)if(p[i].revents&POLLNVAL){errno=EBADF;return -1;}
 /* No out-of-band data backend yet; exceptfds is always empty. */
 unsigned int rout=0,wout=0;int count=0;
 for(int i=0;i<n;i++){unsigned int bit=1U<<p[i].fd;int ev=p[i].revents;
 if((rb&bit)&&(ev&(POLLIN|POLLHUP|POLLERR))){rout|=bit;count++;}
 if((wb&bit)&&(ev&(POLLOUT|POLLERR))){wout|=bit;count++;}}
 if(r)r->bits=rout;if(w)w->bits=wout;if(x)x->bits=0;return count;
}
