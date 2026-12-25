#include "abi.h"
#ifdef __x86_64__
#include "../calls.h"
#define NCALLS CALLS
#else
#define NCALLS NSYS
#endif
#define PAGE 4096u
#define BASE 0x40000000u
#define TOP (BASE+0x04000000u)
#define USER_PAGES ((TOP-BASE)/PAGE)
#define SHARED 0x200u
#define NP 128
#define NF 64
#define NOPEN 1024
#define MAXARG 1024
#define ARGTEXT 32768
#define PATH 192
struct frame {
	uint edi, esi, ebp, sp, ebx, edx, ecx, eax, gs, fs, es, ds, vector, error, eip, cs, flags, esp, ss;
};
enum { UNUSED, RUN, BLOCK, ZOMBIE, STOPPED, HELD };
#define SIGDEPTH 4
#define SIGCOUNT 32
#define NGROUPS 16
#define TCANON 1u
#define TECHO 2u
#define TSIG 4u
#define TTOSTOP 8u
#define SA_RESTART_K 1u
#define SA_NODEFER_K 2u
#define SA_RESETHAND_K 4u
struct sigaction_k { uint handler, mask, restorer; };
struct sigcontext_k { struct frame frame; uint mask; uchar fp[512] __attribute__((aligned(16))); };
struct proc {
	int pid, parent, state, status, cwd, fd[NF], wakeio, retrying;
    int root, fifo_pending, fifo_ready;
	int pgid, sid, waitstatus, didexec, stopped_from, jobevent;
	unsigned long long cloexec;
    uint umask, uid, gid;
    uint ruid, rgid, suid, sgid, ngroups, groups[NGROUPS];
    uint sigmask, sigpending, sigdepth, alarm_at;
    int alarm_active, poll_active, poll_timed;
    uint poll_until;

    int tty_read_active, tty_read_file;
    uint tty_read_count, tty_read_until;
    struct sigaction_k sigaction[SIGCOUNT];
    uint sigflags[SIGCOUNT];
    struct sigcontext_k sigcontext[SIGDEPTH];
	uint brkbase, brkend;
	int lent, heldby;
	int session, jobactive, cancelled, consolejob;
	uint ticks, ticks_hi, switches, wake, *pd, *pt;
	unsigned long long child_ticks;
	int nice, quantum_left;
	struct frame *f;
	char name[32], args[192];
	uchar fp[512] __attribute__((aligned(16)));
	uint stack[1536] __attribute__((aligned(16)));
};
extern struct proc procs[NP], *cur;
extern uint ticks, irqs[16], calls[NCALLS], switches, memtotal, usable, used, limit;
extern uint uptime_seconds;
extern char cpu[16], cpumodel[49];
void cpubrand(char *);
extern char hostname[65];
void fpinit(uint);
void fpsave(struct proc *);
void fprestore(struct proc *);
void fpreset(struct proc *);
extern uint signature;
static inline void out(ushort p, uchar v)
{
	asm volatile ("outb %0,%1"::"a" (v), "Nd"(p));
}

static inline uchar in(ushort p)
{
	uchar v;
	asm volatile ("inb %1,%0":"=a" (v):"Nd"(p));
	return v;
}

