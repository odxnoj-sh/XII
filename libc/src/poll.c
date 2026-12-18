#include <poll.h>
#include <errno.h>
#include <minixel.h>
#include <mxabi.h>
int poll(struct pollfd*p,nfds_t n,int timeout){int r=mx_call(MX_SYS_POLL,(unsigned int)p,n,timeout);if(r<0){errno=r==-4?EINTR:r==-22?EINVAL:EIO;return -1;}return r;}
