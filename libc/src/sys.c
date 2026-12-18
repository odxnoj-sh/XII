#include <minixel.h>
#include <mxabi.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <stdio.h>
#include <errno.h>
#include <stdlib.h>
#include <limits.h>
int errno;
int mx_call(int n,unsigned int a,unsigned int b,unsigned int c){return __mx_syscall(n,a,b,c);}
int mx_result(int r){if(r>=0)return r;switch(-r){case EPERM:case ENOTCONN:case ECONNRESET:case EISCONN:case ENOBUFS:case EMSGSIZE:case ECONNREFUSED:case ENETUNREACH:case EDESTADDRREQ:case ENXIO:case ESPIPE:case ENOENT:case ESRCH:case EINTR:case EIO:case E2BIG:case ENOEXEC:case EBADF:case ECHILD:case EAGAIN:case ENOMEM:case EACCES:case EFAULT:case EBUSY:case EEXIST:case ENOTDIR:case EISDIR:case EINVAL:case ENFILE:case EMFILE:case ENOTTY:case ENOSPC:case EPIPE:case ERANGE:case ENAMETOOLONG:case ENOSYS:case ENOTEMPTY:case ELOOP:case EOVERFLOW:case EILSEQ:errno=-r;break;default:errno=EIO;break;}return -1;}
#define result mx_result
ssize_t read(int f,void*p,size_t n){if(n>2147483647U){errno=EINVAL;return -1;}return result(mx_call(MX_SYS_READ,f,(unsigned)p,n));}
ssize_t write(int f,const void*p,size_t n){if(n>2147483647U){errno=EINVAL;return -1;}return result(mx_call(MX_SYS_WRITE,f,(unsigned)p,n));}
int open(const char*p,int flags,...){
 if(flags&(O_NOFOLLOW|O_DIRECTORY)){if(flags&O_CREAT){va_list ap;va_start(ap,flags);int m=va_arg(ap,int);va_end(ap);return openat(AT_FDCWD,p,flags,m);}return openat(AT_FDCWD,p,flags);}
 if(flags&O_CREAT){va_list ap;va_start(ap,flags);int m=va_arg(ap,int);va_end(ap);/* POSIX callers such as sbase cp pass st_mode, which includes
	 * S_IFREG; real kernels mask the permission bits. */return result(mx_call(MX_SYS_OPENMODE,(unsigned)p,flags,m&0777));}
 return result(mx_call(MX_SYS_OPEN,(unsigned)p,flags,0));
}
int creat(const char*p,int m){return open(p,O_WRONLY|O_CREAT|O_TRUNC,m);}
int fcntl(int f,int cmd,...){
    int arg=0;
    if(cmd==F_DUPFD||cmd==F_DUPFD_CLOEXEC||cmd==F_SETFD||cmd==F_SETFL){va_list ap;va_start(ap,cmd);arg=va_arg(ap,int);va_end(ap);}
    else if(cmd!=F_GETFD&&cmd!=F_GETFL){errno=EINVAL;return -1;}
    return result(mx_call(MX_SYS_FCTL,f,cmd,arg));
}
int close(int f){return result(mx_call(MX_SYS_CLOSE,f,0,0));}
pid_t fork(void){return result(mx_call(MX_SYS_FORK,0,0,0));}
int execve(const char*p,char**a,char**e){return result(mx_call(MX_SYS_EXEC,(unsigned)p,(unsigned)a,(unsigned)e));}
void _exit(int n){mx_call(MX_SYS_EXIT,n,0,0);for(;;);}
pid_t getpid(void){return result(mx_call(MX_SYS_GETPID,0,0,0));}
int pipe(int*p){return result(mx_call(MX_SYS_PIPE,(unsigned)p,0,0));}
int dup(int f){return result(mx_call(MX_SYS_DUP,f,-1,0));}
int dup2(int f,int g){return result(mx_call(MX_SYS_DUP,f,g,0));}
int chdir(const char*p){return result(mx_call(MX_SYS_CHDIR,(unsigned)p,0,0));}
char *getcwd(char*p,size_t n){int owned=0;if(!p){if(!n)n=PATH_MAX;p=malloc(n);if(!p)return NULL;owned=1;}if(!n){errno=EINVAL;return NULL;}if(result(mx_call(MX_SYS_GETCWD,(unsigned)p,n,0))<0){int saved=errno;if(owned)free(p);errno=saved;return NULL;}return p;}
int mx_statmode(int r,struct stat*s,const struct timespec*t){if(!r){s->st_dev=1;s->st_rdev=0;s->st_blksize=512;s->st_blocks=(s->st_size+511L)/512L;s->st_atim=t[0];s->st_mtim=t[1];s->st_ctim=t[2];if(s->st_type==1)s->st_mode|=S_IFREG;else if(s->st_type==2)s->st_mode|=S_IFDIR;else if(s->st_type==3||s->st_type==7)s->st_mode|=S_IFCHR;else if(s->st_type==5)s->st_mode|=S_IFIFO;else if(s->st_type==8)s->st_mode|=S_IFLNK;else if(s->st_type==4)s->st_mode|=S_IFREG;}return r;}
int stat(const char*p,struct stat*s){struct timespec t[3]={{0}};return mx_statmode(result(mx_call(MX_SYS_STATX,(unsigned)p,(unsigned)s,(unsigned)t)),s,t);}
int fstat(int fd,struct stat*s){struct timespec t[3]={{0}};return mx_statmode(result(mx_call(MX_SYS_FSTATX,fd,(unsigned)s,(unsigned)t)),s,t);}
int access(const char*p,int mode){if(mode&~7){errno=EINVAL;return -1;}return result(mx_call(MX_SYS_ACCESSX,(unsigned)p,mode,0));}
int chown(const char*p,uid_t u,gid_t g){return result(mx_call(MX_SYS_CHOWN,(unsigned)p,u,g));}
uid_t getuid(void){return mx_call(MX_SYS_GETCRED,2,0,0);}
uid_t geteuid(void){return mx_call(MX_SYS_GETCRED,0,0,0);}
gid_t getgid(void){return mx_call(MX_SYS_GETCRED,3,0,0);}
gid_t getegid(void){return mx_call(MX_SYS_GETCRED,1,0,0);}
int seteuid(uid_t id){return result(mx_call(MX_SYS_SETEID,0,id,0));}
int setegid(gid_t id){return result(mx_call(MX_SYS_SETEID,1,id,0));}
int getgroups(int n,gid_t*g){if(n<0){errno=EINVAL;return -1;}return result(mx_call(MX_SYS_GETGROUPS,n,(unsigned)g,0));}
int setgroups(size_t n,const gid_t*g){if(n>16){errno=EINVAL;return -1;}return result(mx_call(MX_SYS_SETGROUPS,n,(unsigned)g,0));}
int setuid(uid_t id){return result(mx_call(MX_SYS_SETCRED,0,id,0));}
int setgid(gid_t id){return result(mx_call(MX_SYS_SETCRED,1,id,0));}
int mkdir(const char*p,int mode){/* sbase cp passes st_mode, including S_IFDIR. */return result(mx_call(MX_SYS_MKDIRMODE,(unsigned)p,mode&01777,0));}
int unlink(const char*p){return result(mx_call(MX_SYS_UNLINK,(unsigned)p,0,0));}
unsigned int sleep(unsigned int n){while(n){unsigned int s=n>21474836U?21474836U:n;if(result(mx_call(MX_SYS_SLEEP,s*100U,0,0))<0)return n;n-=s;}return 0;}
/* stat returns a file type as well as permissions; chmod consumes only
 * permissions. MINIXEL supports the sticky bit on directories, not set-id. */
