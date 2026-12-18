#include <sys/file.h>
#include <minixel.h>
#include <mxabi.h>
#include <errno.h>
int flock(int fd,int op){int r=mx_call(MX_SYS_FLOCK,fd,op,0);if(r<0){errno=r==-11?EWOULDBLOCK:r==-22?EINVAL:r==-4?EINTR:EIO;return -1;}return 0;}
