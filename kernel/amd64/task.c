#include "platform.h"
#include "../../abi.h"
#include <elf.h>
#include <cpuid.h>

#define BASE 0x40000000ULL
#define PAGE 4096ULL
#define HEAP_LIMIT (BASE+(1ULL<<30))
#define TOP 0x00007fffffffe000ULL
#define STACK (TOP-8*PAGE)
#define FRAME_MASK 0x000ffffffffff000ULL
#define TABLE(name) static uint64_t name[512] __attribute__((aligned(4096)))
TABLE(low);
TABLE(stack_pdpt);
TABLE(stack_directory);
struct context {
	uint64_t ax,cx,dx,bx,bp,si,di,r8,r9,r10,r12,r13,r14,r15,irq,r11;
	uint64_t ip,cs,flags,sp,ss;
};
enum { UNUSED, RUNNABLE, WAITING, IO_WAIT, SLEEPING, DEAD };
#define TASKS 16
#define SIGBIT(n) (1u<<((n)-1))
struct sigact { uint64_t handler, mask, restorer; uint32_t flags; };
struct sigctx { struct context frame; uint32_t mask; unsigned char fp[576] __attribute__((aligned(64))); };
struct task {
	uint64_t pages[512] __attribute__((aligned(4096)));
	uint64_t stack_pt[512] __attribute__((aligned(4096)));
	unsigned char fp[576] __attribute__((aligned(64)));
	struct context frame;
	uint64_t heap, end, tls, wake,cpu_ticks;
	int pid,parent,state,status,waitstatus,waiting,retrying,fd[16];
	uint32_t sigpending,sigmask,alarm_at,poll_at;
	int alarm_active,sigdepth,poll_active,poll_timed,sleeping;
	uint32_t uid,gid,ruid,rgid,suid,sgid,umask,session;
	int nice,jobactive,cancelled,forced_exit;
	uint16_t fdstate[16];
	struct sigact sigaction[32];
	struct sigctx sigctx[4];
	char cwd[192],cmdline[192];
};
static struct task tasks[TASKS], *current=tasks;
#define heap_start (current->heap)
#define brk (current->end)
static int next_pid=2;
static uint64_t ticks,noexec;
uint64_t kernel_ticks(void) { return ticks; }
int task_pid_at(unsigned i)
{
	if (i>=TASKS) return 0;
	struct task *p=tasks+i;
	return p->state!=UNUSED && p->state!=DEAD ? p->pid : 0;
}
int task_cmdline(int pid,char *out,size_t cap)
{
	for (unsigned i=0;i<TASKS;i++) {
		if (task_pid_at(i)!=pid) continue;
		size_t n=__builtin_strlen(tasks[i].cmdline);
		if (n>=cap) n=cap-1;
		__builtin_memcpy(out,tasks[i].cmdline,n);
		out[n]=0;
		return n;
	}
	return -2;
}
static unsigned epoch;
static int epoch_valid;
int task_walltime(uint32_t *seconds)
{
	if (!epoch_valid) return -5;
	*seconds=epoch+(uint32_t)(ticks/100);
	return 0;
}
uint32_t task_uid(void) { return current->uid; }
uint32_t task_gid(void) { return current->gid; }
uint32_t task_ruid(void) { return current->ruid; }
uint32_t task_rgid(void) { return current->rgid; }
extern int rtcepoch(unsigned *);
extern char timer_entry[],spurious_entry[];
extern uint64_t pml4[],pdpt[], directories[], gdt[], vectors[];
extern char kernel_readonly_end[], trap_top[], syscall_entry[], _binary_init_elf_start[], _binary_init_elf_end[];
extern int enter_user(uint64_t, uint64_t);
extern _Noreturn void leave_user(int);
struct gate {
	uint16_t lo, cs;
	uint8_t ist, attr;
	uint16_t mid;
	uint32_t hi, zero;
} __attribute__((packed));
static struct gate idt[256];
static struct {
	uint32_t zero;
	uint64_t rsp[3], reserved1, ist[7], reserved2;
	uint16_t reserved3, iomap;
} __attribute__((packed)) tss;
static void msr(uint32_t reg, uint64_t val)
{
	asm volatile("wrmsr" :: "c"(reg), "a"((uint32_t)val), "d"((uint32_t)(val>>32)));
}
static unsigned char clean_fp[576] __attribute__((aligned(64)));
static int xsave;
static unsigned char double_fault_stack[8192] __attribute__((aligned(16)));
static void reset_fp(void)
{
	clean_fp[0] = 0x7f; clean_fp[1] = 3; /* Initial x87 control word */
	clean_fp[24] = 0x80; clean_fp[25] = 0x1f; /* Initial MXCSR */
	clean_fp[512] = 3; /* XSTATE_BV: x87 and SSE state are valid. */
	if (xsave)
		asm volatile("xrstor64 %0" :: "m"(clean_fp), "a"(3), "d"(0) : "memory");
	else
		asm volatile("fxrstor64 %0" :: "m"(clean_fp) : "memory");
}

static void setup(void)
{
	uintptr_t t = (uintptr_t)&tss;
	tss.rsp[0] = (uintptr_t)trap_top;
	tss.ist[0] = (uintptr_t)double_fault_stack + sizeof(double_fault_stack);
	tss.iomap = sizeof(tss);
	gdt[5] = (sizeof(tss)-1) | ((t&0xffffff)<<16) | (0x89ULL<<40) | ((t&0xff000000)<<32);
	gdt[6] = t>>32;
	asm volatile("ltr %w0" :: "r"(40) : "memory");
	for (size_t i = 0; i < 32; i++) {
		uint64_t addr = vectors[i];
		idt[i] = (struct gate){addr,8,i==8,0x8e,addr>>16,addr>>32,0};
	}
	uintptr_t tentry=(uintptr_t)timer_entry, spurious=(uintptr_t)spurious_entry;
	idt[32]=(struct gate){tentry,8,0,0x8e,tentry>>16,tentry>>32,0};
	idt[255]=(struct gate){spurious,8,0,0x8e,spurious>>16,spurious>>32,0};
	struct { uint16_t limit; uint64_t addr; } __attribute__((packed)) desc = {sizeof(idt)-1,(uintptr_t)idt};
	asm volatile("lidt %0" :: "m"(desc));
	unsigned a,b,c,d;
	__cpuid(0x80000001,a,b,c,d);
	if (!(d & (1u<<11))) fail("no syscall");
	if (d & (1u<<20)) noexec = 1ULL<<63;
	asm volatile("rdmsr" : "=a"(a),"=d"(d) : "c"(0xc0000080));
	uint64_t efer=((uint64_t)d<<32)|a|1;
	if (noexec) efer|=1ULL<<11; /* Enable NXE before installing NX PTEs. */
	msr(0xc0000080,efer);
	msr(0xc0000081, (8ULL<<32)|(19ULL<<48));
	msr(0xc0000082, (uintptr_t)syscall_entry);
	msr(0xc0000084, 0x47700); /* Clear TF/IF/DF/IOPL/NT/AC on entry. */
	uint64_t cr;
	asm volatile("mov %%cr0,%0" : "=r"(cr));
	cr = (cr & ~12ULL) | 2;
	asm volatile("mov %0,%%cr0" :: "r"(cr));
	asm volatile("mov %%cr4,%0" : "=r"(cr));
	__cpuid(1,a,b,c,d);
	xsave = !!(c & (1u<<26));
	if (xsave) cr |= 1u<<18;
	cr |= 0x600;
	asm volatile("mov %0,%%cr4; fninit" :: "r"(cr));
	if (xsave) {
		asm volatile("xsetbv" :: "a"(3),"d"(0),"c"(0));
	}
	/* Split the kernel's bootstrap large page for null, W^X and CR0.WP. */
	for (size_t i = 1; i < 512; i++) {
		uint64_t va = i*PAGE;
		int text = va >= 0x100000 && va < (uintptr_t)kernel_readonly_end;
		low[i] = va | (text ? 1 : 3|noexec);
	}
	directories[0] = (uintptr_t)low|3;
	for (size_t i = 1; i < 2048; i++) directories[i] |= noexec;
	pdpt[1]=(uintptr_t)current->pages|7;
	pml4[(STACK>>39)&511]=(uintptr_t)stack_pdpt|7;
	stack_pdpt[(STACK>>30)&511]=(uintptr_t)stack_directory|7;
	stack_directory[(STACK>>21)&511]=(uintptr_t)current->stack_pt|7;
	asm volatile("mov %%cr3,%0; mov %0,%%cr3" : "=r"(cr) :: "memory");
}