int mx_chmodmode(int m){m&=~S_IFMT;if(m<0||m>01777){errno=EINVAL;return -1;}return m;}
int chmod(const char*p,int m){m=mx_chmodmode(m);if(m<0)return -1;return result(mx_call(MX_SYS_CHMOD,(unsigned)p,m,0));}
int rmdir(const char*p){return result(mx_call(MX_SYS_RMDIR,(unsigned)p,0,0));}
void *sbrk(int n){int r=mx_call(MX_SYS_SBRK,n,0,0);if(r==-1)errno=ENOMEM;return (void*)r;}
int isatty(int f){return mx_call(MX_SYS_ISATTY,f,0,0)>0;}
int rename(const char*a,const char*b){if(!MX_SYS_RENAME){errno=ENOSYS;return -1;}return result(mx_call(MX_SYS_RENAME,(unsigned)a,(unsigned)b,0));}
int remove(const char*p){struct stat s;if(lstat(p,&s)<0)return -1;return s.st_type==2?rmdir(p):unlink(p);}

long lseek(int f,long off,int whence){return result(mx_call(MX_SYS_LSEEK,f,(unsigned)off,whence));}

unsigned int mx_monoticks(void){return (unsigned int)mx_call(MX_SYS_MONOTICKS,0,0,0);}

int link(const char*a,const char*b){return result(mx_call(MX_SYS_LINK,(unsigned)a,(unsigned)b,0));}

int ftruncate(int f,long n){if(n<0){errno=EINVAL;return -1;}return result(mx_call(MX_SYS_FTRUNCATE,f,n,0));}
int truncate(const char*p,long n){if(n<0){errno=EINVAL;return -1;}int f=open(p,O_WRONLY);if(f<0)return -1;int v=ftruncate(f,n),saved=errno;int c=close(f);if(v<0){errno=saved;return -1;}return c;}
int fchmod(int f,int mode){mode=mx_chmodmode(mode);if(mode<0)return -1;return result(mx_call(MX_SYS_FCHMOD,f,mode,0));}

int getentropy(void *p,size_t n){return mx_result(mx_call(MX_SYS_GETENTROPY,(unsigned)p,n,0));}
