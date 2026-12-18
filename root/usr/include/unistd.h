#ifndef MX_UNISTD_H
#define MX_UNISTD_H
#include <stddef.h>
typedef int ssize_t;
typedef int pid_t;
typedef unsigned int uid_t; typedef unsigned int gid_t;
uid_t getuid(void); uid_t geteuid(void); gid_t getgid(void); gid_t getegid(void);
int setuid(uid_t); int setgid(gid_t); int seteuid(uid_t); int setegid(gid_t);
int getgroups(int,gid_t *); int chown(const char*,uid_t,gid_t);
ssize_t read(int,void *,size_t); ssize_t write(int,const void *,size_t);
int getentropy(void *,size_t);
int close(int); int link(const char *,const char *); int unlink(const char *); int rmdir(const char *);
int chdir(const char *); char *getcwd(char *,size_t); int isatty(int);
int dup(int); int dup2(int,int); int pipe(int *);
pid_t getpid(void); pid_t fork(void); int execve(const char *,char **,char **);
unsigned int sleep(unsigned int); void _exit(int);
void *sbrk(int);
long lseek(int,long,int);
int ftruncate(int,long); int truncate(const char *,long);
#define STDIN_FILENO 0
#define STDOUT_FILENO 1
#define STDERR_FILENO 2
int access(const char *,int);
pid_t tcgetpgrp(int);int tcsetpgrp(int,pid_t);
char *ttyname(int); int ttyname_r(int,char *,size_t);
#define F_OK 0
#define X_OK 1
#define W_OK 2
#define R_OK 4
extern int optind, opterr, optopt;
extern char *optarg;
int getopt(int,char *const [],const char *);
pid_t getppid(void); pid_t getpgid(pid_t); pid_t getpgrp(void);
pid_t getsid(pid_t); pid_t setsid(void);
int daemon(int,int); int setpgid(pid_t,pid_t);
int execv(const char *,char **); int execvp(const char *,char **);
extern char **environ;
unsigned int alarm(unsigned int);
int symlink(const char*,const char*);
ssize_t readlink(const char*,char*,size_t);
int symlinkat(const char*,int,const char*);
ssize_t readlinkat(int,const char*,char*,size_t);
int linkat(int,const char*,int,const char*,int);
int unlinkat(int,const char*,int);
int faccessat(int,const char*,int,int);
int fchownat(int,const char*,uid_t,gid_t,int);
int lchown(const char*,uid_t,gid_t);
int fchdir(int);
int fchown(int,uid_t,gid_t);
int chroot(const char *);
void sync(void);
char *getlogin(void);
long sysconf(int);
long pathconf(const char *,int);
size_t confstr(int,char *,size_t);
int gethostname(char *,size_t);
int sethostname(const char *,size_t);
int execl(const char *,const char *,...);
int execlp(const char *,const char *,...);
int execle(const char *,const char *,...);
#define _CS_PATH 0
#define _SC_ARG_MAX 0
#define _SC_CHILD_MAX 1
#define _SC_CLK_TCK 2
#define _SC_NGROUPS_MAX 3
#define _SC_OPEN_MAX 4
#define _SC_PAGESIZE 5
#define _SC_NPROCESSORS_CONF 6
#define _SC_NPROCESSORS_ONLN 7
#define _SC_HOST_NAME_MAX 8
#define _SC_LOGIN_NAME_MAX 9
#define _SC_PATH_MAX 10
#define _SC_NAME_MAX 11
#define _SC_2_VERSION 12
#define _SC_VERSION 13
#define _SC_LINE_MAX 14
#define _SC_TTY_NAME_MAX 15
#define _PC_LINK_MAX 0
#define _PC_MAX_CANON 1
#define _PC_MAX_INPUT 2
#define _PC_NAME_MAX 3
#define _PC_PATH_MAX 4
#define _PC_PIPE_BUF 5
#define _PC_CHOWN_RESTRICTED 6
#define _PC_NO_TRUNC 7
#define _PC_VDISABLE 8
#endif