static void flush(uint64_t va)
{
	asm volatile("invlpg (%0)" :: "r"(va) : "memory");
}
static uint64_t *slot(struct task *p,uint64_t va,int create)
{
	size_t i=(va>>12)&511;
	if (va>=STACK && va<TOP) return p->stack_pt+i;
	if (va<BASE || va>=HEAP_LIMIT) return NULL;
	uint64_t *dir=p->pages+((va>>21)&511);
	if (!*dir && create) {
		uint64_t table=alloc_table();
		if (table) *dir=table|7;
	}
	return *dir ? (uint64_t *)(*dir&FRAME_MASK)+i : NULL;
}
static int new_page(uint64_t va)
{
	uint64_t *pte=slot(current,va,1);
	if (!pte || *pte) return 0;
	uint64_t frame=alloc_page();
	if (!frame) return 0;
	*pte=frame|7|noexec;
	flush(va);
	for (size_t j=0;j<PAGE/8;j++) ((uint64_t *)va)[j]=0;
	return 1;
}
static void unmap(uint64_t va)
{
	uint64_t *pte=slot(current,va,0);
	uint64_t frame=*pte&FRAME_MASK;
	*pte=0; flush(va); free_page(frame);
}
static int accessible(uint64_t a,uint64_t n,int write)
{
	uint64_t limit=a>=STACK ? TOP : HEAP_LIMIT;
	if (a<BASE || a>=limit || n>limit-a) return 0;
	for (uint64_t va=a&-PAGE; n && va<a+n; va+=PAGE) {
		uint64_t *pte=slot(current,va,0);
		if (!pte || !(*pte&1) || (write && !(*pte&2))) return 0;
	}
	return 1;
}
int task_accessible(uint64_t a,uint64_t n,int write)
{
	return accessible(a,n,write);
}
static int task_copy_bytes(uint64_t addr,void *dst,size_t n)
{
	size_t done=0;
	while (done<n) {
		uint64_t page=addr+done;
		uint64_t *pte=slot(current,page,0);
		if (!pte || !(*pte&1)) return -1;
		uint64_t frame=(*pte)&FRAME_MASK;
		size_t off=page&(PAGE-1),avail=PAGE-off;
		if (avail>n-done) avail=n-done;
		uchar *src=(uchar *)frame+off,*out=(uchar *)dst+done;
		for (size_t i=0;i<avail;i++) out[i]=src[i];
		done+=avail;
	}
	return 0;
}
int task_copy_in(uint64_t addr,void *dst,size_t n)
{
	return task_copy_bytes(addr,dst,n);
}
static long grow(long delta)
{
	uint64_t old = brk, end = old+delta;
	if (end < heap_start || end > HEAP_LIMIT-PAGE) return -12;
	uint64_t first = (old+PAGE-1)&-PAGE, last = (end+PAGE-1)&-PAGE;
	for (uint64_t va = first; va < last; va += PAGE)
		if (!new_page(va)) {
			while (va > first) { va -= PAGE; unmap(va); }
			return -12;
		}
	for (uint64_t va = last; va < first; va += PAGE) unmap(va);
	brk = end;
	return old;
}
static int slot_fd(long fd)
{
	if ((unsigned long)fd>=16 || !current->fd[fd]) return -1;
	return current->fd[fd]-1;
}
#define PIPE_HANDLE 64
#define PTY_HANDLE 128
#define DEV_HANDLE 192
#define KBD_HANDLE (DEV_HANDLE+0)
#define MOUSE_HANDLE (DEV_HANDLE+1)
#define FB_HANDLE (DEV_HANDLE+2)
#define FD_NONBLOCK 4
#define FD_CLOEXEC 8
#define FD_APPEND 16
static int pty_slot(const char *);
static int pty_access(int,unsigned,uint32_t,uint32_t);
static int dev_of(const char *);
static int dev_handle(int);
static void reference(int,int);
static int fb_refs;
static int open_path(const char *path,unsigned flags,unsigned mode,unsigned options)
{
	if ((flags&3)==3 || (flags&~255u)) return -22;
	unsigned state=(flags&3)|((flags&APPEND)?FD_APPEND:0)|
		((flags&NONBLOCK)?FD_NONBLOCK:0)|((flags&CLOEXEC)?FD_CLOEXEC:0);
	int pty=pty_slot(path);
	if (pty>=0) {
		if (options&MX_AT_DIRECTORY) return -20;
		if (flags&(CREATE|TRUNC|EXCL)) return -22;
		unsigned need=(flags&3)==WR?2:(flags&3)==RW?6:4;
		int rc=pty_access(pty,need,current->uid,current->gid);
		if (rc) return rc;
		for (int i=0;i<16;i++) if (!current->fd[i]) {
			current->fd[i]=PTY_HANDLE+pty*2+2;
			current->fdstate[i]=state;
			reference(PTY_HANDLE+pty*2+1,1);
			return i;
		}
		return -24;
	}
	if (dev_of(path)>=0) {
		int dev=dev_of(path);
		if (options&MX_AT_DIRECTORY) return -20;
		int i=-1;
		for (int j=0;j<16;j++) if (!current->fd[j]) { i=j; break; }
		if (i<0) return -24;
		if (dev==FB_HANDLE) {
			if (fb_refs) return -1;
			fb_device_open();
		}
		current->fd[i]=dev+1;
		current->fdstate[i]=state;
		reference(dev,1);
		return i;
	}
	for (int i=0;i<16;i++) if (!current->fd[i]) {
		int handle=file_open_options(path,flags&~(NONBLOCK|CLOEXEC),mode,options);
		if (handle<0) return handle;
		current->fd[i]=handle+1;
		current->fdstate[i]=state;
		return i;
	}
	return -24;
}
#define PIPE_SIZE 4096
#define PTY_SIZE 4096
#define NPTY 8
#define RETRY_IO (-4096L)
static struct pipe {
	unsigned readers,writers,start,count;
	uint8_t data[PIPE_SIZE];
} pipes[16];
static struct pty {
	unsigned used,mrefs,srefs,mstart,mcount,sstart,scount,sready,eof;
	uint32_t uid,gid;
	uint8_t tom[PTY_SIZE],tos[PTY_SIZE];
	struct mxtermios term;
	struct mxwinsize win;
} ptys[NPTY];
int pty_index_used(unsigned i)
{
	return i<NPTY && ptys[i].used;
}
static void pty_free(struct pty *p)
{
	__builtin_memset(p,0,sizeof(*p));
}
static void pty_reference(int handle,int delta)
{
	struct pty *p=ptys+(handle-PTY_HANDLE)/2;
	if (handle&1) {
		int before=p->srefs;
		if (delta>0) p->srefs+=delta;
		else if (p->srefs>=(unsigned)-delta) p->srefs+=delta;
		else p->srefs=0;
		(void)before;
	} else {
		if (delta>0) p->mrefs+=delta;
		else if (p->mrefs>=(unsigned)-delta) p->mrefs+=delta;
		else p->mrefs=0;
	}
	if (!p->mrefs && !p->srefs) pty_free(p);
}
static int dev_of(const char *path)
{
	if (!__builtin_strncmp(path,"/dev/kbd",8)) return KBD_HANDLE;
	if (!__builtin_strncmp(path,"/dev/mouse",10)) return MOUSE_HANDLE;
	if (!__builtin_strncmp(path,"/dev/fb",7)) return FB_HANDLE;
	return -1;
}
static int dev_handle(int h)
{
	return h==KBD_HANDLE||h==MOUSE_HANDLE||h==FB_HANDLE;
}
static int dev_stat(const char *path,void *dst)
{
	int h=dev_of(path);
	if (h<0) return -2;
	struct stat st={.type=DEV,.mode=h==FB_HANDLE?0200:0400,.size=0,.links=1,.ino=h};
	__builtin_memcpy(dst,&st,sizeof(st));
	return 0;
}
static int dev_statx(const char *path,void *dst)
{
	int h=dev_of(path);
	if (h<0) return -2;
	struct mxstatx x;
	__builtin_memset(&x,0,sizeof(x));
	struct stat st={.type=DEV,.mode=h==FB_HANDLE?0200:0400,.size=0,.links=1,.ino=h};
	__builtin_memcpy(&x.st,&st,sizeof(st));
	x.uid=0;x.gid=0;
	__builtin_memcpy(dst,&x,sizeof(x));
	return 0;
}
static void reference(int handle,int delta)
{
	if (handle>=DEV_HANDLE) {
		if (handle==FB_HANDLE) {
			if (delta>0) fb_refs+=delta;
			else {
				fb_refs+=delta;
				if (fb_refs<=0) { fb_refs=0; fb_device_close(); }
			}
		}
		return;
	}
	if (handle>=PTY_HANDLE) pty_reference(handle,delta);
	else if (handle>=PIPE_HANDLE) {
		struct pipe *p=pipes+(handle-PIPE_HANDLE)/2;
		if (handle&1) p->writers+=delta;
		else p->readers+=delta;
	} else if (handle>=3) {
		if (delta==1) file_retain(handle);
		else file_close(handle);
	}
}
static int pty_slot(const char *path)
{
	static const char prefix[]="/dev/pts/";
	if (__builtin_strncmp(path,prefix,sizeof(prefix)-1)) return -2;
	const char *s=path+sizeof(prefix)-1;
	if (s[0]<'0'||s[0]>'7'||s[1]) return -2;
	int i=s[0]-'0';
	return ptys[i].used && ptys[i].mrefs ? i : -2;
}
static int pty_access(int slot,unsigned need,uint32_t uid,uint32_t gid)
{
	return file_mode_access(0620,ptys[slot].uid,ptys[slot].gid,need,uid,gid);
}
static void pty_put(uint8_t *ring,unsigned *start,unsigned *count,int c)
{
	ring[(*start+*count)%PTY_SIZE]=c; (*count)++;
}
static int pty_has_room(unsigned at,unsigned n)
{
	return at+n<=PTY_SIZE;
}
static void pty_output(struct pty *p,int c,uint8_t *ring,unsigned *start,unsigned *count)
{
	if(c=='\n' && (p->term.oflag&3)==3) pty_put(ring,start,count,'\r');
	pty_put(ring,start,count,c);
}
static long pty_io(int handle,uint8_t *buf,size_t len,int write)
{
	struct pty *p=ptys+(handle-PTY_HANDLE)/2;
	int master=!(handle&1);
	if (!len) return 0;
	if (write) {
		if (master) {
			if (!p->srefs) return -5;
			int canon=!!(p->term.lflag&1);
			size_t i;
			for (i=0;i<len;i++) {
				int c=buf[i];
				if (c=='\r') { if (p->term.iflag&1) continue; if (p->term.iflag&2) c='\n'; }
				else if (c=='\n' && (p->term.iflag&4)) c='\r';
				if (canon) {
					int erase=p->term.cc[2] && c==p->term.cc[2];
					int kill=p->term.cc[3] && c==p->term.cc[3];
					int eofc=p->term.cc[4] && c==p->term.cc[4];
					if (erase) {
						if (p->scount>p->sready) {
							p->scount--;
							if (p->term.lflag&2) {
								if (pty_has_room(p->mcount,3)) { pty_put(p->tom,&p->mstart,&p->mcount,8); pty_put(p->tom,&p->mstart,&p->mcount,' '); pty_put(p->tom,&p->mstart,&p->mcount,8); }
							}
						}
						continue;
					}
					if (kill) {
						p->scount=p->sready;
						if ((p->term.lflag&2) && pty_has_room(p->mcount,2)) pty_output(p,'\n',p->tom,&p->mstart,&p->mcount);
						continue;
					}
					if (eofc) { if (p->scount>p->sready) p->sready=p->scount; else p->eof=1; continue; }
				}
				if (p->scount==PTY_SIZE) break;
				pty_put(p->tos,&p->sstart,&p->scount,c);
				if (p->term.lflag&2) {
					int need=(c=='\n' && (p->term.oflag&3)==3)?2:1;
					if (pty_has_room(p->mcount,need)) pty_output(p,c,p->tom,&p->mstart,&p->mcount);
				}
				if ((p->term.lflag&1) && c=='\n') p->sready=p->scount;
			}
			return i;
		}
		if (!p->mrefs) return -5;
		size_t i;
		for (i=0;i<len;i++) {
			int c=buf[i];
			int need=(c=='\n' && (p->term.oflag&3)==3)?2:1;
			if (!pty_has_room(p->mcount,need)) break;
			pty_output(p,c,p->tom,&p->mstart,&p->mcount);
		}
		return i;
	}
	unsigned *start=master?&p->mstart:&p->sstart;
	unsigned *count=master?&p->mcount:&p->scount;
	unsigned avail=*count;
	if (!master) {
		if (p->term.lflag&1) avail=p->sready;
		if (!avail && p->eof) { p->eof=0; return 0; }
	}
	if (!avail) {
		if ((master && !p->srefs) || (!master && !p->mrefs)) return 0;
		return RETRY_IO;
	}
	if (len>avail) len=avail;
	for (size_t i=0;i<len;i++) {
		buf[i]=master?p->tom[(*start)++%PTY_SIZE]:p->tos[(*start)++%PTY_SIZE];
		(*count)--;
		if (!master && (p->term.lflag&1) && p->sready) p->sready--;
	}
	return len;
}
static int pty_stat(const char *path,void *dst)
{
	int i=pty_slot(path);
	if (i<0) return -2;
	struct stat st={.type=DEV,.mode=0620,.size=0,.links=1,.ino=1000+i};
	__builtin_memcpy(dst,&st,sizeof(st));
	return 0;
}
static int pty_statx(const char *path,void *dst)
{
	int slot=pty_slot(path);
	if (slot<0) return -2;
	struct mxstatx x={.st={.type=DEV,.mode=0620,.size=0,.links=1,.ino=1000+slot},
		.uid=ptys[slot].uid,.gid=ptys[slot].gid};
	__builtin_memcpy(dst,&x,sizeof(x));
	return 0;
}
static int pipe_open(uint64_t addr)
{
	if (!accessible(addr,2*sizeof(int),1)) return -14;
	int a=-1,b=-1;
	for (int i=0;i<16;i++) if (!current->fd[i]) {
		if (a<0) a=i;
		else { b=i; break; }
	}
	if (b<0) return -24;
	for (int i=0;i<16;i++) {
		struct pipe *p=pipes+i;
		if (p->readers || p->writers) continue;
		p->readers=p->writers=1; p->start=p->count=0;
		current->fd[a]=PIPE_HANDLE+i*2+1;
		current->fd[b]=PIPE_HANDLE+i*2+2;
		current->fdstate[a]=current->fdstate[b]=0;
		((int *)addr)[0]=a; ((int *)addr)[1]=b;
		return 0;
	}
	return -23;
}
static long pipe_io(int handle,uint8_t *buf,size_t len,int write)
{
	if ((handle&1)!=write) return -9;
	struct pipe *p=pipes+(handle-PIPE_HANDLE)/2;
	if (!len) return 0;
	if (write && !p->readers) return -32;
	if ((!write && !p->count) || (write && PIPE_SIZE-p->count<(len>PIPE_SIZE?1:len)))
		return !write && !p->writers ? 0 : RETRY_IO;
	size_t avail=write ? PIPE_SIZE-p->count : p->count;
	if (len>avail) len=avail;
	for (size_t i=0;i<len;i++) {
		if (write) p->data[(p->start+p->count++)%PIPE_SIZE]=buf[i];
		else { buf[i]=p->data[p->start]; p->start=(p->start+1)%PIPE_SIZE; p->count--; }
	}
	return len;
}
static int close_fd(long fd)
{
	int handle=slot_fd(fd);
	if (handle<0) return -9;
	current->fd[fd]=0;
	current->fdstate[fd]=0;
	reference(handle,-1);
	return 0;
}
static int user_string(uint64_t,char *,size_t);
static int user_path(uint64_t src,char *path)
{
	char leaf[192];
	int rc=user_string(src,leaf,sizeof(leaf));
	if (rc) return rc;
	if (!leaf[0]) return -2;
	size_t n=0;
	if (leaf[0]!='/') {
		while (current->cwd[n]) { path[n]=current->cwd[n]; n++; }
		if (n>1) path[n++]='/';
	}
	size_t j=0;
	do {
		if (n==192) return -36;
		path[n++]=leaf[j];
	} while (leaf[j++]);
	return 0;
}
static int at_user_path(int dirfd,uint64_t src,char *path)
{
	char name[192],base[192];
	int rc=user_string(src,name,sizeof(name));
	if (rc) return rc;
	if (!name[0]) return -2;
	if (name[0]=='/') {
		size_t n=__builtin_strlen(name)+1;
		if (n>192) return -36;
		__builtin_memcpy(path,name,n); return 0;
	}
	if (dirfd==MX_AT_FDCWD) {
		__builtin_strncpy(base,current->cwd,sizeof(base)-1); base[sizeof(base)-1]=0;
	} else {
		int handle=slot_fd(dirfd);
		if (handle<0) return -9;
		if ((rc=file_fdpath(handle,base,sizeof(base)))) return rc;
	}
	size_t n=__builtin_strlen(base),m=__builtin_strlen(name);
	if (n+m+(n>1?2:1)>sizeof(base)) return -36;
	__builtin_memcpy(path,base,n);
	if (n>1) path[n++]='/';
	__builtin_memcpy(path+n,name,m+1);
	return 0;
}
static void set_cwd(const char *path)
{
	/* Traversal already validated every component against the filesystem. */
	char *out=current->cwd;
	size_t n=1; out[0]='/';
	while (*path) {
		while (*path=='/') path++;
		const char *start=path;
		while (*path && *path!='/') path++;
		size_t size=path-start;
		if (!size || (size==1 && start[0]=='.')) continue;
		if (size==2 && start[0]=='.' && start[1]=='.') {
			while (n>1 && out[n-1]!='/') n--;
			if (n>1) n--;
		} else {
			if (n>1) out[n++]='/';
			__builtin_memcpy(out+n,start,size); n+=size;
		}
	}
	out[n]=0;
}
static void fp_save(unsigned char *);
static void retire(int,int);
static void restore_fp(unsigned char *p)
{
	if (xsave) asm volatile("xrstor64 (%0)"::"r"(p),"a"(3),"d"(0):"memory");
	else asm volatile("fxrstor64 (%0)"::"r"(p):"memory");
}
static void sig_queue(struct task *p,int sig)
{
	if (sig<=0 || sig>=32) return;
	if (sig==17 || sig==28) { if (!p->sigaction[sig].handler) return; }
	p->sigpending|=SIGBIT(sig);
	if (p->state==SLEEPING || p->state==IO_WAIT || p->state==WAITING) p->state=RUNNABLE;
}
static int sig_deliver(void)
{
	if (!current || current->state!=RUNNABLE) return 0;
	for (int sig=1;sig<32;sig++) {
		uint32_t bit=SIGBIT(sig);
		if (!(current->sigpending&bit) || (current->sigmask&bit)) continue;
		struct sigact a=current->sigaction[sig];
		if (a.handler==1 || (!a.handler && (sig==17||sig==28))) {
			current->sigpending&=~bit; continue;
		}
		if (!a.handler) {
			current->sigpending&=~bit;
			if (current==tasks) { continue; } /* PID 1 ignores unhandled signals. */
			retire(128+sig,sig); return 1;
		}
		if (current->sigdepth==4) continue;
		if (current->sleeping) {
			current->frame.ax=-4;
			current->sleeping=0;
		}
		if (current->retrying) {
			long op=current->frame.ax;
			int restart=(a.flags&1) &&
				(op==READ || op==WRITE || op==WAIT || op==WAITX || op==FLOCK);
			if (!restart) {
				current->frame.ip+=2;
				current->frame.ax=-4;
				current->poll_active=0;
			}
			current->retrying=0;
		}
		uint64_t sp=current->frame.sp;
		if (sp<STACK+256 || sp>TOP) { retire(139,11); return 1; }
		sp=(sp-8)&~15ULL;
		if (!accessible(sp,8,1)) { retire(139,11); return 1; }
		*(uint64_t *)sp=a.restorer;
		struct sigctx *c=current->sigctx+current->sigdepth++;
		c->frame=current->frame;
		c->mask=current->sigmask;
		fp_save(c->fp);
		current->sigpending&=~bit;
		current->sigmask|=a.mask;
		if (!(a.flags&2)) current->sigmask|=bit;
		if (a.flags&4) current->sigaction[sig]=(struct sigact){0};
		current->frame.ip=a.handler;
		current->frame.sp=sp;
		current->frame.di=(uint64_t)sig;
		current->frame.flags&=~0x500ULL;
		return 0;
	}
	if (current->sleeping && current->state==RUNNABLE) {
		if (ticks>=current->wake) {
			current->sleeping=0;
			current->frame.ax=0;
		} else {
			current->state=SLEEPING;
			return 1;
		}
	}
	return 0;
}
static int sig_action(int sig,uint64_t in,uint64_t out)
{
	if (sig<=0 || sig>=32 || sig==9 || sig==19) return -22;
	struct sigact next;
	if (in) {
		if (!accessible(in,sizeof(next),0)) return -14;
		__builtin_memcpy(&next,(void *)in,sizeof(next));
		if (next.flags&~7u) return -22;
		if (next.handler>1 && (!accessible(next.handler,1,0)||!accessible(next.restorer,1,0))) return -14;
		next.mask&=~(SIGBIT(9)|SIGBIT(19));
	}
	if (out) {
		if (!accessible(out,sizeof(struct sigact),1)) return -14;
		__builtin_memcpy((void *)out,current->sigaction+sig,sizeof(struct sigact));
	}
	if (in) current->sigaction[sig]=next;
	return 0;
}
static int sig_mask(int how,uint64_t in,uint64_t out)
{
	if (how>2) return -22;
	uint32_t next=0;
	if (in) { if (!accessible(in,4,0)) return -14; __builtin_memcpy(&next,(void *)in,4); }
	if (out) { if (!accessible(out,4,1)) return -14; __builtin_memcpy((void *)out,&current->sigmask,4); }
	if (in) {
		if (how==0) current->sigmask|=next;
		else if (how==1) current->sigmask&=~next;
		else current->sigmask=next;
		current->sigmask&=~(SIGBIT(9)|SIGBIT(19));
	}
	return 0;
}
static int sig_return(void)
{
	if (!current->sigdepth) return -22;
	struct sigctx *c=current->sigctx+--current->sigdepth;
	uint64_t ax=c->frame.ax;
	current->frame=c->frame;
	current->sigmask=c->mask;
	restore_fp(c->fp);
	return (long)ax;
}
static int sig_send(int pid,int sig)
{
	if (sig<0 || sig>=32) return -22;
	int found=0;
	for (int i=0;i<TASKS;i++) {
		struct task *p=tasks+i;
		if (p->state==UNUSED || p->state==DEAD) continue;
		if (pid>0 && p->pid!=pid) continue;
		if (!pid && p!=current) continue;
		if (pid==-1 && p==current) continue;
		if (pid<-1) continue;
		found=1;
		sig_queue(p,sig);
	}
	return found ? 0 : -3;
}
static long at_operation(uint64_t ptr)
{
	if (!accessible(ptr,sizeof(struct mxat64),0)) return -14;
	struct mxat64 a; __builtin_memcpy(&a,(void *)ptr,sizeof(a));
	if (a.reserved) return -22;
	unsigned allowed=0; int second=0;
	switch (a.op) {
	case STAT: case STATX: case CHMOD: case UTIMENS: allowed=MX_AT_NOFOLLOW; break;
	case CHOWN: allowed=MX_AT_NOFOLLOW|MX_AT_EMPTY; break;
	case LSTATX: allowed=0; break;
	case ACCESSX: allowed=MX_AT_NOFOLLOW|MX_AT_EACCESS; break;
	case OPENMODE: allowed=MX_AT_NOFOLLOW|MX_AT_DIRECTORY; break;
	case LINK: allowed=MX_AT_FOLLOW; second=1; break;
	case RENAME: second=1; break;
	case MKDIRMODE: case UNLINK: case RMDIR: case SYMLINK: case READLINK: case CHDIR: break;
	default: return -22;
	}
	if (a.flags&~allowed) return -22;
	if (a.flags&MX_AT_EMPTY) {
		char empty[192]; int rc=user_string(a.path,empty,sizeof(empty));
		if (rc) return rc;
		if (empty[0]) return -22;
		if (a.dirfd<0 || a.dirfd>=16) return -9;
		if (a.b>UINT32_MAX || a.c>UINT32_MAX) return -22;
		if (current->uid) return -1;
		return file_chown_fd(slot_fd(a.dirfd),(uint32_t)a.b,(uint32_t)a.c);
	}
	char path[192],other[192];
	int rc=at_user_path(a.dirfd,a.path,path);
	if (rc) return rc;
	if (second && (rc=at_user_path(a.dirfd2,a.b,other))) return rc;
	switch (a.op) {
	case OPENMODE:
		if (a.b>255 || a.c>07777) return -22;
		return open_path(path,a.b,a.c&~current->umask,a.flags);
	case STAT: {
		if (!accessible(a.b,sizeof(struct stat),1)) return -14;
		if (dev_of(path)>=0) return dev_stat(path,(void *)a.b);
		return !__builtin_strncmp(path,"/dev/pts/",9) ? pty_stat(path,(void *)a.b) : file_stat_path(path,(void *)a.b,!!(a.flags&MX_AT_NOFOLLOW));
	}
	case STATX: case LSTATX: {
		if (!accessible(a.b,sizeof(struct mxstatx),1) ||
		    (a.c && !accessible(a.c,3*sizeof(struct mxtime),1))) return -14;
		int nofollow=a.op==LSTATX || !!(a.flags&MX_AT_NOFOLLOW);
		if (dev_of(path)>=0) {
			__builtin_memset((void *)a.b,0,sizeof(struct mxstatx));
			rc=dev_statx(path,(void *)a.b);
			if (!rc && a.c) __builtin_memset((void *)a.c,0,3*sizeof(struct mxtime));
			return rc;
		}
		if (!__builtin_strncmp(path,"/dev/pts/",9)) {
			__builtin_memset((void *)a.b,0,sizeof(struct mxstatx));
			rc=pty_statx(path,(void *)a.b);
			if (!rc && a.c) __builtin_memset((void *)a.c,0,3*sizeof(struct mxtime));
			return rc;
		}
		return file_statx_path(path,(void *)a.b,(struct mxtime *)a.c,nofollow);
	}
	case UTIMENS: {
		struct mxtime times[2];
		if (a.b && !accessible(a.b,sizeof(times),0)) return -14;
		if (a.b) __builtin_memcpy(times,(void *)a.b,sizeof(times));
		return file_utimens_path(path,a.b?times:0,!!(a.flags&MX_AT_NOFOLLOW));
	}
	case CHOWN:
		if (a.b>UINT32_MAX || a.c>UINT32_MAX) return -22;
		if (current->uid) return -1;
		return file_chown_path(path,(uint32_t)a.b,(uint32_t)a.c,!!(a.flags&MX_AT_NOFOLLOW));
	case CHMOD: {
		if (a.b>07777) return -22;
		long fd=file_open_meta(path,a.flags&MX_AT_NOFOLLOW);
		if (fd<0) return fd;
		rc=file_chmod(fd,a.b); file_close(fd); return rc;
	}
	case ACCESSX:
		if (a.b>7) return -22;
		{
			int slot=pty_slot(path);
			if (slot>=0) return pty_access(slot,a.b,
				(a.flags&MX_AT_EACCESS)?current->uid:current->ruid,
				(a.flags&MX_AT_EACCESS)?current->gid:current->rgid);
		}
		if (dev_of(path)>=0) {
			struct stat st;
			if (dev_stat(path,&st)<0) return -2;
			unsigned need=0;
			if (a.b&1) need|=1;
			if (a.b&2) need|=2;
			if (a.b&4) need|=4;
			return file_mode_access(st.mode,0,0,need,
				(a.flags&MX_AT_EACCESS)?current->uid:current->ruid,
				(a.flags&MX_AT_EACCESS)?current->gid:current->rgid)?0:-1;
		}
		return file_access_path(path,a.b,!!(a.flags&MX_AT_NOFOLLOW),
			(a.flags&MX_AT_EACCESS)?current->uid:current->ruid,
			(a.flags&MX_AT_EACCESS)?current->gid:current->rgid);
	case MKDIRMODE:
		if (a.b>07777) return -22;
		return file_mkdir(path,a.b&~current->umask);
	case UNLINK: return file_unlink(path);
	case RMDIR: return file_rmdir(path);
	case RENAME: return file_rename(path,other);
	case LINK: return (a.flags&MX_AT_FOLLOW) ? file_link_follow(path,other) : file_link(path,other);
	case SYMLINK: {
		char target[192];
		rc=user_string(a.b,target,sizeof(target));
		return rc ? rc : file_symlink(target,path);
	}
	case READLINK:
		if (!a.c || a.c>0x7fffffff || !accessible(a.b,a.c,1)) return -14;
		return file_readlink(path,(char *)a.b,a.c);
	case CHDIR: {
		int fd=open_path(path,0,0,MX_AT_DIRECTORY);
		if (fd<0) return fd;
		int handle=slot_fd(fd);
		rc=handle<0 ? -9 : file_fdpath(handle,other,sizeof(other));
		if (!rc) set_cwd(other);
		close_fd(fd); return rc;
	}
	default: return -38;
	}
}
/* Unified console input for fd 0: PS/2 keyboard and serial UART bytes
 * are drained into one ring by con_poll(), which runs from stdin reads
 * and from every timer tick. That lets console_break() notice Ctrl-C
 * while a foreground job runs -- the AMD64 counterpart of the i686
 * scheduler's takebreak()/canceljob() in proc.c. */
