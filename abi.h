typedef unsigned int uint;
typedef unsigned short ushort;
typedef unsigned char uchar;
enum { READ = 1, WRITE, OPEN, CLOSE, FORK, EXEC, WAIT, EXIT, GETPID, PIPE, DUP, CHDIR, GETCWD, STAT, MKDIR, UNLINK, LINK, READDIR, SLEEP, KILL, CHMOD, RMDIR, SBRK, ISATTY, READY, RENAME, JOBCTL, LSEEK, MONOTICKS, FSTAT, READDIRX, DIRREWIND, GETPPID, WAITX, GETPGID, GETSID, SETPGID, SETSID, SIGSEND, UMASK, OPENMODE, MKDIRMODE, GETFL, FLOCK, SIGACTION, SIGMASK, SIGPENDING, SIGRETURN, ALARM, POLL, GETCRED, SETCRED, STATX, FSTATX, CHOWN, ACCESSX, TTYGET, TTYSET, TTYGETPGRP, TTYSETPGRP, SIGACTIONX, GETGROUPS, SETGROUPS, SETEID, FCTL, FTRUNCATE, FCHMOD, PTYOPEN, TTYNAME, PTYWIN, SYMLINK, READLINK, LSTATX, ATOP, GETPRIO, SETPRIO, CPUTIME, UTIMENS, FUTIMENS, CHROOT, MKFIFO, HOSTNAME, SOCKETCALL, GETENTROPY, NSYS };
/* getcred reqemleri bunlardi
 * 0 euid 1 egid 2 ruid 3 rgid 4 suid 5 sgid
 * setcred seteid arg 0 olanda uid 1 olanda gid goturur
 * id bufden gelir 65535 den yuxari hele iwlemir */
enum { RD = 0, WR = 1, RW = 2, CREATE = 4, TRUNC = 8, APPEND = 16, EXCL = 32, NONBLOCK = 64, CLOEXEC = 128 };
enum { KEY_UP=128,KEY_DOWN,KEY_LEFT,KEY_RIGHT,KEY_HOME,KEY_END,KEY_PGUP,KEY_PGDN,KEY_DEL,KEY_INS, KEY_WM_NEW,KEY_WM_CLOSE,KEY_WM_MIN,KEY_WM_MAX,KEY_WM_NEXT,KEY_WM_PREV,KEY_WM_UP,KEY_WM_DOWN,KEY_WM_LEFT,KEY_WM_RIGHT,KEY_WM_SETTINGS, KEY_WM_RESIZE_UP, KEY_WM_RESIZE_DOWN, KEY_WM_RESIZE_LEFT, KEY_WM_RESIZE_RIGHT, KEY_WM_FLOAT, KEY_WM_BIND_BASE=160 };
enum { REG = 1, DIR, DEV, INFO, FIFO, NET, PTY, LNK, SOCK };
struct stat {
	int type, mode, size, links, ino;
};
struct mxstatx { struct stat st; uint uid, gid; };
/* cpu vaxtini iki 32 bit hisse kimi saxlayirig */
struct mxcputime { uint self_lo, self_hi, child_lo, child_hi; };
/* vaxt burda 64 bit saniye ve ns kimi gedir
 * statx fstatx lstatx c dolu olanda vaxtlari da qaytarir
 * kohne kod c-e 0 verir
 * utimens futimens iki vaxt goturur null da ola biler
 * atop vaxtin unvanini b-den goturur c 0 qalir */
struct mxtime { uint lo, hi, ns; };
#define MX_UTIME_NOW 1073741823u
#define MX_UTIME_OMIT 1073741822u
/* dirfd ile path syscalllari ucundu
 * path / ile bawlayirsa dirfd-e baxmirig
 * op kohne syscall nomresidi qalan fieldler 0 qalmalidi */
#define MX_AT_FDCWD (-100)
#define MX_AT_NOFOLLOW 1u
#define MX_AT_FOLLOW 2u
#define MX_AT_EACCESS 4u
#define MX_AT_DIRECTORY 8u
#define MX_AT_EMPTY 16u /* aciq inode-a bos path verib chown eliyirik */
struct mxat { int op,dirfd,dirfd2; uint path,b,c,flags; };
/* amd64 ucun pointer ve reqemler 64 bitdi */
struct mxat64 { int op,dirfd,dirfd2,reserved; unsigned long path,b,c,flags; };
/* terminal flagleridi
 * lflag 1 den 8 e qeder kohne deyerleri saxlayir
 * elaveler hele pty-de iwleyir */
enum { MX_IGNCR=1, MX_ICRNL=2, MX_INLCR=4 };
enum { MX_OPOST=1, MX_ONLCR=2 };
enum { MX_ECHONL=16, MX_NOFLSH=32 };
enum { MX_SIGWINCH=28 };
struct mxtermios { uint iflag,oflag,cflag,lflag; uchar cc[8]; uint ispeed,ospeed; };
/* poll-da fd 32 bitdi event ve revent 16 bitdi duzuluw eynidi */
struct mxpollfd { int fd; short events, revents; };
enum { MPOLLIN=1, MPOLLOUT=4, MPOLLERR=8, MPOLLHUP=16, MPOLLNVAL=32 };
struct direntx { int ino, type; char name[32]; };
/* c 1 olanda readdir uzun adi nul ile qaytarir */
struct dirent60 { char name[61]; };
struct direntx60 { int ino, type; char name[61]; };
struct dirent {
	char name[32];
};
/* ilk 3 bit mouse duymeleridi 8 super duymesidi
 * wheel musbet olanda scroll ozunden uzaqa gedir */
#define MOUSE_SUPER 8
struct mouse_event { int dx,dy,buttons,wheel; };

/* frame gondermezden qabaq olcunu burda yazirig */
struct fbmode { uint width,height; };

/* pixels 8 bit frame-dir rectler deyisen saheleri gosterir */
#define FB_DAMAGE_MAX 8
struct fbrect { uint x,y,w,h; };
struct fbupdate { uint pixels,count; struct fbrect rect[FB_DAMAGE_MAX]; };

/* kohne fbmode qalir buna flag da elave elemek olur */
#define FB_BANKED 1u
struct fbconfig { uint width,height,flags; };

struct mxwinsize { ushort rows, cols, xpixels, ypixels; };

/* reng rgb888 kimi gelir vga onu rgb666 edir */
#define FB_PALETTE_MAGIC 0x50414c31u
struct fbpalette { uint magic; uchar rgb[256][3]; };

/* qabaqda iwleyen session ucundu posix signal ve job control deyil */
enum { JOB_REGISTER, JOB_BEGIN, JOB_END, JOB_INTERRUPT, JOB_CLOSE };
