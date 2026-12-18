#include <unistd.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <mxabi.h>
#include <minixel.h>
#include <errno.h>
#include <stdarg.h>
#include <limits.h>
int mx_statmode(int,struct stat*,const struct timespec*);
int mx_chmodmode(int);
static int atcall(int op,int fd,const char*p,int fd2,unsigned b,unsigned c,unsigned flags){
 struct mxat_request a;
 a.op=op;a.dirfd=fd;a.dirfd2=fd2;a.path=(unsigned)p;a.b=b;a.c=c;a.flags=flags;
 return mx_result(mx_call(MX_SYS_ATOP,(unsigned)&a,0,0));
}
static int bad(void){errno=EINVAL;return -1;}
int openat(int fd,const char*p,int flags,...){
 int mode=0;unsigned af=0;
 if(flags&~1023|| (flags&O_DIRECTORY && flags&O_CREAT))return bad();
 if(flags&O_CREAT){va_list ap;va_start(ap,flags);mode=va_arg(ap,int);va_end(ap);mode&=0777;}
 if(flags&O_NOFOLLOW)af|=MX_AT_NOFOLLOW;
 if(flags&O_DIRECTORY)af|=MX_AT_DIRECTORY;
 return atcall(MX_SYS_OPENMODE,fd,p,0,flags&255,mode,af);
}
int symlink(const char*t,const char*p){return mx_result(mx_call(MX_SYS_SYMLINK,(unsigned)p,(unsigned)t,0));}
int symlinkat(const char*t,int fd,const char*p){return atcall(MX_SYS_SYMLINK,fd,p,0,(unsigned)t,0,0);}
ssize_t readlink(const char*p,char*b,size_t n){if(!n||n>INT_MAX)return bad();return mx_result(mx_call(MX_SYS_READLINK,(unsigned)p,(unsigned)b,n));}
ssize_t readlinkat(int fd,const char*p,char*b,size_t n){if(!n||n>INT_MAX)return bad();return atcall(MX_SYS_READLINK,fd,p,0,(unsigned)b,n,0);}
int lstat(const char*p,struct stat*s){struct timespec t[3]={{0}};return mx_statmode(mx_result(mx_call(MX_SYS_LSTATX,(unsigned)p,(unsigned)s,(unsigned)t)),s,t);}
int fstatat(int fd,const char*p,struct stat*s,int flags){struct timespec t[3]={{0}};if(flags&~AT_SYMLINK_NOFOLLOW)return bad();return mx_statmode(atcall(MX_SYS_STATX,fd,p,0,(unsigned)s,(unsigned)t,flags),s,t);}
int utimensat(int fd,const char*p,const struct timespec*t,int flags){
 if(flags&~AT_SYMLINK_NOFOLLOW)return bad();if(!p){errno=EFAULT;return -1;}
 struct mxat_request a;a.op=MX_SYS_UTIMENS;a.dirfd=fd;a.dirfd2=0;a.path=(unsigned)p;a.b=(unsigned)t;a.c=0;a.flags=flags;
 int r=mx_call(MX_SYS_ATOP,(unsigned)&a,0,0);if(r==-EPERM){errno=EPERM;return -1;}return mx_result(r);
}
int mkdirat(int fd,const char*p,int m){return atcall(MX_SYS_MKDIRMODE,fd,p,0,m&01777,0,0);}
int unlinkat(int fd,const char*p,int flags){if(flags&~AT_REMOVEDIR)return bad();return atcall(flags?MX_SYS_RMDIR:MX_SYS_UNLINK,fd,p,0,0,0,0);}
int renameat(int fd,const char*p,int fd2,const char*q){return atcall(MX_SYS_RENAME,fd,p,fd2,(unsigned)q,0,0);}
int linkat(int fd,const char*p,int fd2,const char*q,int flags){if(flags&~AT_SYMLINK_FOLLOW)return bad();return atcall(MX_SYS_LINK,fd,p,fd2,(unsigned)q,0,flags);}
int faccessat(int fd,const char*p,int mode,int flags){if(mode&~7||flags&~(AT_EACCESS|AT_SYMLINK_NOFOLLOW))return bad();return atcall(MX_SYS_ACCESSX,fd,p,0,mode,0,flags);}
int fchownat(int fd,const char*p,uid_t u,gid_t g,int flags){if(flags&~AT_SYMLINK_NOFOLLOW)return bad();return atcall(MX_SYS_CHOWN,fd,p,0,u,g,flags);}
int lchown(const char*p,uid_t u,gid_t g){return fchownat(AT_FDCWD,p,u,g,AT_SYMLINK_NOFOLLOW);}
int fchmodat(int fd,const char*p,int m,int flags){if(flags&~AT_SYMLINK_NOFOLLOW)return bad();m=mx_chmodmode(m);if(m<0)return -1;return atcall(MX_SYS_CHMOD,fd,p,0,m,0,flags);}

int fchdir(int fd){if(fd<0){errno=EBADF;return -1;}return atcall(MX_SYS_CHDIR,fd,".",0,0,0,0);}