static unsigned char conq[512];
static unsigned csr, csw;
static void con_push(unsigned char c)
{
	if (csw - csr < sizeof(conq))
		conq[csw++ % sizeof(conq)] = c;
}
static void con_poll(void)
{
	int kb;
	while ((kb = kbd_get()) >= 0)
		con_push((unsigned char)kb);
	static int last_cr;
	for (int i = 0; i < 64 && csw - csr < sizeof(conq); i++) {
		unsigned char st, byte;
		asm volatile("inb %w1,%0" : "=a"(st) : "Nd"(0x3fd));
		if (!(st & 1))
			break;
		asm volatile("inb %w1,%0" : "=a"(byte) : "Nd"(0x3f8));
		if (byte == '\r') {
			last_cr = 1;
			con_push('\n');
		} else if (byte == '\n' && last_cr) {
			last_cr = 0;
			continue;
		} else {
			last_cr = 0;
			con_push(byte);
		}
	}
}
static int task_live(struct task *p)
{
	return p->state != UNUSED && p->state != DEAD;
}
static void terminate_task(struct task *p, int status)
{
	p->forced_exit = status;
	p->state = RUNNABLE;
}
static int canceljob(struct task *leader, int closing)
{
	if (!closing && !leader->jobactive)
		return 0;
	int id = leader->pid, rc = closing ? 143 : 130;
	if (!closing)
		leader->cancelled = 1;
	for (int i = 0; i < TASKS; i++) {
		struct task *p = tasks + i;
		if (p != leader && p != current && task_live(p) && (int)p->session == id)
			terminate_task(p, rc);
	}
	if (current != leader && task_live(current) && (int)current->session == id)
		terminate_task(current, rc);
	if (closing && task_live(leader))
		terminate_task(leader, rc);
	return 1;
}
static void console_break(void)
{
	for (int i = 0; i < TASKS; i++) {
		struct task *leader = tasks + i;
		if (!task_live(leader) || !leader->jobactive ||
		    (int)leader->session != leader->pid || leader->parent != 1)
			continue;
		for (unsigned j = csr; j != csw; j++) {
			if (conq[j % sizeof(conq)] != 3)
				continue;
			csr = j + 1;
			canceljob(leader, 0);
			break;
		}
		return;
	}
}
static long dispatch(long nr, long arg, uint64_t buf, uint64_t len)
{
	switch (nr) {
	case OPENMODE: case OPEN: case STAT: case STATX: case LSTATX: case UTIMENS: case CHMOD: case CHOWN: case CHDIR: {
		char path[192]={0};
		int rc=user_path(arg,path);
		if (rc) return rc;
		if (nr==OPEN || nr==OPENMODE) return open_path(path,buf,(nr==OPEN ? 0666 : len)&~current->umask,0);
		if (nr==STAT){
			if (!accessible(buf,sizeof(struct stat),1)) return -14;
			int drc=dev_stat(path,(void *)buf);
			if (drc>=0) return drc;
		}
		if (nr==STATX || nr==LSTATX) {
			if (!accessible(buf,sizeof(struct mxstatx),1) || (len && !accessible(len,3*sizeof(struct mxtime),1))) return -14;
			int dh=dev_of(path);
			if (dh>=0){
				__builtin_memset((void *)buf,0,sizeof(struct mxstatx));
				int pr=dev_statx(path,(void *)buf);
				if (!pr && len) __builtin_memset((void *)len,0,3*sizeof(struct mxtime));
				return pr;
			}
			if (!__builtin_strncmp(path,"/dev/pts/",9)) {
				__builtin_memset((void *)buf,0,sizeof(struct mxstatx));
				int pr=pty_statx(path,(void *)buf);
				if (!pr && len) __builtin_memset((void *)len,0,3*sizeof(struct mxtime));
				return pr;
			}
			return file_statx_path(path,(void *)buf,(struct mxtime *)len,nr==LSTATX);
		}
		if (nr==UTIMENS) {
			struct mxtime times[2];
			if (buf && !accessible(buf,sizeof(times),0)) return -14;
			if (buf) __builtin_memcpy(times,(void *)buf,sizeof(times));
			return file_utimens_path(path,buf?times:0,0);
		}
		if (nr==CHOWN) {
			if (buf>UINT32_MAX || len>UINT32_MAX) return -22;
			if (current->uid) return -1;
			return file_chown_path(path,(uint32_t)buf,(uint32_t)len,0);
		}
		if (nr==STAT && !__builtin_strncmp(path,"/dev/pts/",9)) return pty_stat(path,(void *)buf);
		if (nr==CHMOD && !__builtin_strncmp(path,"/dev/pts/",9)) return pty_slot(path)>=0 ? -95 : -2;
		if (nr==STAT) return file_stat_path(path,(void *)buf,0);
		if (nr==CHMOD) {
			long fd=file_open_meta(path,0);
			if (fd<0) return (int)fd;
			rc=file_chmod(fd,buf); file_close(fd); return rc;
		}
		if (nr==CHDIR) {
			struct stat st;
			rc=file_stat_path(path,&st,0);
			if (!rc && st.type!=DIR) rc=-20;
			if (!rc) rc=file_access_path(path,1,0,current->uid,current->gid);
			if (!rc) set_cwd(path);
			return rc;
		}
		int fd=file_open(path,0);
		if (fd<0) return fd;
		file_close(fd); return rc;
	}
	case GETCWD: {
		size_t size=__builtin_strlen(current->cwd)+1;
		if (size>buf) return -34;
		if (!accessible(arg,size,1)) return -14;
		__builtin_memcpy((void *)arg,current->cwd,size);
		return 0;
	}
	case READDIR: {
		unsigned cap=len ? 61 : 32;
		if (len>1 || !accessible(buf,cap,1)) return -14;
		return file_readdir(slot_fd(arg),(void *)buf,cap);
	}
	case FSTAT:
		if (!accessible(buf,sizeof(struct stat),1)) return -14;
		if (dev_handle(slot_fd(arg))) {
			int hf=slot_fd(arg);
			struct stat st={.type=DEV,.mode=hf==FB_HANDLE?0200:0400,.size=0,.links=1,.ino=hf};
			__builtin_memcpy((void *)buf,&st,sizeof(st));
			return 0;
		}
		if (slot_fd(arg)>=PTY_HANDLE) {
			struct stat st={.type=DEV,.mode=0620,.size=0,.links=1,.ino=1000+(slot_fd(arg)-PTY_HANDLE)/2};
			__builtin_memcpy((void *)buf,&st,sizeof(st));
			return 0;
		}
		return file_stat(slot_fd(arg),(void *)buf);
	case FSTATX: {
		if (!accessible(buf,sizeof(struct mxstatx),1) || (len && !accessible(len,3*sizeof(struct mxtime),1))) return -14;
		int h=slot_fd(arg);
		if (dev_handle(h)) {
			__builtin_memset((void *)buf,0,sizeof(struct mxstatx));
			struct mxstatx x;
			__builtin_memset(&x,0,sizeof(x));
			struct stat st={.type=DEV,.mode=h==FB_HANDLE?0200:0400,.size=0,.links=1,.ino=h};
			__builtin_memcpy(&x.st,&st,sizeof(st));
			x.uid=0;x.gid=0;
			__builtin_memcpy((void *)buf,&x,sizeof(x));
			if (len) __builtin_memset((void *)len,0,3*sizeof(struct mxtime));
			return 0;
		}
		if (h>=PTY_HANDLE) {
			__builtin_memset((void *)buf,0,sizeof(struct mxstatx));
			struct pty *p=ptys+(h-PTY_HANDLE)/2;
			((struct mxstatx *)buf)->st=(struct stat){.type=DEV,.mode=0620,.links=1,.ino=1000+(h-PTY_HANDLE)/2};
			((struct mxstatx *)buf)->uid=p->uid; ((struct mxstatx *)buf)->gid=p->gid;
			if (len) __builtin_memset((void *)len,0,3*sizeof(struct mxtime));
			return 0;
		}
		return file_statx(h,(void *)buf,(struct mxtime *)len);
	}
	case ATOP: return at_operation(arg);
	case FUTIMENS: {
		if (dev_handle(slot_fd(arg))) return -9;
		struct mxtime times[2];
		if (buf && !accessible(buf,sizeof(times),0)) return -14;
		if (buf) __builtin_memcpy(times,(void *)buf,sizeof(times));
		return file_utimens(slot_fd(arg),buf?times:0);
	}
	case DUP: {
		int h=slot_fd(arg),fd=(int)buf;
		if (h<0) return -9;
		if (fd==-1) { for (fd=0;fd<16 && current->fd[fd];fd++) {} }
		if ((unsigned)fd>=16) return buf==(uint64_t)-1 ? -24 : -9;
		if (fd==arg) return fd;
		close_fd(fd); reference(h,1); current->fd[fd]=h+1;
		current->fdstate[fd]=current->fdstate[arg]&~FD_CLOEXEC;
		return fd;
	}
	case MKDIR: case RMDIR: case UNLINK: case RENAME: case LINK: case SYMLINK: case READLINK: {
		char path[192],other[192];
		if (nr==SYMLINK) {
			char target[192];
			int rc=user_string(arg,target,sizeof(target));
			if (rc) return rc;
			if ((rc=user_path(buf,path))) return rc;
			return file_symlink(target,path);
		}
		int rc=user_path(arg,path);
		if (rc) return rc;
		if (nr==MKDIR) return file_mkdir(path,buf&~current->umask);
		if (nr==RMDIR) return file_rmdir(path);
		if (nr==UNLINK) return file_unlink(path);
		if (nr==READLINK) {
			if (!len || !accessible(buf,len,1)) return -14;
			return file_readlink(path,(void *)buf,len);
		}
		rc=user_path((uint64_t)buf,other);
		if (rc) return rc;
		if (nr==RENAME) return file_rename(path,other);
		return file_link(path,other);
	}
	case FTRUNCATE: if (dev_handle(slot_fd(arg))) return -9; return (long)buf<0 ? -22 : file_truncate(slot_fd(arg),buf);
	case FCHMOD: if (dev_handle(slot_fd(arg))) return -9; return file_chmod(slot_fd(arg),buf);
	case DIRREWIND: if (dev_handle(slot_fd(arg))) return -9; return file_readdir_rewind(slot_fd(arg));
	case ISATTY: {
		int h=slot_fd(arg);
		return h>=0 && (h<3 || (h>=PTY_HANDLE && h<DEV_HANDLE));
	}
	case READY: {
		int h=slot_fd(arg);
		if (dev_handle(h)) {
			if (h==KBD_HANDLE) { if (buf==WR) return 0; return kbd_ready(); }
			if (h==MOUSE_HANDLE) { if (buf==WR) return 0; return mouse_ready(); }
			return buf==WR ? 1 : 0;
		}
		if (h>=PTY_HANDLE) {
			struct pty *p=ptys+(h-PTY_HANDLE)/2;
			int master=!(h&1);
			if (buf==WR) return (master?!p->srefs:!p->mrefs) ? 0 : ((master?p->scount:p->mcount)<PTY_SIZE);
			if (master) return p->mcount>0 || !p->srefs;
			return (p->term.lflag&1 ? p->sready : p->scount)>0 || p->eof || !p->mrefs;
		}
		if (h>=PIPE_HANDLE) {
			struct pipe *p=pipes+(h-PIPE_HANDLE)/2;
			if (buf==WR) return !p->readers ? 0 : p->count<PIPE_SIZE;
			return p->count>0 || !p->writers;
		}
		if (h<0) return -9;
		if (buf==RD && h==0) {
			con_poll();
			return csr!=csw;
		}
		return 1;
	}
	case POLL: {
		int64_t timeout=(int64_t)len;
		if (buf>16 || timeout<-1 || timeout>0x7fffffff) return -22;
		if (buf && !accessible(arg,buf*8,1)) return -14;
		struct mxpollfd *pf=(void *)arg;
		int ready=0;
		for (uint64_t i=0;i<buf;i++) {
			pf[i].revents=0;
			int fd=pf[i].fd,h=slot_fd(fd);
			if (fd<0) continue;
			if (h<0) { pf[i].revents=32; ready++; continue; }
			int ev=pf[i].events;
			if (dev_handle(h)) {
				if (h==FB_HANDLE) { if ((ev&4)&&1) pf[i].revents|=4; }
				else if ((ev&1)&&(h==KBD_HANDLE?kbd_ready():mouse_ready())) pf[i].revents|=1;
			} else if (h>=PTY_HANDLE) {
				struct pty *p=ptys+(h-PTY_HANDLE)/2;
				int master=!(h&1);
				int canrd=master ? p->mcount>0 || !p->srefs : (p->term.lflag&1 ? p->sready : p->scount)>0 || p->eof || !p->mrefs;
				int canwr=master ? p->srefs && p->scount<PTY_SIZE : p->mrefs && p->mcount<PTY_SIZE;
				if ((ev&1)&&canrd) pf[i].revents|=1;
				if ((ev&4)&&canwr) pf[i].revents|=4;
				if (!master && !p->mrefs) pf[i].revents|=16;
				else if (master && !p->srefs) pf[i].revents|=16;
			} else if (h>=PIPE_HANDLE) {
				struct pipe *p=pipes+(h-PIPE_HANDLE)/2;
				if (h&1) {
					if (!p->readers) pf[i].revents|=8;
					else if ((ev&4) && p->count<PIPE_SIZE) pf[i].revents|=4;
				} else {
					if (p->count && (ev&1)) pf[i].revents|=1;
					if (!p->writers) pf[i].revents|=16;
				}
			} else if (h<3) {
				if (ev&4) pf[i].revents|=4;
				if ((ev&1) && h==0) {
					con_poll();
					if (csr!=csw) pf[i].revents|=1;
				} else if (ev&1) pf[i].revents|=1;
			} else {
				if (ev&5) pf[i].revents|=ev&5;
			}
			if (pf[i].revents) ready++;
		}
		if (ready || !timeout) { current->poll_active=0; return ready; }
		if (!current->poll_active) {
			current->poll_active=1; current->poll_timed=timeout>0;
			current->poll_at=ticks+(timeout+9)/10;
		}
		if (current->poll_timed && (int32_t)(ticks-current->poll_at)>=0) {
			current->poll_active=0; return 0;
		}
		return RETRY_IO;
	}
	case PTYOPEN: {
		if (!accessible(arg,8,1)) return -14;
		if (buf && (len<11 || !accessible(buf,11,1))) return -22;
		int slot=-1;
		for (int i=0;i<NPTY;i++) if (!ptys[i].used) { slot=i; break; }
		if (slot<0) return -24;
		int a=-1,b=-1;
		for (int i=0;i<16;i++) if (!current->fd[i]) { if (a<0) a=i; else { b=i; break; } }
		if (b<0) return -24;
		struct pty *p=ptys+slot;
		__builtin_memset(p,0,sizeof(*p));
		p->used=1; p->mrefs=p->srefs=1; p->uid=current->uid; p->gid=current->gid;
		p->term.iflag=p->term.oflag=p->term.cflag=p->term.lflag=0;
		static const unsigned char cc[8]={3,28,8,21,4,1,0,26};
		__builtin_memcpy(p->term.cc,cc,sizeof(cc));
		p->term.ispeed=p->term.ospeed=115200;
		p->win.rows=25; p->win.cols=80;
		current->fd[a]=PTY_HANDLE+slot*2+1; current->fdstate[a]=RW;
		current->fd[b]=PTY_HANDLE+slot*2+2; current->fdstate[b]=RW;
		((int *)arg)[0]=a; ((int *)arg)[1]=b;
		if (buf) {
			char *name=(void *)buf;
			name[0]='/';name[1]='d';name[2]='e';name[3]='v';name[4]='/';name[5]='p';name[6]='t';name[7]='s';name[8]='/';name[9]='0'+slot;name[10]=0;
		}
		return 0;
	}
	case TTYNAME: {
		int h=slot_fd(arg);
		if (h<0) return -9;
		if (dev_handle(h)) return -25;
		if (h<3) {
			if (!buf || len<10 || !accessible(buf,10,1)) return -34;
			__builtin_memcpy((void *)buf,"/dev/cons",10);
			return 0;
		}
		if (h<PTY_HANDLE || !(h&1)) return -25;
		if (!buf || len<11 || !accessible(buf,11,1)) return -34;
		char *name=(void *)buf;
		int slot=(h-PTY_HANDLE)/2;
		name[0]='/';name[1]='d';name[2]='e';name[3]='v';name[4]='/';name[5]='p';name[6]='t';name[7]='s';name[8]='/';name[9]='0'+slot;name[10]=0;
		return 0;
	}
	case PTYWIN: {
		int h=slot_fd(arg);
		if (dev_handle(h)) return -25;
		if (h<PTY_HANDLE) {
			if (h<3) return buf==3 ? 0 : (buf==4 ? 0 : -25);
			return -25;
		}
		struct pty *p=ptys+(h-PTY_HANDLE)/2;
		if (len==3) return p->mcount && !(h&1) ? RETRY_IO : 0;
		if (len==4) {
			if (buf>2) return -22;
			if (buf!=1) p->scount=p->sready=p->eof=0;
			if (buf!=0) p->mcount=0;
			return 0;
		}
		if (len==2) return 0;
		if (len>1) return -22;
		if (!accessible(buf,sizeof(struct mxwinsize),!len)) return -14;
		if (len) p->win=*(struct mxwinsize *)buf;
		else *(struct mxwinsize *)buf=p->win;
		return 0;
	}
	case FCTL: {
		int fd=(int)arg;
		if (slot_fd(fd)<0) return -9;
		if (buf==1) return !!(current->fdstate[fd]&FD_CLOEXEC);
		if (buf==2) { if (len&~1) return -22; current->fdstate[fd]=(current->fdstate[fd]&~FD_CLOEXEC)|(len?FD_CLOEXEC:0); return 0; }
		int handle=slot_fd(fd);
		if (buf==3 && handle>=3 && handle<PIPE_HANDLE) return file_flags(handle,0,0);
		if (buf==3) return (current->fdstate[fd]&3)|((current->fdstate[fd]&FD_APPEND)?APPEND:0)|((current->fdstate[fd]&FD_NONBLOCK)?NONBLOCK:0);
		if (buf==4) {
			if (len&~(3u|APPEND|NONBLOCK)) return -22;
			if (handle>=3 && handle<PIPE_HANDLE) { file_flags(handle,len,1); return 0; }
			if (len&APPEND) current->fdstate[fd]|=FD_APPEND; else current->fdstate[fd]&=~FD_APPEND;
			if (len&NONBLOCK) current->fdstate[fd]|=FD_NONBLOCK; else current->fdstate[fd]&=~FD_NONBLOCK;
			return 0;
		}
		if (buf==6 || buf==7) {
			if (len>=16) return -22;
			unsigned n=len;
			while (n<16 && current->fd[n]) n++;
			if (n==16) return -24;
			int handle=slot_fd(fd);
			reference(handle,1);
			current->fd[n]=current->fd[fd];
			current->fdstate[n]=(current->fdstate[fd]&~FD_CLOEXEC)|(buf==7?FD_CLOEXEC:0);
			return n;
		}
		if (buf==0 || buf==5) {
			if (len>=16) return -22;
			int n=(int)len;
			if (n<0) for (n=0;n<16 && current->fd[n];n++) {}
			if (n>=16) return -24;
			if (n!=(int)arg) { close_fd(n); reference(slot_fd(arg),1); current->fd[n]=current->fd[arg]; }
			current->fdstate[n]=(current->fdstate[fd]&~(FD_CLOEXEC|FD_NONBLOCK))|((current->fdstate[fd]&FD_APPEND));
			if (buf==5) current->fdstate[n]|=FD_CLOEXEC;
			return n;
		}
		return -22;
	}
	case GETFL: {
		int fd=(int)arg;
		if (slot_fd(fd)<0) return -9;
		return (current->fdstate[fd]&3)|((current->fdstate[fd]&FD_APPEND)?APPEND:0)|((current->fdstate[fd]&FD_NONBLOCK)?NONBLOCK:0);
	}
	case FLOCK: return file_lock(slot_fd(arg),buf);
	case UMASK: {
		uint32_t old=current->umask;
		current->umask=arg&0777;
		return old;
	}
	case GETCRED:
		switch (arg) {
		case 0: return current->uid;
		case 1: return current->gid;
		case 2: return current->ruid;
		case 3: return current->rgid;
		case 4: return current->suid;
		case 5: return current->sgid;
		default: return -22;
		}
	case SETCRED:
		if ((arg!=0 && arg!=1) || buf>65535) return -22;
		if (!arg) {
			uint32_t id=(uint32_t)buf;
			if (!current->uid) current->ruid=current->uid=current->suid=id;
			else if (id==current->ruid || id==current->suid) current->uid=id;
			else return -1;
		} else {
			uint32_t id=(uint32_t)buf;
			if (!current->uid) current->rgid=current->gid=current->sgid=id;
			else if (id==current->rgid || id==current->sgid) current->gid=id;
			else return -1;
		}
		return 0;
	case SETEID:
		if ((arg!=0 && arg!=1) || buf>65535) return -22;
		if (!arg) {
			uint32_t id=(uint32_t)buf;
			if (!current->uid || id==current->ruid || id==current->suid) current->uid=id;
			else return -1;
		} else {
			uint32_t id=(uint32_t)buf;
			if (!current->uid || id==current->rgid || id==current->sgid) current->gid=id;
			else return -1;
		}
		return 0;
	case GETGROUPS: case SETGROUPS: return -38;
	case GETPRIO: return 20+current->nice;
	case SETPRIO: return 0;
	case CPUTIME: {
		if (!accessible(arg,sizeof(struct mxcputime),1)) return -14;
		struct mxcputime t={(uint)current->cpu_ticks,(uint)(current->cpu_ticks>>32),0,0};
		__builtin_memcpy((void *)arg,&t,sizeof(t));
		return 0;
	}
	case GETENTROPY: {
		if (len && !accessible(buf,len,1)) return -14;
		static uint64_t state;
		if (!state) state=0x9e3779b97f4a7c15ULL ^ ticks ^ ((uint64_t)current->pid<<32);
		for (uint64_t i=0;i<len;i++) {
			state^=state<<13; state^=state>>7; state^=state<<17;
			((uint8_t *)buf)[i]=(uint8_t)state;
		}
		return (int)len;
	}
	case HOSTNAME: {
		static char host[65]="minixel";
		if (len>1) return -22;
		if (len) {
			if (!arg || arg>64 || !accessible(buf,arg,0)) return -14;
			for (uint64_t i=0;i<(uint64_t)arg;i++) if (((uint8_t *)buf)[i]<33 || ((uint8_t *)buf)[i]>126) return -22;
			__builtin_memcpy(host,(void *)buf,arg); host[arg]=0;
			return 0;
		}
		size_t n=__builtin_strlen(host)+1;
		if (buf<n) return -36;
		if (!accessible(arg,n,1)) return -14;
		__builtin_memcpy((void *)arg,host,n);
		return 0;
	}
	case JOBCTL: {
		if (arg==0) {
			if (buf>1 || (buf==1 && current->parent!=1)) return -1;
			current->session=current->pid; return 0;
		}
		if (arg==1) { current->jobactive=1; current->cancelled=0; return 0; }
		if (arg==2) { int rc=current->cancelled; current->jobactive=current->cancelled=0; return rc; }
		if (arg==3 || arg==4) {
			int pid=(int)buf;
			for (int i=0;i<TASKS;i++) {
				struct task *p=tasks+i;
				if (task_live(p) && p->parent==current->pid && p->pid==pid)
					return canceljob(p,arg==4);
			}
			return -1;
		}
		return -22;
	}
	case ACCESSX: {
		char path[192];
		if (len || buf>7) return -22;
		int rc=user_path(arg,path);
		if (rc) return rc;
		int slot=pty_slot(path);
		if (slot>=0) {
			return pty_access(slot,buf,current->ruid,current->rgid);
		}
		return file_access(path,buf);
	}
	case PIPE: return pipe_open(arg);
	case LSEEK: if (dev_handle(slot_fd(arg))) return -9; return file_seek(slot_fd(arg),(long)buf,len);
	case CLOSE: return close_fd(arg);
	case READ: {
		if (len && !accessible(buf,len,1)) return -14;
		int rh=slot_fd(arg);
		if (dev_handle(rh)) {
			if (rh==KBD_HANDLE) {
				if (!len) return 0;
				int done=0;
				while (done<(int)len) {
					int c=kbd_get();
					if (c<0) break;
					((uchar *)buf)[done++]=(uchar)c;
				}
				return done;
			}
			if (rh==MOUSE_HANDLE) return mouseread((char *)buf,len);
			return -9;
		}
		if (rh>=PTY_HANDLE) {
			long r=pty_io(rh,(void *)buf,len,0);
			if (r==RETRY_IO && (current->fdstate[arg]&FD_NONBLOCK)) return -11;
			return r;
		}
		if (rh>=PIPE_HANDLE) return pipe_io(rh,(void *)buf,len,0);
		if (slot_fd(arg)==0) {
			if (!len) return 0;
			con_poll();
			if (csr==csw) return RETRY_IO;
			*(unsigned char *)buf=conq[csr++%sizeof(conq)];
			return 1;
		}
		return file_read(slot_fd(arg),(void *)buf,len);
	}
	case WRITE: {
		int wh=slot_fd(arg);
		if (dev_handle(wh)) {
			if (wh!=FB_HANDLE) return -9;
			return fb_device_write((void *)buf,len);
		}
		if (wh>=PTY_HANDLE) {
			if (len && !accessible(buf,len,0)) return -14;
			long r=pty_io(wh,(void *)buf,len,1);
			if (r==RETRY_IO && (current->fdstate[arg]&FD_NONBLOCK)) return -11;
			return r;
		}
		if (wh>=PIPE_HANDLE) {
			if (len && !accessible(buf,len,0)) return -14;
			return pipe_io(wh,(void *)buf,len,1);
		}
		if (slot_fd(arg)>=3) {
			if (len && !accessible(buf,len,0)) return -14;
			return file_write(slot_fd(arg),(void *)buf,len);
		}
		if (slot_fd(arg) != 1 && slot_fd(arg) != 2) return -9;
		if (!len) return 0;
		if (!accessible(buf,len,0)) return -14;
		for (size_t i = 0; i < len; i++) serial_byte(((char *)buf)[i]);
		return len;
	}
	case 0x100: { /* AMD64 ABI v1: native timespec, realtime or monotonic. */
		if (!accessible(buf,16,1)) return -14;
		if (arg!=1 && arg!=4) return -22;
		if (arg==1 && !epoch_valid) return -5;
		int64_t ts[2]={(arg==1 ? epoch : 0)+ticks/100,(ticks%100)*10000000};
		__builtin_memcpy((void *)buf,ts,sizeof(ts));
		return 0;
	}
	case SLEEP:
		if ((uint64_t)arg>0x7fffffff || buf) return -22;
		current->sleeping=arg>0;
		if (arg) { current->wake=ticks+arg; current->state=SLEEPING; }
		return 0;
	case KILL: return sig_send((int)arg,buf ? (int)buf : 15);
	case SIGSEND: return sig_send((int)arg,(int)buf);
	case SIGACTION: return sig_action((int)arg,buf,len);
	case SIGACTIONX: return sig_action((int)arg,buf,len);
	case SIGMASK: return sig_mask((int)arg,buf,len);
	case SIGPENDING:
		if (!accessible(arg,4,1)) return -14;
		__builtin_memcpy((void *)arg,&current->sigpending,4);
		return 0;
	case SIGRETURN: return sig_return();
	case ALARM:
		{
			uint32_t old=current->alarm_active ? current->alarm_at : 0;
			current->alarm_active=arg>0;
			current->alarm_at=ticks+(uint32_t)arg;
			return old>ticks ? (old-ticks)/100 : 0;
		}
	case GETPID: return current->pid;
	case GETPPID: return current->parent;
	case GETPGID: return arg>0 && arg!=current->pid ? -3 : current->pid;
	case GETSID: return arg>0 && arg!=current->pid ? -3 : current->pid;
	case SETPGID: return 0;
	case SETSID: return current->pid;
	case TTYGET: {
		int th=slot_fd(arg);
		if (th<0 || !accessible(buf,sizeof(struct mxtermios),1)) return -14;
		if (dev_handle(th)) return -25;
		if (th>=PTY_HANDLE) {
			__builtin_memcpy((void *)buf,&ptys[(th-PTY_HANDLE)/2].term,sizeof(struct mxtermios));
			return 0;
		}
		if (th>2) return -25;
		__builtin_memset((void *)buf,0,sizeof(struct mxtermios));
		((struct mxtermios *)buf)->iflag=MX_ICRNL;
		((struct mxtermios *)buf)->oflag=MX_OPOST|MX_ONLCR;
		return 0;
	}
	case TTYSET: {
		int th=slot_fd(arg);
		if (th<0 || (buf && !accessible(buf,sizeof(struct mxtermios),0))) return -14;
		if (dev_handle(th)) return -25;
		if (th>=PTY_HANDLE) {
			if (buf) {
				struct mxtermios t;
				__builtin_memcpy(&t,(void *)buf,sizeof(t));
				if ((t.iflag&~7u)||(t.oflag&~3u)||t.cflag||(t.lflag&~63u)||t.ispeed!=115200||t.ospeed!=115200) return -22;
				struct pty *p=ptys+(th-PTY_HANDLE)/2;
				if (len==2 || ((p->term.lflag^t.lflag)&1)) {
					p->scount=p->sready=p->eof=0;
					p->mcount=0;
				}
				p->term=t;
			}
			return 0;
		}
		if (th>2) return -25;
		return 0;
	}
	case TTYGETPGRP: return current->pid;
	case TTYSETPGRP: return 0;
	case MONOTICKS: return ticks;
	case SBRK: return grow(arg);
	default: return -38;
	}
}
static void fp_save(unsigned char *p)
{
	if (xsave) asm volatile("xsave64 (%0)" ::"r"(p),"a"(3),"d"(0):"memory");
	else asm volatile("fxsave64 (%0)" ::"r"(p):"memory");
}
static void activate(struct task *p)
{
	current=p;
	pdpt[1]=(uintptr_t)p->pages|7;
	stack_directory[(STACK>>21)&511]=(uintptr_t)p->stack_pt|7;
	uint64_t cr;
	asm volatile("mov %%cr3,%0; mov %0,%%cr3":"=r"(cr)::"memory");
	msr(0xc0000100,p->tls);
}
static void clear_pages(struct task *p)
{
	for (unsigned d=0;d<=512;d++) {
		if (d<512 && !p->pages[d]) continue;
		uint64_t *table=d==512 ? p->stack_pt : (void *)(p->pages[d]&FRAME_MASK);
		for (unsigned i=0;i<512;i++) if (table[i]) {
			free_page(table[i]&FRAME_MASK); table[i]=0;
		}
		if (d<512) { free_page((uintptr_t)table); p->pages[d]=0; }
	}
}
static int fork_task(void)
{
	struct task *p=tasks;
	while (p<tasks+TASKS && p->state!=UNUSED) p++;
	if (p==tasks+TASKS || next_pid==0x7fffffff) return -11;
	for (unsigned d=0;d<=512;d++) {
		if (d<512 && !current->pages[d]) continue;
		uint64_t base=d==512 ? STACK&~0x1fffffULL : BASE+((uint64_t)d<<21);
		uint64_t *table=d==512 ? current->stack_pt : (void *)(current->pages[d]&FRAME_MASK);
		for (size_t i=0;i<512;i++) if (table[i]) {
			uint64_t va=base+i*PAGE,*dest=slot(p,va,1);
			uint64_t frame=dest ? alloc_page() : 0;
			if (!frame) { clear_pages(p); return -12; }
			uint64_t *dst=physical_window(frame,0),*src=(void *)va;
			for (size_t j=0;j<PAGE/8;j++) dst[j]=src[j];
			*dest=frame|(table[i]&~FRAME_MASK);
		}
	}
	for (size_t i=0;i<sizeof(p->fp);i++) p->fp[i]=0;
	fp_save(p->fp);
	p->frame=current->frame; p->frame.ax=0;
	p->sigpending=0; p->sigmask=current->sigmask; p->sigdepth=0;
	for (unsigned i=1;i<32;i++){p->sigaction[i]=current->sigaction[i];}
	/* A reaped task slot is reused; discard all per-lifetime scheduler state. */
	p->wake=p->cpu_ticks=p->poll_at=0;
	p->waiting=p->status=p->waitstatus=0;
	p->retrying=0;
	p->alarm_at=0; p->alarm_active=0;
	p->poll_active=p->poll_timed=0;
	p->sleeping=0;
	p->heap=heap_start; p->end=brk; p->tls=current->tls;
	__builtin_memcpy(p->cwd,current->cwd,sizeof(p->cwd));
	__builtin_memcpy(p->cmdline,current->cmdline,sizeof(p->cmdline));
	p->pid=next_pid++; p->parent=current->pid;
	for (int i=0;i<16;i++) {
		p->fd[i]=current->fd[i];
		p->fdstate[i]=current->fdstate[i];
		reference(slot_fd(i),1);
	}
	p->uid=current->uid; p->gid=current->gid; p->ruid=current->ruid; p->rgid=current->rgid;
	p->suid=current->suid; p->sgid=current->sgid; p->umask=current->umask; p->nice=current->nice;
	p->session=current->session; p->jobactive=0; p->cancelled=0; p->forced_exit=0;
	p->state=RUNNABLE;
	return p->pid;
}
static struct context *schedule(void)
{
	again:
	for (unsigned i=1;i<=TASKS;i++) {
		struct task *p=tasks+(current-tasks+i)%TASKS;
		if (p->state!=RUNNABLE) continue;
		if (p!=current) {
			if (current->state!=DEAD && current->state!=UNUSED) fp_save(current->fp);
			activate(p);
			if (xsave) asm volatile("xrstor64 (%0)"::"r"(p->fp),"a"(3),"d"(0):"memory");
			else asm volatile("fxrstor64 (%0)"::"r"(p->fp):"memory");
		}
		if (p->forced_exit) { retire(p->forced_exit,0); goto again; }
		if (sig_deliver()) goto again;
		return &p->frame;
	}
	for (int i=0;i<TASKS;i++) if ((tasks[i].state==IO_WAIT || tasks[i].state==SLEEPING)) {
		asm volatile("sti; hlt; cli" ::: "memory");
		goto again;
	}
	if (tasks[0].state!=DEAD) fail("scheduler deadlock");
	int status=tasks[0].status;
	tasks[0].state=UNUSED;
	activate(tasks);
	leave_user(status);
}
static void retire(int status,int signal)
{
	for (int i=0;i<16;i++) close_fd(i);
	clear_pages(current);
	current->status=status; current->waitstatus=signal ? signal : (status&255)<<8;
	current->forced_exit=0;
	current->state=current->parent || current==tasks ? DEAD : UNUSED;
	for (int i=0;i<TASKS;i++) {
		struct task *p=tasks+i;
		if (p->state==WAITING && p->pid==current->parent &&
		    (p->waiting==-1 || p->waiting==current->pid)) p->state=RUNNABLE;
		if (p!=tasks && p->parent==current->pid) {
			p->parent=0;
			if (p->state==DEAD) p->state=UNUSED;
		}
	}
}
static struct context *finish(int status,int signal)
{
	retire(status,signal);
	return schedule();
}
static long wait_task(int pid,uint64_t dest,int extended,unsigned options)
{
	if ((pid!=-1 && pid<=0) || (options&~1u)) return -22;
	if (dest && !accessible(dest,sizeof(int),1)) return -14;
	int any=0;
	for (int i=1;i<TASKS;i++) {
		struct task *p=tasks+i;
		if (p->state==UNUSED || p->parent!=current->pid || (pid!=-1 && p->pid!=pid)) continue;
		any=1;
		if (p->state==DEAD) {
			if (dest) *(int *)dest=extended ? p->waitstatus : p->status;
			p->state=UNUSED;
			return p->pid;
		}
	}
	if (!any) return -10;
	if (options&1) return 0;
	current->state=WAITING; current->waiting=pid;
	current->retrying=1;
	current->frame.ip-=2;
	return extended ? WAITX : WAIT;
}
static int replace_image(uint64_t,uint64_t,uint64_t);
void clock_tick(void)
{
	ticks++; timer_ack();
	for (int i=0;i<TASKS;i++) {
		struct task *p=tasks+i;
		if (p->state==IO_WAIT) p->state=RUNNABLE;
		if (p->state==SLEEPING && ticks>=p->wake) { p->state=RUNNABLE; p->sleeping=0; }
		if (p->alarm_active && (int32_t)(ticks-p->alarm_at)>=0) {
			p->alarm_active=0; sig_queue(p,14);
		}
	}
	if (!graphics) {
		con_poll();
		console_break();
	}
}
struct context *handle_context(const struct context *f)
{
	current->frame=*f;
	if (f->irq) { current->cpu_ticks++; clock_tick(); return schedule(); }
	if (f->ax==EXIT) return finish(f->di&255,0);
	long result;
	if (f->ax==FORK) result=fork_task();
	else if (f->ax==EXEC) result=replace_image(f->di,f->si,f->dx);
	else if (f->ax==WAIT || f->ax==WAITX)
		result=wait_task(f->di,f->si,f->ax==WAITX,f->ax==WAITX ? f->dx : 0);
	else result=dispatch(f->ax,f->di,f->si,f->dx);
	if (result==RETRY_IO) {
		current->frame.ip-=2; current->state=IO_WAIT; current->retrying=1;
	} else {
		current->frame.ax=result;
		if (current->state==RUNNABLE) current->retrying=0;
	}
	if (current->state==RUNNABLE && current->forced_exit) return finish(current->forced_exit,0);
	if (current->state==RUNNABLE && sig_deliver()) return schedule();
	return current->state==RUNNABLE ? &current->frame : schedule();
}
struct context *exception(const uint64_t *f)
{
	uint64_t addr;
	asm volatile("mov %%cr2,%0" : "=r"(addr));
	put("exception vector="); hex(f[0]); put(" rip="); hex(f[2]);
	put(" error="); hex(f[1]); put(" cr2="); hex(addr); put(" cs="); hex(f[3]); put(" fl="); hex(f[4]);
	uint64_t c0,c4; asm volatile("mov %%cr0,%0":"=r"(c0)); asm volatile("mov %%cr4,%0":"=r"(c4));
	put(" cr0="); hex(c0); put(" cr4="); hex(c4); put("\n");
	if ((f[3]&3)==3) return finish(current==tasks ? 256+f[0] : 128+11,11);
	fail("kernel exception");
}
static int within(uint64_t off, uint64_t n, size_t size) { return off <= size && n <= size-off; }
#define MAX_ARGS 96
struct arguments { unsigned count[2]; char string[2][MAX_ARGS][128]; };
static struct arguments args;
static int user_string(uint64_t src,char *dst,size_t cap)
{
	for (size_t i=0;i<cap;i++) {
		if (!accessible(src+i,1,0)) return -14;
		if (!(dst[i]=*(const char *)(src+i))) return 0;
	}
	return -7;
}
static int copy_args(uint64_t vec,unsigned k)
{
	args.count[k]=0;
	if (!vec) return 0;
	for (unsigned i=0;i<=MAX_ARGS;i++) {
		if (!accessible(vec,8,0)) return -14;
		uint64_t addr;
		__builtin_memcpy(&addr,(void *)vec,8);
		if (!addr) return 0;
		if (i==MAX_ARGS) return -7;
		int rc=user_string(addr,args.string[k][i],128);
		if (rc) return rc;
		args.count[k]++; vec+=8;
	}
	return -7;
}
static int load(const unsigned char *image,size_t size)
{
	if (size < sizeof(Elf64_Ehdr)) return -8;
	const Elf64_Ehdr *h = (void *)image;
	const unsigned char ident[] = {0x7f,'E','L','F',2,1,1,ELFOSABI_STANDALONE,1};
	for (size_t i = 0; i < sizeof(ident); i++) if (ident[i] != h->e_ident[i]) return -8;
	if (h->e_machine != EM_X86_64 || h->e_type != ET_EXEC || h->e_version != 1 ||
	    h->e_ehsize != sizeof(*h) || h->e_phentsize != sizeof(Elf64_Phdr) ||
	    !within(h->e_phoff,h->e_phnum*sizeof(Elf64_Phdr),size)) return -8;
	const Elf64_Phdr *ph = (void *)(image+h->e_phoff);
	int entry = 0;
	heap_start = BASE;
	uint64_t tls = 0, tlsfile = 0, tlsmem = 0, tlsalign = 1;
	for (size_t i = 0; i < h->e_phnum; i++) {
		Elf64_Phdr p = ph[i];
		if (p.p_type == PT_DYNAMIC || p.p_type == PT_INTERP) return -8;
		if (p.p_type != PT_LOAD && p.p_type != PT_TLS) continue;
		if (!within(p.p_offset,p.p_filesz,size) || p.p_filesz > p.p_memsz ||
		    (p.p_align > 1 && ((p.p_align & (p.p_align-1)) ||
		    ((p.p_offset^p.p_vaddr)&(p.p_align-1))))) return -8;
		if (p.p_type == PT_TLS) {
			if (p.p_align > PAGE || p.p_memsz > PAGE-16) return -8;
			tls = p.p_offset; tlsfile = p.p_filesz; tlsmem = p.p_memsz;
			tlsalign = p.p_align ? p.p_align : 1;
			continue;
		}
		if (!p.p_memsz) continue;
		if (p.p_vaddr < BASE || p.p_vaddr >= HEAP_LIMIT-3*PAGE ||
		    p.p_memsz > HEAP_LIMIT-3*PAGE-p.p_vaddr || (p.p_flags & 3)==3) return -8;
		uint64_t end = p.p_vaddr+p.p_memsz, start = p.p_vaddr&-PAGE;
		for (uint64_t va = start; va < end; va += PAGE)
			if (!new_page(va)) return -12;
		for (uint64_t j = 0; j < p.p_filesz; j++)
			((unsigned char *)p.p_vaddr)[j] = image[p.p_offset+j];
		for (uint64_t va = start; va < end; va += PAGE) {
			uint64_t *pte = slot(current,va,0);
			if (!(p.p_flags&PF_W)) *pte &= ~2ULL;
			if (p.p_flags&PF_X) *pte &= ~noexec;
			flush(va);
		}
		if ((p.p_flags&PF_X) && h->e_entry >= p.p_vaddr && h->e_entry-p.p_vaddr < p.p_filesz) entry = 1;
		if (heap_start < end) heap_start = (end+PAGE-1)&-PAGE;
	}
	if (!entry || !new_page(heap_start)) return -8;
	uint64_t tp = heap_start+((tlsmem+tlsalign-1)&-tlsalign);
	if (tp+8 > heap_start+PAGE) return -8;
	for (size_t j = 0; j < tlsfile; j++) ((char *)heap_start)[j] = image[tls+j];
	*(uint64_t *)tp = tp;
	current->tls=tp;
	msr(0xc0000100,tp);
	brk = heap_start += PAGE;
	for (uint64_t va = STACK; va < TOP; va += PAGE) if (!new_page(va)) return -12;
	/* argc, argv, envp and terminating AT_NULL on a 16-byte aligned stack. */
	uint64_t strings[2][MAX_ARGS],sp=TOP;
	for (unsigned k=0;k<2;k++) for (unsigned i=0;i<args.count[k];i++) {
		const char *p=args.string[k][i];
		size_t n=1;
		while (p[n-1]) n++;
		if (sp-STACK<n) return -7;
		sp-=n; strings[k][i]=sp;
		for (size_t j=0;j<n;j++) ((char *)sp)[j]=p[j];
	}
	size_t bytes=(args.count[0]+args.count[1]+5)*8;
	if (sp-STACK<bytes+15) return -7;
	sp=(sp-bytes)&~15ULL;
	uint64_t *v=(void *)sp;
	*v++=args.count[0];
	for (unsigned k=0;k<2;k++) {
		for (unsigned i=0;i<args.count[k];i++) *v++=strings[k][i];
		*v++=0;
	}
	*v++=0; *v=0;
	size_t used=0;
	for (unsigned i=0;i<args.count[0] && used<sizeof(current->cmdline)-1;i++) {
		if (i) current->cmdline[used++]=' ';
		const char *arg=args.string[0][i];
		while (*arg && used<sizeof(current->cmdline)-1) current->cmdline[used++]=*arg++;
	}
	current->cmdline[used]=0;
	current->frame=(struct context){.ip=h->e_entry,.sp=sp,.cs=35,.ss=27,.flags=0x202};
	return 0;
}
static int execute_image(const void *image,size_t size,const char *name)
{
	set_cwd("/"); current->state=RUNNABLE; current->pid=1; current->parent=0; current->forced_exit=0;
	for (int i=0;i<3;i++) current->fd[i]=i+1;
	args.count[0]=1; args.count[1]=0;
	size_t n=0;
	while ((args.string[0][0][n]=name[n])) n++;
	int rc=load(image,size);
	if (!rc) {
		for (unsigned i=1;i<32;i++) current->sigaction[i]=(struct sigact){0};
		current->sigpending=0; current->sigmask=0; current->sigdepth=0; current->alarm_active=0;
		reset_fp(); rc=enter_user(current->frame.ip,current->frame.sp);
	}
	current->state=UNUSED;
	msr(0xc0000100,0);
	for (int fd=3;fd<16;fd++) file_close(fd);
	clear_pages(current);
	return rc;
}
static unsigned char executable[512*1024] __attribute__((aligned(8)));
static long read_executable(const char *path)
{
	long fd=file_open_exec(path);
	if (fd<0) return fd;
	long size=file_seek(fd,0,2);
	if (!file_executable(fd)) size=-13;
	else if (size<=0 || (size_t)size>sizeof(executable) || file_seek(fd,0,0)<0 ||
	         file_read(fd,executable,size)!=size) size=-8;
	file_close(fd);
	return size;
}
static int execute_disk(const char *path,const char *name)
{
	long size=read_executable(path);
	return size<0 ? size : execute_image(executable,size,name);
}
static int replace_image(uint64_t pathname,uint64_t argv,uint64_t env)
{
	static struct task temp;
	char path[192];
	int rc=user_path(pathname,path);
	if (!rc) rc=copy_args(argv,0);
	if (!rc) rc=copy_args(env,1);
	if (rc) return rc;
	long size=read_executable(path);
	if (size<0) return size;
	struct task *old=current;
	activate(&temp);
	rc=load(executable,size);
	if (!rc) {
		clear_pages(old);
		for (unsigned i=0;i<512;i++) { old->pages[i]=temp.pages[i]; temp.pages[i]=0; }
		for (unsigned i=0;i<512;i++) { old->stack_pt[i]=temp.stack_pt[i]; temp.stack_pt[i]=0; }
		old->heap=temp.heap; old->end=temp.end; old->tls=temp.tls; old->frame=temp.frame;
		__builtin_memcpy(old->cmdline,temp.cmdline,sizeof(old->cmdline));
		for (unsigned i=1;i<32;i++) if (old->sigaction[i].handler>1) old->sigaction[i]=(struct sigact){0};
		old->sigpending=0; old->sigdepth=0; old->alarm_active=0; old->forced_exit=0;
		reset_fp();
	} else clear_pages(&temp);
	activate(old);
	if (!rc) for (int fd=0;fd<16;fd++)
		if (old->fdstate[fd]&FD_CLOEXEC) close_fd(fd);
	return rc;
}
void run_userspace(void)
{
	setup();
	epoch_valid=rtcepoch(&epoch)==0;
	if (!timer_start()) fail("PIT routing unavailable");
	if (kbd_init()==0) mouse_init();
	current->uid=current->ruid=current->suid=0;
	current->gid=current->rgid=current->sgid=0;
	size_t size=(uintptr_t)_binary_init_elf_end-(uintptr_t)_binary_init_elf_start;
	int root=mount_boot_root();
	int rc=execute_disk("/bin/check64","check64");
	if (rc==-2) rc=execute_image(_binary_init_elf_start,size,"init");
	else if (!rc && root==1) put("ELF64 disk check PASS\n");
	if (rc || execute_image(_binary_init_elf_start,size,"fault")!=270) fail("userspace status");
	put("MINIXEL amd64 USER PASS\n");
	if (root) { execute_disk("/bin/init","init"); fail("init exited"); }
}
