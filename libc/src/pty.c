#include <pty.h>
#include <stdio.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <xii.h>
#include <mxabi.h>
#include <stdarg.h>
#include <errno.h>
#include <string.h>
static int window(int fd,void *p,int op){return mx_result(mx_call(MX_SYS_PTYWIN,fd,(unsigned long)p,op));}
int ioctl(int fd,unsigned long op,...)
{
    va_list args;
    va_start(args,op);
    void *p=op==TIOCSCTTY?0:va_arg(args,void *);
    va_end(args);
    switch(op){
    case TIOCGWINSZ:return window(fd,p,0);
    case TIOCSWINSZ:return window(fd,p,1);
    case TIOCSCTTY:return window(fd,0,2);
    case TIOCGPGRP:return (*(pid_t *)p=tcgetpgrp(fd))<0?-1:0;
    case TIOCSPGRP:return tcsetpgrp(fd,*(pid_t *)p);
    case FIONREAD:{
        struct stat st;
        if(fstat(fd,&st)<0)return -1;
        if(!S_ISFIFO(st.st_mode)&&!S_ISREG(st.st_mode))break;
        *(int *)p=st.st_size-(S_ISREG(st.st_mode)?lseek(fd,0,SEEK_CUR):0);
        return 0;
    }
    }
    errno=EINVAL;
    return -1;
}
int openpty(int *master,int *slave,char *name,const struct termios *term,const struct winsize *size)
{
    int fds[2];
    char path[16];
    if(!master||!slave||master==slave){errno=EINVAL;return -1;}
    if(mx_result(mx_call(MX_SYS_PTYOPEN,(unsigned long)fds,(unsigned long)path,sizeof(path)))<0)return -1;
    if((term&&tcsetattr(fds[1],TCSANOW,term)<0)||(size&&ioctl(fds[1],TIOCSWINSZ,size)<0)){
        int error=errno;
        close(fds[0]);close(fds[1]);
        errno=error;
        return -1;
    }
    *master=fds[0];*slave=fds[1];
    if(name)strcpy(name,path);
    return 0;
}
static int standard(int fd)
{
    for(int i=0;i<3;i++)if(dup2(fd,i)<0)return -1;
    return fd>2?close(fd):0;
}
int login_tty(int fd)
{
    return setsid()<0||ioctl(fd,TIOCSCTTY)<0?-1:standard(fd);
}
pid_t forkpty(int *master,char *name,const struct termios *term,const struct winsize *size)
{
    int slave;
    if(openpty(master,&slave,name,term,size)<0)return -1;
    pid_t pid=fork();
    if(!pid){
        close(*master);
        if(login_tty(slave)<0)_exit(127);
        return 0;
    }
    int error=errno;
    close(slave);
    if(pid<0)close(*master);
    errno=error;
    return pid;
}
int daemon(int keepdir,int keepfiles)
{
    pid_t pid=fork();
    if(pid<0)return -1;
    if(pid)_exit(0);
    if(setsid()<0||(!keepdir&&chdir("/")<0))return -1;
    if(keepfiles)return 0;
    int fd=open("/dev/null",O_RDWR);
    return fd<0?-1:standard(fd);
}
