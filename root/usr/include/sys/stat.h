#ifndef MX_SYS_STAT_H
#define MX_SYS_STAT_H
#include <time.h>
/* Native MINIXEL stat layout: the first eight words are the kernel wire
 * structure. Timestamp fields use the optional STATX timestamp
 * extension (signed 64-bit seconds, nanoseconds). */
struct stat {
	int st_type, st_mode, st_size, st_nlink, st_ino;
	unsigned int st_uid, st_gid, st_dev;
	unsigned int st_rdev;
	long st_blocks, st_blksize;
	struct timespec st_atim, st_mtim, st_ctim;
};
#define st_atime st_atim.tv_sec
#define st_mtime st_mtim.tv_sec
#define st_ctime st_ctim.tv_sec
#define S_ISUID 04000
#define S_ISGID 02000
#define S_ISVTX 01000
#define S_IFMT 0170000
#define S_IFREG 0100000
#define S_IFDIR 0040000
#define S_IFCHR 0020000
#define S_IFBLK 0060000
#define S_IFIFO 0010000
#define S_IFLNK 0120000
#define S_IFSOCK 0140000
#define S_ISREG(m) (((m)&S_IFMT)==S_IFREG)
#define S_ISDIR(m) (((m)&S_IFMT)==S_IFDIR)
#define S_ISCHR(m) (((m)&S_IFMT)==S_IFCHR)
#define S_ISBLK(m) (((m)&S_IFMT)==S_IFBLK)
#define S_ISFIFO(m) (((m)&S_IFMT)==S_IFIFO)
#define S_ISLNK(m) (((m)&S_IFMT)==S_IFLNK)
#define S_ISSOCK(m) (((m)&S_IFMT)==S_IFSOCK)
#define S_IRWXU 0700
#define S_IRUSR 0400
#define S_IWUSR 0200
#define S_IXUSR 0100
#define S_IRWXG 0070
#define S_IRGRP 0040
#define S_IWGRP 0020
#define S_IXGRP 0010
#define S_IRWXO 0007
#define S_IROTH 0004
#define S_IWOTH 0002
#define S_IXOTH 0001
int stat(const char *,struct stat *); int mkdir(const char *,int); int chmod(const char *,int);
int fstat(int,struct stat *); int fchmod(int,int);
unsigned int umask(unsigned int);
int lstat(const char*,struct stat*);
int fstatat(int,const char*,struct stat*,int);
int mkdirat(int,const char*,int);
int fchmodat(int,const char*,int,int);
int chmodat(int,const char*,int,int);
#define UTIME_NOW ((1L << 30) - 1L)
#define UTIME_OMIT ((1L << 30) - 2L)
int utimensat(int,const char *,const struct timespec *,int);
int futimens(int,const struct timespec *);
int mknod(const char*,int,unsigned int);
int mkfifo(const char*,int);
#endif
