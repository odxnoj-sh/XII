#ifndef MX_FCNTL_H
#define MX_FCNTL_H
#define O_RDONLY 0
#define O_WRONLY 1
#define O_RDWR 2
#define O_CREAT 4
#define O_TRUNC 8
#define O_APPEND 16
#define O_EXCL 32
#define O_NONBLOCK 64
#define O_CLOEXEC 128
int open(const char *,int,...);
#define F_DUPFD 0
#define F_GETFD 1
#define F_SETFD 2
#define F_GETFL 3
#define F_SETFL 4
#define F_DUPFD_CLOEXEC 5
#define FD_CLOEXEC 1
int fcntl(int,int,...);
int creat(const char *,int);
#define AT_FDCWD (-100)
#define AT_SYMLINK_NOFOLLOW 1
#define AT_SYMLINK_FOLLOW 2
#define AT_EACCESS 4
#define AT_REMOVEDIR 8
#define AT_EMPTY_PATH 16
#define O_NOFOLLOW 256
#define O_DIRECTORY 512
int openat(int,const char*,int,...);
#endif
