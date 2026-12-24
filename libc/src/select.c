#include <sys/select.h>
#include <poll.h>
#include <errno.h>
#include <limits.h>
int select(int count,fd_set *in,fd_set *out,fd_set *other,struct timeval *timeout)
{
    struct pollfd p[FD_SETSIZE];
    int n=0,ready=0,ms=-1;
    if(count<0||count>FD_SETSIZE||(timeout&&(timeout->tv_sec<0||timeout->tv_usec<0||timeout->tv_usec>999999))){errno=EINVAL;return -1;}
    if(timeout)ms=timeout->tv_sec>=INT_MAX/1000?INT_MAX:(int)timeout->tv_sec*1000+(int)((timeout->tv_usec+999)/1000);
    for(int fd=0;fd<count;fd++){
        int events=(in&&FD_ISSET(fd,in)?POLLIN:0)|(out&&FD_ISSET(fd,out)?POLLOUT:0);
        if(!events)continue;
        p[n].fd=fd;p[n].events=events;p[n].revents=0;n++;
    }
    if(poll(p,n,ms)<0)return -1;
    for(int i=0;i<n;i++)if(p[i].revents&POLLNVAL){errno=EBADF;return -1;}
    if(in)FD_ZERO(in);
    if(out)FD_ZERO(out);
    if(other)FD_ZERO(other);
    for(int i=0;i<n;i++){
        if((p[i].events&POLLIN)&&(p[i].revents&(POLLIN|POLLHUP|POLLERR))){FD_SET(p[i].fd,in);ready++;}
        if((p[i].events&POLLOUT)&&(p[i].revents&(POLLOUT|POLLERR))){FD_SET(p[i].fd,out);ready++;}
    }
    return ready;
}
