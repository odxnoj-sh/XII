typedef unsigned int uint;
typedef unsigned short ushort;
typedef unsigned char uchar;
enum { READ = 1, WRITE, OPEN, CLOSE, FORK, EXEC, WAIT, EXIT, GETPID, PIPE, DUP, CHDIR, GETCWD, STAT, MKDIR, UNLINK, LINK, READDIR, SLEEP, KILL, CHMOD, RMDIR, SBRK, ISATTY, READY, RENAME, JOBCTL, LSEEK, MONOTICKS, FSTAT, READDIRX, DIRREWIND, GETPPID, WAITX, GETPGID, GETSID, SETPGID, SETSID, SIGSEND, UMASK, OPENMODE, MKDIRMODE, GETFL, FLOCK, SIGACTION, SIGMASK, SIGPENDING, SIGRETURN, ALARM, POLL, GETCRED, SETCRED, STATX, FSTATX, CHOWN, ACCESSX, TTYGET, TTYSET, TTYGETPGRP, TTYSETPGRP, SIGACTIONX, GETGROUPS, SETGROUPS, SETEID, FCTL, FTRUNCATE, FCHMOD, PTYOPEN, TTYNAME, PTYWIN, SYMLINK, READLINK, LSTATX, ATOP, GETPRIO, SETPRIO, CPUTIME, UTIMENS, FUTIMENS, CHROOT, MKFIFO, HOSTNAME, SOCKETCALL, GETENTROPY, INSTALL, NSYS };




enum { RD = 0, WR = 1, RW = 2, CREATE = 4, TRUNC = 8, APPEND = 16, EXCL = 32, NONBLOCK = 64, CLOEXEC = 128 };
enum { KEY_UP=128,KEY_DOWN,KEY_LEFT,KEY_RIGHT,KEY_HOME,KEY_END,KEY_PGUP,KEY_PGDN,KEY_DEL,KEY_INS, KEY_WM_NEW,KEY_WM_CLOSE,KEY_WM_MIN,KEY_WM_MAX,KEY_WM_NEXT,KEY_WM_PREV,KEY_WM_UP,KEY_WM_DOWN,KEY_WM_LEFT,KEY_WM_RIGHT,KEY_WM_SETTINGS, KEY_WM_RESIZE_UP, KEY_WM_RESIZE_DOWN, KEY_WM_RESIZE_LEFT, KEY_WM_RESIZE_RIGHT, KEY_WM_FLOAT, KEY_WM_BIND_BASE=160 };
enum { REG = 1, DIR, DEV, INFO, FIFO, NET, PTY, LNK, SOCK };
struct stat {
	int type, mode, size, links, ino;
};
struct mxstatx { struct stat st; uint uid, gid; };

struct mxcputime { uint self_lo, self_hi, child_lo, child_hi; };





struct mxtime { uint lo, hi, ns; };
#define MX_UTIME_NOW 1073741823u
#define MX_UTIME_OMIT 1073741822u



#define MX_AT_FDCWD (-100)
#define MX_AT_NOFOLLOW 1u
#define MX_AT_FOLLOW 2u
#define MX_AT_EACCESS 4u
#define MX_AT_DIRECTORY 8u
#define MX_AT_EMPTY 16u
struct mxat { int op,dirfd,dirfd2; uint path,b,c,flags; };

struct mxat64 { int op,dirfd,dirfd2,reserved; unsigned long path,b,c,flags; };



enum { MX_IGNCR=1, MX_ICRNL=2, MX_INLCR=4, MX_VTKEY=8 };
enum { MX_OPOST=1, MX_ONLCR=2 };
enum { MX_ECHONL=16, MX_NOFLSH=32 };
enum { MX_SIGWINCH=28 };
struct mxtermios { uint iflag,oflag,cflag,lflag; uchar cc[8]; uint ispeed,ospeed; };

struct mxpollfd { int fd; short events, revents; };
enum { MPOLLIN=1, MPOLLOUT=4, MPOLLERR=8, MPOLLHUP=16, MPOLLNVAL=32 };
struct direntx { int ino, type; char name[32]; };

struct dirent60 { char name[61]; };
struct direntx60 { int ino, type; char name[61]; };
struct dirent {
	char name[32];
};


#define MOUSE_SUPER 8
struct mouse_event { int dx,dy,buttons,wheel; };


struct fbmode { uint width,height; };


#define FB_DAMAGE_MAX 8
struct fbrect { uint x,y,w,h; };
struct fbupdate { uint pixels,count; struct fbrect rect[FB_DAMAGE_MAX]; };


#define FB_BANKED 1u
struct fbconfig { uint width,height,flags; };

struct fbinfo { uint width,height,maxwidth,maxheight; };

struct mxwinsize { ushort rows, cols, xpixels, ypixels; };


#define FB_PALETTE_MAGIC 0x50414c31u
struct fbpalette { uint magic; uchar rgb[256][3]; };


#define INSTALL_FREE 255u
#define INSTALL_CHECK 256u


enum { JOB_REGISTER, JOB_BEGIN, JOB_END, JOB_INTERRUPT, JOB_CLOSE };