void *memset(void *, int, __SIZE_TYPE__);
void *memcpy(void *, const void *, __SIZE_TYPE__);
int len(const char *);
int eq(const char *, const char *);
void copy(char *, const char *, int);
void panic(const char *) __attribute__((noreturn));
void panictrap(const struct frame *) __attribute__((noreturn));
extern int serial_available, kbd_available;
void kbdraw(int);
void console(int, int);
void vgaconsole(int);
int input(int);
void hw(void);
void kstack(uint);
uint *page(void);
void release(void *);
void memory(void);
void activate(struct proc *);
int space(struct proc *);
void drop(struct proc *);
int map(struct proc *, uint, int);
int share(struct proc *, struct proc *, int);
int ownpage(uint);
uint userpte(struct proc *, uint);
int valid(unsigned long, unsigned long, int);
int ustr(unsigned long, char *, int);
void fsinit(void);
void fsclocktick(void);
int rtcepoch(uint *);
void inherit(struct proc *, struct proc *);
void closeall(struct proc *);
void fifo_cancel(struct proc *);
void closeexec(struct proc *);
int fsop(int, uint, uint, uint);
int lookup(const char *);
int contents(int, uint, void *, uint);
int executable(int);
void procinit(void);
struct frame *trap(struct frame *);
void enter(struct frame *) __attribute__((noreturn));
void wakeio(void);
void keyirq(void);
void keybyte(int);
void mousemove(int, int, int, int);
void inputinit(void);
int keyready(void);
int keyget(void);
int keybreak(void);
int dropbreak(void);
int mouseready(void);
int retry(void);
int retryat(uint);
void ttysignal(int,int);
void ttysignal_session(int,int,int);
void ptysessionexit(struct proc *);
void pipesignal(void);
void event(int, uint, uint, uint, uint);
int info(int, int, char *, int);
int control(const char *, int);
enum { TENTER, TRETURN, TFORK, TEXEC, TEXIT, TSWITCH, TFAULT, TIRQ };
extern const char *sysnames[NCALLS];
struct buf {
	char *p;
	int n, cap;
};
void word(struct buf *, const char *);
void num(struct buf *, uint);
void field(struct buf *, const char *, uint);
void fsstats(struct buf *);
void diskstats(struct buf *);
void fdinfo(struct buf *, struct proc *);
int procdir(int);
void unproc(int);
void rootfds(struct proc *);
extern const char *knames[], *pnames[];
void tracefork(int);
void traceend(int);
void traceinfo(struct buf *);
void tracesummary(struct buf *);
void tracetarget(struct buf *);
extern int hasaudio, hasmic;
void audioinit(void);
void audiotick(void);
int audioopen(void);
void audioclose(void);
int audioready(void);
int audiowrite(const uchar *, uint, int);
int micopen(void);
void micclose(void);
int micready(void);
int micread(uchar *, uint, int);
int curpid(void);
int storageinit(void);
int commit(void);
int storageio(void *, uint);
int snapshot(int);
void storageinfo(struct buf *);
int storageroot(void);
uint ataprobe(uint);
uint ataselect(uint);
const char *atamodel(uint);
void atastring(const void *, char *);
void diskline(struct buf *, uint, uint, const char *, const char *);
void partline(struct buf *, uint, uint, uint, const char *);
void mbrlines(struct buf *, uint, const uchar *);
void partition_text(struct buf *);
int ataio(uint, void *, uint, int);
int ataflush(void);
uint storageselect(uint);
void storageclaim(uint);
void storagerestore(void);
int rawread(uint, void *);
int rawwrite(uint, const void *);
int storageflush(void);
int installrun(uint, uint, uint);
int formatroot(uint,int (*)(uint,void *),int (*)(uint,const void *));
struct vfsmeta { int type, mode; uint size, uid, gid, atime, mtime, ctime; };
int vfsmeta(int, struct vfsmeta *);
int vfsdir(int, int, char *, int *);
extern int mounted;
#include "netabi.h"
extern int ethernet;
void netinit(void);void netpoll(void);int netopen(int);void netclose(int);
int netio(int,int,int,char*,uint,int*);void netinfo(struct buf*);
int netdir(int,int,int);void networkfiles(void);
void netirq(uint);
const char *netdriver(void);
int hwentropy(uint,uint);
int socketcall(uint,uint,unsigned long);
int sockopen(int);
int sockaccept(int,int);
int sockset(int,int,uint,uint,int);
void sockinfo(int,struct buf *);
void netaddress(struct buf *,const void *);
int sockattach(int,int);
int sockslot(uint,int *);
void sockclose(int);
int sockevents(int,int);
void socktimeouts(void);
int sockdata(int,int,char *,uint,int);
extern uint schedules;int grow(int);
int memcmp(const void*,const void*,__SIZE_TYPE__);void rtcinfo(struct buf*);
extern int hasfb,hasmouse,graphics;
void fontload(void);void textcell(int);void textcaret(int);void displayprobe(void);int displayopen(void);
void displayclose(void);int displaywrite(char*,uint);int displayread(char*,uint);
int mouseread(void*,uint);int inputready(int);


void *mapio(uint, uint);

int takebreak(void);
void serialpoll(void);
int consolejobactive(void);
