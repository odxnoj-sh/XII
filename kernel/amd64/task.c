#include "platform.h"
#include "../k.h"
#undef TOP
#undef BASE
#undef PAGE
#include <elf.h>
#include <cpuid.h>

#define BASE 0x40000000ULL
#define PAGE 4096ULL
#define HEAP_LIMIT (BASE+(1ULL<<30))
#define TOP 0x00007fffffffe000ULL
#define STACK (TOP-510*PAGE)
#define FRAME_MASK 0x000ffffffffff000ULL
#define TABLE(name) static uint64_t name[512] __attribute__((aligned(4096)))
static uint64_t low[1024] __attribute__((aligned(4096)));
struct context {
	uint64_t ax,cx,dx,bx,bp,si,di,r8,r9,r10,r12,r13,r14,r15,irq,r11;
	uint64_t ip,cs,flags,sp,ss;
};
enum { RUNNABLE=RUN, WAITING, IO_WAIT, SLEEPING, SUSPENDED, DEAD, PARKED };
#define SIGBIT(n) (1u<<((n)-1))
#define STOP_SIGNALS (SIGBIT(19)|SIGBIT(20)|SIGBIT(21)|SIGBIT(22))
struct sigact { uint64_t handler, mask, restorer; uint32_t flags; };
struct sigctx { struct context frame; uint32_t mask; unsigned char fp[576] __attribute__((aligned(64))); };
struct task {
	struct task *next;
	uint64_t *pages,*stack_pt;
	unsigned char fp[576] __attribute__((aligned(64)));
	struct context frame;
	uint64_t heap, end, tls, wake,cpu_ticks,child_ticks;
	struct cpu *cpu;
	int pid,parent,pgid,sid,state,resume,status,waitstatus,jobevent,didexec,retrying,fd[NFD];
	int fifo,fifo_ready,tty_active,tty_handle;
	uint32_t tty_count,tty_until;
	uint32_t sigpending,sigmask,heldmask,alarm_at,alarm_every,poll_at;
	int lent,heldby,alarm_active,sigdepth,held,poll_active,poll_timed,sleeping;
	uint32_t uid,gid,ruid,rgid,suid,sgid,umask,root,ngroups,groups[NGROUPS];
	int nice,quantum,session,jobactive,cancelled,forced_exit;
	uint16_t fdstate[NFD];
	struct sigact sigaction[32];
	struct sigctx sigctx[4];
	char cwd[192],cmdline[192],name[32];
};
struct tss {
	uint32_t zero;
	uint64_t rsp[3], reserved1, ist[7], reserved2;
	uint16_t reserved3, iomap;
} __attribute__((packed));
struct cpu {
	union {
		struct {
			struct task *now;
			uint64_t top,user_sp;
			uint32_t apic;
			int idle;
			struct task *last;
			uint64_t gdt[7];
			struct tss tss;
			uint64_t pml4[512] __attribute__((aligned(4096)));
			uint64_t pdpt[512],stack_pdpt[512],stack_directory[512];
			uint8_t fault_stack[8192];
		};
		uint8_t stack[65536];
	};
} __attribute__((aligned(65536)));
_Static_assert(offsetof(struct cpu,top)==8 && offsetof(struct cpu,user_sp)==16 && sizeof(struct cpu)==65536,"entry layout");
static struct task first,*const tasks=&first,idle={.state=DEAD};
#define each(p) (struct task *p=tasks;p;p=p->next)
struct cpu boot_cpu={.last=&first};
static struct cpu *cpus[CPUS]={&boot_cpu};
static unsigned cpu_count=1;
static int waking;
static struct cpu *this_cpu(void)
{
	uint64_t sp;
	asm("mov %%rsp,%0":"=r"(sp));
	return (struct cpu *)(sp&~65535ULL);
}
#define current (this_cpu()->now)
unsigned cpus_online(void) { return cpu_count; }
static uint8_t kernel_lock=1;
static void lock(void)
{
	while (__atomic_test_and_set(&kernel_lock,__ATOMIC_ACQUIRE))
		while (__atomic_load_n(&kernel_lock,__ATOMIC_RELAXED)) asm volatile("pause");
}
static void unlock(void)
{
	struct task *next=tasks;
	for (unsigned i=0;waking && i<cpu_count;i++) {
		if (!cpus[i]->idle) continue;
		while (next && (next->state!=RUNNABLE || next->cpu)) next=next->next;
		if (!next) break;
		next=next->next;
		cpus[i]->idle=0;
		cpu_send(cpus[i]->apic,34);
	}
	waking=0;
	__atomic_clear(&kernel_lock,__ATOMIC_RELEASE);
}
static void ready(struct task *p) { p->state=RUNNABLE; waking=1; }
static int task_live(struct task *p) { return p->state!=UNUSED && p->state!=DEAD; }
static void sig_queue(struct task *,int);
#define heap_start (current->heap)
#define brk (current->end)
static int next_pid=2;
static uint64_t uptime,noexec;
uint64_t kernel_ticks(void) { return uptime; }
int task_pid_at(unsigned i)
{
	struct task *p=tasks;
	while (p && i--) p=p->next;
	return !p ? -1 : task_live(p) ? p->pid : 0;
}
int task_pid(void) { return current->pid; }
int curpid(void) { return current->pid; }
uint64_t task_heaps(void)
{
	uint64_t n=0;
	for each(p) if (task_live(p)) n+=p->end-p->heap;
	return n;
}
static unsigned epoch;
static int epoch_valid;
int task_walltime(uint32_t *seconds)
{
	if (!epoch_valid) return -5;
	*seconds=epoch+(uint32_t)(uptime/100);
	return 0;
}
void task_setclock(uint32_t seconds) { epoch=seconds-(uint32_t)(uptime/100); epoch_valid=1; }
uint32_t task_uid(void) { return current->uid; }
uint32_t task_gid(void) { return current->gid; }
uint32_t task_ruid(void) { return current->ruid; }
uint32_t task_rgid(void) { return current->rgid; }
uint task_root(void) { return current->root; }
int task_member(uint32_t gid)
{
	for (uint i=0;i<current->ngroups;i++) if (current->groups[i]==gid) return 1;
	return 0;
}
int task_root_used(uint ino)
{
	for each(p) if (task_live(p) && p->root==ino) return 1;
	return 0;
}
extern int rtcepoch(unsigned *);
extern char timer_entry[],tick_entry[],kick_entry[],spurious_entry[],ap_start[],ap_flags[],ap_end[];
extern uint64_t ap_stack;
extern uint64_t lines[];
extern uint64_t pml4[],pdpt[], directories[], gdt[], vectors[];
extern char kernel_readonly_end[], syscall_entry[];
extern _Noreturn void resume(struct context *);
struct gate {
	uint16_t lo, cs;
	uint8_t ist, attr;
	uint16_t mid;
	uint32_t hi, zero;
} __attribute__((packed));
static struct gate idt[256];
static void msr(uint32_t reg, uint64_t val)
{
	asm volatile("wrmsr" :: "c"(reg), "a"((uint32_t)val), "d"((uint32_t)(val>>32)));
}
static unsigned char clean_fp[576] __attribute__((aligned(64)));
static int xsave;
static void reset_fp(void)
{
	clean_fp[0] = 0x7f; clean_fp[1] = 3;
	clean_fp[24] = 0x80; clean_fp[25] = 0x1f;
	clean_fp[512] = 3;
	if (xsave)
		asm volatile("xrstor64 %0" :: "m"(clean_fp), "a"(3), "d"(0) : "memory");
	else
		asm volatile("fxrstor64 %0" :: "m"(clean_fp) : "memory");
}

static void cpu_setup(void)
{
	struct cpu *me=this_cpu();
	uintptr_t t = (uintptr_t)&me->tss;
	me->top = me->tss.rsp[0] = (uintptr_t)(me+1);
	me->tss.ist[0] = (uintptr_t)(me->fault_stack+sizeof(me->fault_stack));
	me->tss.iomap = sizeof(me->tss);
	for (int i=0;i<5;i++) me->gdt[i]=gdt[i];
	me->gdt[5] = (sizeof(me->tss)-1) | ((t&0xffffff)<<16) | (0x89ULL<<40) | ((t&0xff000000)<<32);
	me->gdt[6] = t>>32;
	struct { uint16_t limit; uint64_t addr; } __attribute__((packed)) gates = {sizeof(idt)-1,(uintptr_t)idt},
		segments = {sizeof(me->gdt)-1,(uintptr_t)me->gdt};
	asm volatile("lgdt %0; lidt %1; ltr %w2" :: "m"(segments),"m"(gates),"r"(40) : "memory");
	unsigned a,b,c,d;
	asm volatile("rdmsr" : "=a"(a),"=d"(d) : "c"(0xc0000080));
	uint64_t efer=((uint64_t)d<<32)|a|1;
	if (noexec) efer|=1ULL<<11;
	msr(0xc0000080,efer);
	msr(0xc0000081, (8ULL<<32)|(19ULL<<48));
	msr(0xc0000082, (uintptr_t)syscall_entry);
	msr(0xc0000084, 0x47700);
	msr(0xc0000102, (uintptr_t)me);
	uint64_t cr;
	asm volatile("mov %%cr0,%0" : "=r"(cr));
	cr = (cr & ~12ULL) | 2;
	asm volatile("mov %0,%%cr0" :: "r"(cr));
	asm volatile("mov %%cr4,%0" : "=r"(cr));
	if (xsave) cr |= 1u<<18;
	cr |= 0x600;
	if (__get_cpuid_count(7,0,&a,&b,&c,&d)) cr |= (b>>7&1)<<20 | (c>>2&1)<<11;
	asm volatile("mov %0,%%cr4; fninit" :: "r"(cr));
	if (xsave) {
		asm volatile("xsetbv" :: "a"(3),"d"(0),"c"(0));
	}
	framebuffer_cpu();
	for (int i=0;i<512;i++) { me->pml4[i]=pml4[i]; me->pdpt[i]=pdpt[i]; }
	me->pml4[0]=(uintptr_t)me->pdpt|7;
	me->pml4[(STACK>>39)&511]=(uintptr_t)me->stack_pdpt|7;
	me->stack_pdpt[(STACK>>30)&511]=(uintptr_t)me->stack_directory|7;
	asm volatile("mov %0,%%cr3" :: "r"(me->pml4) : "memory");
}
static void gate(unsigned vector,uint64_t addr)
{
	idt[vector] = (struct gate){addr,8,vector==8,0x8e,addr>>16,addr>>32,0};
}
static void setup(void)
{
	for (size_t i = 0; i < 32; i++) gate(i,vectors[i]);
	for (size_t i = 0; i < 20; i++) gate(48+i,lines[i]);
	gate(32,(uintptr_t)timer_entry); gate(33,(uintptr_t)tick_entry);
	gate(34,(uintptr_t)kick_entry); gate(255,(uintptr_t)spurious_entry);
	unsigned a,b,c,d;
	__cpuid(0x80000001,a,b,c,d);
	if (!(d & (1u<<11))) fail("no syscall");
	if (d & (1u<<20)) noexec = 1ULL<<63;
	__cpuid(1,a,b,c,d);
	xsave = !!(c & (1u<<26));
	for (size_t i = 1; i < 1024; i++) {
		uint64_t va = i*PAGE;
		int text = va >= 0x100000 && va < (uintptr_t)kernel_readonly_end;
		low[i] = va | (text ? 1 : 3|noexec);
	}
	directories[0] = (uintptr_t)low|3;
	directories[1] = (uintptr_t)(low+512)|3;
	for (size_t i = 2; i < 2048; i++) directories[i] |= noexec;
	cpu_setup();
}
static struct context *schedule(void);
static volatile int started;
_Noreturn void ap_main(void)
{
	cpu_setup();
	timer_cpu();
	started=1;
	lock();
	struct context *f=schedule();
	unlock();
	resume(f);
}
static void start_cpus(void)
{
	uint32_t id;
	uint64_t page=low_page();
	if (!page) return;
	__builtin_memcpy((void *)page,ap_start,ap_end-ap_start);
	*(uint32_t *)(page+(ap_flags-ap_start))=noexec ? 0x900 : 0x100;
	low[page/PAGE]=page|1;
	asm volatile("invlpg (%0)"::"r"(page):"memory");
	for (unsigned i=0;cpu_count<CPUS && cpu_found(i,&id);i++) {
		if (id==boot_cpu.apic) continue;
		struct cpu *c=alloc_block(sizeof(*c));
		if (!c) break;
		c->now=&idle; c->last=tasks; c->apic=id;
		ap_stack=(uintptr_t)(c+1);
		started=0;
		cpu_start(id,page,&started);
		if (started) cpus[cpu_count++]=c;
	}
	low[page/PAGE]=page|3|noexec;
	asm volatile("invlpg (%0)"::"r"(page):"memory");
}

static void flush(uint64_t va)
{
	asm volatile("invlpg (%0)" :: "r"(va) : "memory");
}
static uint64_t *slot(struct task *p,uint64_t va,int create)
{
	size_t i=(va>>12)&511;
	if (!p->pages) return NULL;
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
static int own_page(uint64_t va)
{
	uint64_t *pte=slot(current,va,0);
	if (!pte || !(*pte&SHARED)) return 0;
	uint64_t old=*pte&FRAME_MASK,frame=copy_page(old);
	if (!frame) return 0;
	if (frame!=old) {
		uint64_t *dst=physical_window(frame,0),*src=(void *)va;
		for (size_t j=0;j<PAGE/8;j++) dst[j]=src[j];
		free_page(old);
	}
	*pte=frame|(*pte&~(FRAME_MASK|SHARED))|2;
	flush(va);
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
		if (va>=STACK && !*pte && !new_page(va)) return 0;
		if (!pte || !(*pte&1) || (write && !(*pte&2) && !own_page(va))) return 0;
	}
	return 1;
}
int task_accessible(uint64_t a,uint64_t n,int write)
{
	return accessible(a,n,write);
}
int task_copy_in(uint64_t addr,void *dst,size_t n)
{
	if (!accessible(addr,n,0)) return -1;
	__builtin_memcpy(dst,(void *)addr,n);
	return 0;
}
static void hexword(struct buf *b,uint64_t v)
{
	char s[]="0x000000000000";
	for (int i=13;i>1;i--,v>>=4) s[i]="0123456789abcdef"[v&15];
	word(b,s);
}
static void maps(struct buf *b,struct task *p)
{
	uint64_t start=0,flags=0,va=BASE;
	while (va<=TOP) {
		if (va==HEAP_LIMIT) va=STACK;
		uint64_t *pte=va<TOP ? slot(p,va,0) : 0,now=pte && (*pte&1) ? (*pte&6)|(*pte&SHARED ? 2 : 0)|(*pte&noexec) : 0;
		if (now!=flags) {
			if (flags) {
				hexword(b,start); word(b," "); hexword(b,va);
				word(b,flags&2 ? " rw" : " r"); word(b,flags&noexec ? " user\n" : "x user\n");
			}
			start=va; flags=now;
		}
		va+=PAGE;
	}
}
int task_info(int pid,int what,char *out,size_t cap)
{
	static const char *const states[]={"unused","runnable","blocked","blocked","sleeping","stopped","zombie","blocked"};
	struct buf buf={out,0,cap-1},*b=&buf;
	struct task *p=tasks;
	while (p && (p->state==UNUSED || p->pid!=pid)) p=p->next;
	if (!pid || !p) return -2;
	if (what<0) return 0;
	if (what<2) {
		uint pages=0;
		for (unsigned d=0;p->pages && d<=512;d++) {
			if (d<512 && !p->pages[d]) continue;
			uint64_t *table=d==512 ? p->stack_pt : (void *)(p->pages[d]&FRAME_MASK);
			for (unsigned i=0;i<512;i++) pages+=!!table[i];
		}
		field(b,"pid",p->pid); field(b,"ppid",p->parent); field(b,"pgid",p->pgid); field(b,"sid",p->sid);
		field(b,"uid",p->uid); field(b,"gid",p->gid); field(b,"ruid",p->ruid); field(b,"rgid",p->rgid);
		field(b,"suid",p->suid); field(b,"sgid",p->sgid);
		word(b,"name "); word(b,p->name); word(b,"\nstate "); word(b,states[p->state]); word(b,"\n");
		field(b,"cpu_ticks",p->cpu_ticks); field(b,"cpu_ticks_hi",p->cpu_ticks>>32);
		field(b,"nice_encoded",p->nice+20); field(b,"mapped_bytes",pages*PAGE);
	} else if (what==2) maps(b,p);
	else if (what==3) {
		for (int i=0;i<NFD;i++) if (p->fd[i]) { num(b,i); field(b," handle",p->fd[i]-1); }
	} else { word(b,p->cmdline); word(b,"\n"); }
	out[b->n]=0;
	return b->n;
}
static long heap_grow(long delta)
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
	if ((unsigned long)fd>=NFD || !current->fd[fd]) return -1;
	return current->fd[fd]-1;
}
#define PIPES (1<<20)
#define NPTY (1<<16)
#define PIPE_HANDLE FILES
#define PTY_HANDLE (PIPE_HANDLE+4*PIPES)
#define CONSOLE_HANDLE (PTY_HANDLE+1)
#define DEV_HANDLE (PTY_HANDLE+2*NPTY)
#define KBD_HANDLE (DEV_HANDLE+0)
#define MOUSE_HANDLE (DEV_HANDLE+1)
#define FB_HANDLE (DEV_HANDLE+2)
#define CONS_HANDLE (DEV_HANDLE+3)
#define NULL_HANDLE (DEV_HANDLE+4)
#define ZERO_HANDLE (DEV_HANDLE+5)
#define STORE_HANDLE (DEV_HANDLE+6)
#define SERIAL_HANDLE (DEV_HANDLE+7)
#define VGA_HANDLE (DEV_HANDLE+8)
#define TTY_HANDLE (DEV_HANDLE+9)
#define RANDOM_HANDLE (DEV_HANDLE+10)
#define URANDOM_HANDLE (DEV_HANDLE+11)
#define AUDIO_HANDLE (DEV_HANDLE+12)
#define MIC_HANDLE (DEV_HANDLE+13)
#define SOCK_HANDLE (DEV_HANDLE+16)
#define FD_NONBLOCK 4
#define FD_CLOEXEC 8
#define FD_APPEND 16
static int pty_slot(const char *);
static int pty_access(int,unsigned,uint32_t,uint32_t);
static int dev_of(const char *);
static int dev_access(int,unsigned,uint32_t,uint32_t);
static int dev_handle(int);
static void reference(int,int);
static int audio_refs,mic_refs,fb_refs;
static int sock_refs[NETSLOTS];
static int sock_handle(int h)
{
	return h>=SOCK_HANDLE;
}
int sockattach(int slot,int flags)
{
	for (int i=0;i<NFD;i++) if (!current->fd[i]) {
		current->fd[i]=SOCK_HANDLE+slot+1;
		current->fdstate[i]=RW|((flags&NONBLOCK)?FD_NONBLOCK:0)|((flags&CLOEXEC)?FD_CLOEXEC:0);
		sock_refs[slot]=1;
		return i;
	}
	return -24;
}
int sockslot(uint fd,int *flags)
{
	int h=slot_fd(fd);
	if (h<0) return -9;
	if (!sock_handle(h)) return -88;
	*flags=(current->fdstate[fd]&FD_NONBLOCK) ? NONBLOCK : 0;
	return h-SOCK_HANDLE;
}
static long sock_io(long fd,char *buf,size_t len,int write)
{
	int flags,slot=sockslot(fd,&flags);
	return sockdata(slot,write,buf,len>65536 ? 65536 : len,flags);
}
void wakeio(void)
{
	for each(p) if (p->state==IO_WAIT) ready(p);
}
#define PIPE_PAGES 16
#define PIPE_SIZE (PIPE_PAGES*PAGE)
#define PTY_SIZE 4096
#define RETRY_IO (-4096L)
#define PIPE_READ 2
#define PIPE_WRITE 1
#define PIPE_OF(h) (pipes+((h)-PIPE_HANDLE)/4)
#define PTY_OF(h) (ptys+((h)-PTY_HANDLE)/2)
static struct pipe {
	unsigned readers,writers,start,count;
	int file;
	uint8_t *page[PIPE_PAGES];
} *pipes;
static int npipes,nptys;
struct ring { unsigned head,count; uint8_t *data; };
static struct pty {
	unsigned used,mrefs,srefs,ready,eof,tail;
	int sid,fg;
	uint32_t uid,gid,mode;
	struct ring out,in;
	struct mxtermios term;
	struct mxwinsize win;
} *ptys;
#define console ptys
static void console_open(void)
{
	if (grow_table(&ptys,&nptys,sizeof(*ptys)) || !(console->in.data=(uint8_t *)alloc_table())) fail("no memory for the console");
	console->used=console->mrefs=console->sid=console->fg=1;
	console->term=(struct mxtermios){.iflag=MX_ICRNL,.lflag=TSIG|TECHO|TCANON,.cc={3,28,8,21,4,1,0,26},.ispeed=115200,.ospeed=115200};
	console->win=(struct mxwinsize){.rows=25,.cols=80};
}
static int tty_of(int h)
{
	if (h>=0 && h<3) return CONSOLE_HANDLE;
	return h>=PTY_HANDLE && h<DEV_HANDLE ? h : -1;
}
static struct pipe *pipe_slot(void)
{
	for (struct pipe *p=pipes;p<pipes+npipes;p++) if (!p->readers && !p->writers) return p;
	int at=npipes;
	return at<PIPES/2 && !grow_table(&pipes,&npipes,sizeof(*pipes)) ? pipes+at : 0;
}
static int fifo_open(int file,unsigned flags)
{
	uint ino=file_fifo(file);
	int mode=(flags&3)==RD ? PIPE_READ : (flags&3)==WR ? PIPE_WRITE : PIPE_READ|PIPE_WRITE;
	struct pipe *p=pipes;
	while (p<pipes+npipes && (!p->file || file_fifo(p->file)!=ino)) p++;
	int found=p<pipes+npipes;
	if (mode==PIPE_WRITE && (flags&NONBLOCK) && (!found || !p->readers)) { file_close(file); return -6; }
	if (found) file_close(file);
	else {
		if (!(p=pipe_slot())) { file_close(file); return -23; }
		p->start=p->count=0; p->file=file;
	}
	int handle=PIPE_HANDLE+(p-pipes)*4+mode;
	reference(handle,1);
	for each(q) if (q->fifo) {
		int other=q->fd[q->fifo-1]-1;
		if (PIPE_OF(other)==p && (other&3)!=mode) q->fifo_ready=1;
	}
	return handle;
}
static long fifo_resume(void)
{
	if (!current->fifo_ready) return RETRY_IO;
	int fd=current->fifo-1;
	current->fifo=0;
	return fd;
}
static long open_path(char *path,unsigned flags,unsigned mode,unsigned options)
{
	if ((flags&3)==3 || (flags&~255u)) return -22;
	int fd=0;
	while (fd<NFD && current->fd[fd]) fd++;
	if (fd==NFD) return -24;
	int slot,handle=file_open_options(path,flags&~(NONBLOCK|CLOEXEC),mode,options);
	unsigned need=(flags&3)==WR?2:(flags&3)==RW?6:4;
	if (handle==-2 && (slot=pty_slot(path))>=0) {
		if (options&MX_AT_DIRECTORY) return -20;
		if (flags&(CREATE|TRUNC|EXCL)) return -22;
		if (pty_access(slot,need,current->uid,current->gid)) return -13;
		handle=PTY_HANDLE+slot*2+1;
		reference(handle,1);
	} else if (handle==-2 && (slot=dev_of(path))>=0) {
		if (options&MX_AT_DIRECTORY) return -20;
		if (dev_access(slot,need,current->uid,current->gid)) return -13;
		if (slot==FB_HANDLE) {
			if (fb_refs) return -1;
			fb_device_open();
		}
		if ((slot==AUDIO_HANDLE && audioopen()<0) || (slot==MIC_HANDLE && micopen()<0)) return -16;
		handle=slot==CONS_HANDLE ? 0 : slot;
		if (slot==TTY_HANDLE) {
			for (slot=0;slot<nptys && (!ptys[slot].used || ptys[slot].sid!=current->sid);slot++);
			if (slot==nptys) return -6;
			handle=slot ? PTY_HANDLE+slot*2+1 : 0;
		}
		reference(handle,1);
	} else if (handle>=0 && file_fifo(handle)) handle=fifo_open(handle,flags);
	if (handle<0) return handle;
	current->fd[fd]=handle+1;
	current->fdstate[fd]=(flags&3)|((flags&APPEND)?FD_APPEND:0)|
		((flags&NONBLOCK)?FD_NONBLOCK:0)|((flags&CLOEXEC)?FD_CLOEXEC:0);
	if (handle>=PIPE_HANDLE && handle<PTY_HANDLE && !(flags&NONBLOCK) &&
	    !((handle&PIPE_READ) ? PIPE_OF(handle)->writers : PIPE_OF(handle)->readers)) {
		current->fifo=fd+1; current->fifo_ready=0;
		return RETRY_IO;
	}
	return fd;
}
int pty_index_used(unsigned i)
{
	return i+1<(unsigned)nptys ? !!ptys[i+1].used : -1;
}
static void tty_signal(int,int,int);
static void con_poll(void);
static void pty_reference(int handle,int delta)
{
	struct pty *p=PTY_OF(handle);
	if (handle&1) p->srefs+=delta;
	else if (!(p->mrefs+=delta) && p->sid) {
		int sid=p->sid,fg=p->fg;
		p->sid=p->fg=0;
		tty_signal(sid,fg,1); tty_signal(sid,fg,18);
	}
	if (!p->mrefs && !p->srefs) {
		p->used=0;
		free_page((uintptr_t)p->in.data); free_page((uintptr_t)p->out.data);
	}
	wakeio();
}
static struct { const char *name; int mode; uint32_t uid; } devices[]={
	[KBD_HANDLE-DEV_HANDLE]={"kbd",0600},[MOUSE_HANDLE-DEV_HANDLE]={"mouse",0400},
	[FB_HANDLE-DEV_HANDLE]={"fb",0600},[CONS_HANDLE-DEV_HANDLE]={"cons",0622},
	[NULL_HANDLE-DEV_HANDLE]={"null",0666},[ZERO_HANDLE-DEV_HANDLE]={"zero",0666},
	[STORE_HANDLE-DEV_HANDLE]={"storectl",0200},[SERIAL_HANDLE-DEV_HANDLE]={"serial",0600},
	[VGA_HANDLE-DEV_HANDLE]={"vga",0200},[TTY_HANDLE-DEV_HANDLE]={"tty",0666},
	[RANDOM_HANDLE-DEV_HANDLE]={"random",0666},[URANDOM_HANDLE-DEV_HANDLE]={"urandom",0666},
	[AUDIO_HANDLE-DEV_HANDLE]={"audio",0666},[MIC_HANDLE-DEV_HANDLE]={"mic",0400},
};
#define DEVICES (sizeof(devices)/sizeof(*devices)-!hasaudio-!hasmic)
const char *dev_name(uint64_t i)
{
	return i<DEVICES ? devices[i].name : i==DEVICES ? "pts" : 0;
}
static int dev_of(const char *path)
{
	if (current->root!=1 || __builtin_strncmp(path,"/dev/",5)) return -1;
	for (unsigned i=0;i<DEVICES;i++) if (eq(path+5,devices[i].name)) return DEV_HANDLE+i;
	return -1;
}
static int dev_handle(int h)
{
	return h>=DEV_HANDLE && h<SOCK_HANDLE;
}
static void dev_status(int h,struct mxstatx *x)
{
	x->st=(struct stat){.type=DEV,.mode=devices[h-DEV_HANDLE].mode,.links=1,.ino=h};
	x->uid=devices[h-DEV_HANDLE].uid;
}
static int dev_access(int h,unsigned need,uint32_t uid,uint32_t gid)
{
	return file_mode_access(devices[h-DEV_HANDLE].mode,devices[h-DEV_HANDLE].uid,0,need,uid,gid);
}
static long dev_read(int h,char *buf,size_t len)
{
	size_t done=0;
	switch (h) {
	case KBD_HANDLE:
		for (int c;done<len && (c=kbd_get())>=0;) buf[done++]=c;
		return done || !len ? (long)done : RETRY_IO;
	case MOUSE_HANDLE: return mouseread(buf,len);
	case FB_HANDLE: return fb_device_read(buf,len);
	case MIC_HANDLE: return micread((uchar *)buf,len,0);
	case NULL_HANDLE: return 0;
	case ZERO_HANDLE: __builtin_memset(buf,0,len); return len;
	case RANDOM_HANDLE: case URANDOM_HANDLE:
		if (!random_ready()) return RETRY_IO;
		if (len>65536) len=65536;
		random_fill(buf,len);
		return len;
	default: return -9;
	}
}
static long dev_write(int h,const char *buf,size_t len,int nowait)
{
	switch (h) {
	case KBD_HANDLE:
		if (len!=1 || (*buf!='0' && *buf!='1')) return -22;
		kbdraw(*buf=='1'); return 1;
	case FB_HANDLE: return fb_device_write(buf,len);
	case SERIAL_HANDLE: for (size_t i=0;i<len;i++) serial_out(buf[i]); return len;
	case VGA_HANDLE: if (graphics) return -1; for (size_t i=0;i<len;i++) framebuffer_put(buf[i]); return len;
	case AUDIO_HANDLE: return audiowrite((const uchar *)buf,len,nowait);
	case NULL_HANDLE: case ZERO_HANDLE: return len;
	case RANDOM_HANDLE: case URANDOM_HANDLE: random_mix(buf,len>4096 ? 4096 : len); return len;
	case STORE_HANDLE: if (len!=4 || __builtin_memcmp(buf,"sync",4)) return -22; return file_sync() ? -5 : 4;
	default: return -9;
	}
}
static void reference(int handle,int delta)
{
	if (sock_handle(handle)) {
		int slot=handle-SOCK_HANDLE;
		if (!(sock_refs[slot]+=delta)) sockclose(slot);
		return;
	}
	if (handle>=DEV_HANDLE) {
		if (handle==KBD_HANDLE && delta<0) kbdraw(0);
		if (handle==AUDIO_HANDLE && !(audio_refs+=delta)) audioclose();
		if (handle==MIC_HANDLE && !(mic_refs+=delta)) micclose();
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
		struct pipe *p=PIPE_OF(handle);
		if (handle&PIPE_WRITE) p->writers+=delta;
		if (handle&PIPE_READ) p->readers+=delta;
		if (!p->readers && !p->writers) {
			for (int i=0;i<PIPE_PAGES;i++) if (p->page[i]) { free_page((uintptr_t)p->page[i]); p->page[i]=0; }
			if (p->file) { file_close(p->file); p->file=0; }
		}
		wakeio();
	} else if (handle>=3) {
		if (delta==1) file_retain(handle);
		else file_close(handle);
	}
}
static int pty_slot(const char *path)
{
	static const char prefix[]="/dev/pts/";
	if (current->root!=1 || __builtin_strncmp(path,prefix,sizeof(prefix)-1)) return -2;
	const char *s=path+sizeof(prefix)-1;
	int i=0;
	if (!*s || (*s=='0' && s[1])) return -2;
	for (;*s;s++) {
		if (*s<'0' || *s>'9' || i>=NPTY) return -2;
		i=i*10+*s-'0';
	}
	return ++i<nptys && ptys[i].used && ptys[i].mrefs ? i : -2;
}
unsigned decimal(char *out,unsigned value)
{
	struct buf b={out,0,11};
	num(&b,value);
	out[b.n]=0;
	return b.n;
}
static int pty_name(int slot,uint64_t dst,size_t cap)
{
	char name[24]="/dev/pts/";
	size_t n=10+decimal(name+9,slot-1);
	if (cap<n || !accessible(dst,n,1)) return -34;
	__builtin_memcpy((void *)dst,name,n);
	return 0;
}
static int pty_access(int slot,unsigned need,uint32_t uid,uint32_t gid)
{
	return file_mode_access(ptys[slot].mode,ptys[slot].uid,ptys[slot].gid,need,uid,gid);
}
static void ring_put(struct ring *r,int c)
{
	r->data[(r->head+r->count++)%PTY_SIZE]=c;
}
static unsigned pty_width(struct pty *p,int c)
{
	return c=='\n' && (p->term.oflag&(MX_OPOST|MX_ONLCR))==(MX_OPOST|MX_ONLCR) ? 2 : 1;
}
static void pty_emit(struct pty *p,int c)
{
	if (p==console) serial_byte(c); else ring_put(&p->out,c);
}
static void pty_output(struct pty *p,int c)
{
	if (pty_width(p,c)==2) pty_emit(p,'\r');
	pty_emit(p,c);
}
static int tty_key(const struct mxtermios *t,int i,int c)
{
	return t->cc[i] && c==t->cc[i];
}
static int tty_break(const struct mxtermios *t,int c)
{
	if (!(t->lflag&TSIG)) return 0;
	return tty_key(t,0,c) ? 2 : tty_key(t,1,c) ? 3 : tty_key(t,7,c) ? 20 : 0;
}
static int sig_blocked(int sig)
{
	return current->sigaction[sig].handler==1 || (current->sigmask&SIGBIT(sig));
}
static int pty_background(struct pty *p,int sig)
{
	if (p==console && !(p->term.lflag&TSIG)) return 0;
	if (p==console && (current->sid!=1 || current==tasks)) return sig==22 || current->pgid==p->fg ? 0 : -5;
	if (!p->sid || current->sid!=p->sid || current->pgid==p->fg) return 0;
	if (sig_blocked(sig)) return sig==22 ? 0 : -5;
	tty_signal(p->sid,current->pgid,sig);
	return -4;
}
static void pty_flush(struct pty *p)
{
	p->in.count=p->ready=p->eof=0;
}
static long pty_input(struct pty *p,const uint8_t *buf,size_t len)
{
	const struct mxtermios *t=&p->term;
	unsigned canon=t->lflag&TCANON,echo=t->lflag&TECHO,room;
	size_t i=0;
	for (;i<len;i++) {
		int c=buf[i],sig=tty_break(t,c);
		if (sig) {
			if (!(t->lflag&MX_NOFLSH)) { pty_flush(p); p->out.count=0; }
			if (echo) { pty_emit(p,'^'); pty_emit(p,c^64); }
			tty_signal(p->sid,p->fg,sig);
			continue;
		}
		if (canon && (p->ready || p->eof)) break;
		if (t->iflag&MX_VTKEY) {
			static const char keys[][4]={"A","B","D","C","H","F","5~","6~","3~","2~"};
			if (c>=KEY_UP && c<=KEY_INS && !p->tail) {
				if (PTY_SIZE-p->in.count<4) break;
				ring_put(&p->in,27); ring_put(&p->in,'[');
				for (const char *k=keys[c-KEY_UP];*k;k++) ring_put(&p->in,*k);
				continue;
			}
			if (c=='\n' && !(t->iflag&MX_ICRNL)) c='\r';
			p->tail=c>=0xf0 ? 3 : c>=0xe0 ? 2 : c>=0xc0 ? 1 : p->tail && c>=128 ? p->tail-1 : 0;
		}
		if (c=='\r' && (t->iflag&MX_IGNCR)) continue;
		if (c=='\r' && (t->iflag&MX_ICRNL)) c='\n';
		else if (c=='\n' && (t->iflag&MX_INLCR)) c='\r';
		room=PTY_SIZE-p->out.count;
		if (canon && tty_key(t,2,c)) {
			if (!p->in.count) continue;
			if (echo && room<3) break;
			p->in.count--;
			if (echo) { pty_emit(p,8); pty_emit(p,' '); pty_emit(p,8); }
			continue;
		}
		if (canon && tty_key(t,3,c)) {
			if (!p->in.count) continue;
			if (echo && room<pty_width(p,'\n')) break;
			p->in.count=0;
			if (echo) pty_output(p,'\n');
			continue;
		}
		if (canon && tty_key(t,4,c)) {
			if (p->in.count) p->ready=p->in.count;
			else p->eof=1;
			continue;
		}
		int show=echo || (canon && (t->lflag&MX_ECHONL) && c=='\n');
		if (show && room<pty_width(p,c)) break;
		if (canon && p->in.count==PTY_SIZE-1 && c!='\n') continue;
		if (p->in.count==PTY_SIZE) break;
		ring_put(&p->in,c);
		if (show) pty_output(p,c);
		if (canon && c=='\n') p->ready=p->in.count;
	}
	if (!i) return RETRY_IO;
	wakeio();
	return i;
}
static int pty_ready(struct pty *p,int handle,size_t len,int nowait)
{
	unsigned count=p->in.count,min=p->term.cc[5],time=p->term.cc[6];
	if (min>len) min=len;
	if (nowait || (count>=min && (min || count || !time)) || !time || (min && !count)) {
		current->tty_active=0;
		return nowait ? count : count>=min && (min || count || !time);
	}
	if (!current->tty_active || current->tty_handle!=handle || (min && current->tty_count!=count)) {
		current->tty_active=1; current->tty_handle=handle; current->tty_count=count;
		current->tty_until=uptime+time*10;
	}
	if ((int32_t)(uptime-current->tty_until)<0) return 0;
	current->tty_active=0;
	return 1;
}
static long pty_io(int handle,uint8_t *buf,size_t len,int write,int nowait)
{
	struct pty *p=PTY_OF(handle);
	int master=!(handle&1),canon=!master && (p->term.lflag&TCANON);
	int peer=master ? p->srefs : p->mrefs,rc=0;
	if (!len) return 0;
	if (write && !peer) return -5;
	if (!master && write && (p->term.lflag&TTOSTOP)) rc=pty_background(p,22);
	else if (!master && !write) rc=pty_background(p,21);
	if (rc) return rc;
	if (write && master) return pty_input(p,buf,len);
	if (write) {
		size_t i=0;
		while (i<len && pty_width(p,buf[i])<=PTY_SIZE-p->out.count) pty_output(p,buf[i++]);
		if (!i) return RETRY_IO;
		wakeio();
		return i;
	}
	struct ring *r=master ? &p->out : &p->in;
	if (!master && !canon && peer) {
		if (!pty_ready(p,handle,len,nowait)) return RETRY_IO;
		if (!r->count) return 0;
	}
	if (canon && p->eof) { p->eof=0; wakeio(); return 0; }
	unsigned avail=canon && peer ? p->ready : r->count;
	if (!avail) return peer ? RETRY_IO : 0;
	if (len>avail) len=avail;
	for (size_t i=0;i<len;i++) buf[i]=r->data[(r->head+i)%PTY_SIZE];
	r->head=(r->head+len)%PTY_SIZE; r->count-=len;
	if (canon) p->ready-=p->ready>len ? len : p->ready;
	wakeio();
	return len;
}
static int pty_events(int handle,int events,int nowait)
{
	struct pty *p=PTY_OF(handle);
	int master=!(handle&1),canon=p->term.lflag&TCANON,out=0;
	int peer=master ? p->srefs : p->mrefs,busy=p->ready || p->eof;
	int readable=master ? p->out.count : p->in.count,writable=(master ? p->in.count : p->out.count)<PTY_SIZE;
	if (!master && canon && peer) readable=busy;
	else if (!master && peer && !nowait && !p->term.cc[6] && p->term.cc[5]>1) readable=p->in.count>=p->term.cc[5];
	if (master && ((canon && busy) || ((p->term.lflag&TECHO) && p->out.count==PTY_SIZE))) writable=0;
	if (!peer) out|=MPOLLHUP;
	if ((events&MPOLLIN) && readable) out|=MPOLLIN;
	if ((events&MPOLLOUT) && peer && writable) out|=MPOLLOUT;
	return out;
}
static int foreground(int sid,uint64_t group,int *fg)
{
	for each(p) if (task_live(p) && p->sid==sid && (uint64_t)p->pgid==group) {
		*fg=group; wakeio(); return 0;
	}
	return -22;
}
static long pty_control(int op,int handle,uint64_t addr,uint64_t arg)
{
	struct pty *p=PTY_OF(handle);
	int master=!(handle&1),bg=0;
	if (p==console && current->sid!=1 && op!=TTYGET && op!=PTYWIN) return -25;
	if (p==console) framebuffer_size(&p->win.rows,&p->win.cols);
	if (!master && (op==TTYSET || op==TTYSETPGRP || (op==PTYWIN && (arg==3 || arg==4)))) bg=pty_background(p,22);
	switch (op) {
	case TTYGET:
		if (!accessible(addr,sizeof(p->term),1)) return -14;
		__builtin_memcpy((void *)addr,&p->term,sizeof(p->term));
		return 0;
	case TTYGETPGRP: return p->sid && (master || p->sid==current->sid) ? p->fg : -25;
	case TTYSETPGRP:
		if (!p->sid || p->sid!=current->sid) return -25;
		return bg ? bg : foreground(p->sid,addr,&p->fg);
	case TTYSET: {
		struct mxtermios t;
		if (!accessible(addr,sizeof(t),0)) return -14;
		__builtin_memcpy(&t,(void *)addr,sizeof(t));
		if (arg>2 || (t.iflag&~15u) || (t.oflag&~3u) || t.cflag || (t.lflag&~63u) ||
		    t.ispeed!=115200 || t.ospeed!=115200) return -22;
		if (bg) return bg;
		if (arg && p->out.count && p->mrefs) return RETRY_IO;
		if (arg==2) { con_poll(); pty_flush(p); }
		else if ((p->term.lflag^t.lflag)&TCANON) { p->ready=p->in.count; p->eof=0; }
		p->term=t;
		for each(q) if (q->tty_active && PTY_OF(q->tty_handle)==p) q->tty_active=0;
		wakeio();
		return 0;
	}
	}
	switch (arg) {
	case 0:
		if (!accessible(addr,sizeof(p->win),1)) return -14;
		__builtin_memcpy((void *)addr,&p->win,sizeof(p->win));
		return 0;
	case 1: {
		struct mxwinsize next;
		if (p==console) return -22;
		if (!accessible(addr,sizeof(next),0)) return -14;
		__builtin_memcpy(&next,(void *)addr,sizeof(next));
		if (!__builtin_memcmp(&next,&p->win,sizeof(next))) return 0;
		p->win=next;
		tty_signal(p->sid,p->fg,MX_SIGWINCH);
		return 0;
	}
	case 2:
		if (p==console || master || !p->mrefs || current->pid!=current->sid || current->sid==1) return -13;
		if (p->sid && p->sid!=current->sid) return -13;
		for (int i=1;i<nptys;i++) if (ptys+i!=p && ptys[i].used && ptys[i].sid==current->sid) return -13;
		p->sid=current->sid; p->fg=current->pgid;
		return 0;
	case 3: return bg ? bg : p->out.count && p->mrefs ? RETRY_IO : 0;
	case 4:
		if (addr>2) return -22;
		if (bg) return bg;
		if (addr!=1) pty_flush(p);
		if (addr) p->out.count=0;
		wakeio();
		return 0;
	default: return -22;
	}
}
static void pty_status(int slot,struct mxstatx *x)
{
	x->st=(struct stat){.type=DEV,.mode=ptys[slot].mode,.links=1,.ino=999+slot};
	x->uid=ptys[slot].uid; x->gid=ptys[slot].gid;
}
static int handle_status(int h,struct mxstatx *x,struct mxtime *times)
{
	int file=h>=PIPE_HANDLE && h<PTY_HANDLE ? PIPE_OF(h)->file : h>=3 && h<PIPE_HANDLE ? h : 0;
	if (h<0) return -9;
	if (file) return file_statx(file,x,times);
	__builtin_memset(x,0,sizeof(*x));
	if (times) __builtin_memset(times,0,3*sizeof(*times));
	if (h<3) dev_status(CONS_HANDLE,x);
	else if (h<PTY_HANDLE) x->st=(struct stat){.type=FIFO,.mode=0600,.size=PIPE_OF(h)->count,.links=1};
	else if (h<DEV_HANDLE) pty_status((h-PTY_HANDLE)/2,x);
	else if (h<SOCK_HANDLE) dev_status(h,x);
	else x->st=(struct stat){.type=SOCK,.mode=0600,.links=1};
	return 0;
}
static int path_status(char *path,struct mxstatx *x,struct mxtime *times,int nofollow)
{
	int slot,rc=file_statx_path(path,x,times,nofollow);
	if (rc!=-2) return rc;
	__builtin_memset(x,0,sizeof(*x));
	if (times) __builtin_memset(times,0,3*sizeof(*times));
	if ((slot=pty_slot(path))>=0) pty_status(slot,x);
	else if ((slot=dev_of(path))>=0) dev_status(slot,x);
	else return -2;
	return 0;
}
static int path_access(char *path,unsigned need,int nofollow,uint32_t uid,uint32_t gid)
{
	int slot,rc=file_access_path(path,need,nofollow,uid,gid);
	if (rc!=-2) return rc;
	if ((slot=pty_slot(path))>=0) return pty_access(slot,need,uid,gid);
	if ((slot=dev_of(path))>=0) return dev_access(slot,need,uid,gid);
	return -2;
}
static int pipe_open(uint64_t addr)
{
	if (!accessible(addr,2*sizeof(int),1)) return -14;
	int a=-1,b=-1;
	for (int i=0;i<NFD;i++) if (!current->fd[i]) {
		if (a<0) a=i;
		else { b=i; break; }
	}
	if (b<0) return -24;
	struct pipe *p=pipe_slot();
	if (!p) return -23;
	p->readers=p->writers=1; p->start=p->count=0;
	current->fd[a]=PIPE_HANDLE+(p-pipes)*4+PIPE_READ+1;
	current->fd[b]=PIPE_HANDLE+(p-pipes)*4+PIPE_WRITE+1;
	current->fdstate[a]=RD; current->fdstate[b]=WR;
	((int *)addr)[0]=a; ((int *)addr)[1]=b;
	return 0;
}
static long pipe_io(int handle,uint8_t *buf,size_t len,int write)
{
	if (!(handle&(write ? PIPE_WRITE : PIPE_READ))) return -9;
	struct pipe *p=PIPE_OF(handle);
	if (!len) return 0;
	if (write && !p->readers) { sig_queue(current,13); return -32; }
	size_t least=current->retrying ? PIPE_SIZE/2 : PAGE;
	if (least>len) least=len;
	if (write ? PIPE_SIZE-p->count<least : !p->count)
		return !write && !p->writers ? 0 : RETRY_IO;
	size_t avail=write ? PIPE_SIZE-p->count : p->count;
	if (len>avail) len=avail;
	for (size_t done=0,n;done<len;done+=n) {
		size_t at=(p->start+(write ? p->count : 0))%PIPE_SIZE;
		uint8_t **page=p->page+at/PAGE;
		if (write && !*page && !(*page=(uint8_t *)alloc_table())) {
			if (!done) return -12;
			len=done;
			break;
		}
		n=PAGE-at%PAGE;
		if (n>len-done) n=len-done;
		if (write) { __builtin_memcpy(*page+at%PAGE,buf+done,n); p->count+=n; }
		else { __builtin_memcpy(buf+done,*page+at%PAGE,n); p->start=(p->start+n)%PIPE_SIZE; p->count-=n; }
	}
	if (!p->count) p->start=0;
	size_t space=PIPE_SIZE-p->count;
	if (write ? p->count==len : space-len<PAGE || (space-len<PIPE_SIZE/2 && space>=PIPE_SIZE/2)) wakeio();
	return len;
}
static int close_fd(long fd)
{
	int handle=slot_fd(fd);
	if (handle<0) return -9;
	file_unrecord(handle,current->pid);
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
static void fp_save(unsigned char *);
static void retire(int,int);
static void restore_fp(unsigned char *p)
{
	if (xsave) asm volatile("xrstor64 (%0)"::"r"(p),"a"(3),"d"(0):"memory");
	else asm volatile("fxrstor64 (%0)"::"r"(p):"memory");
}
static void notify_parent(struct task *p)
{
	for each(q) {
		if (q==p || !task_live(q) || q->pid!=p->parent) continue;
		if (q->state==WAITING) ready(q);
		sig_queue(q,17);
	}
}
static void suspend(struct task *p,int sig)
{
	if (p==tasks || p->state==SUSPENDED) return;
	if (p->cpu && p!=current) { p->sigpending|=SIGBIT(sig); return; }
	p->resume=p->state==SLEEPING || p->state==PARKED ? p->state : RUNNABLE;
	p->state=SUSPENDED; p->jobevent=(sig<<8)|127;
	notify_parent(p);
}
static void sig_queue(struct task *p,int sig)
{
	uint64_t handler=p->sigaction[sig].handler;
	if (sig==18) {
		p->sigpending&=~STOP_SIGNALS;
		if (p->state==SUSPENDED) {
			if (p->resume==RUNNABLE) ready(p); else p->state=p->resume;
			p->jobevent=0xffff;
			notify_parent(p);
		}
		if (!handler) return;
	}
	if (STOP_SIGNALS&SIGBIT(sig)) p->sigpending&=~SIGBIT(18);
	if (sig==19) { suspend(p,sig); return; }
	if (handler==1 || (!handler && (sig==17 || sig==MX_SIGWINCH || p==tasks))) return;
	p->sigpending|=SIGBIT(sig);
	if (sig==9 || (!(p->sigmask&SIGBIT(sig)) &&
	    (p->state==SLEEPING || p->state==IO_WAIT || p->state==WAITING))) ready(p);
}
static void tty_signal(int sid,int pgid,int sig)
{
	if (sid<=0 || pgid<=0) return;
	for each(p) if (p!=tasks && task_live(p) && p->sid==sid && p->pgid==pgid) sig_queue(p,sig);
}
static void fifo_abort(void)
{
	if (!current->fifo) return;
	int fd=current->fifo-1;
	current->fifo=0;
	close_fd(fd);
}
static int sig_deliver(void)
{
	if (!current || current->state!=RUNNABLE) return 0;
	if (current->sigpending&SIGBIT(9)) { retire(128+9,9); return 1; }
	if (current->held==1) return 0;
	for (int sig=1;sig<32;sig++) {
		uint32_t bit=SIGBIT(sig);
		if (!(current->sigpending&bit) || (current->sigmask&bit)) continue;
		struct sigact a=current->sigaction[sig];
		if (a.handler==1 || (!a.handler && (sig==17||sig==18||sig==MX_SIGWINCH))) {
			current->sigpending&=~bit; continue;
		}
		if (!a.handler) {
			current->sigpending&=~bit;
			if (current==tasks) continue;
			if (STOP_SIGNALS&bit) suspend(current,sig);
			else retire(128+sig,sig);
			return 1;
		}
		if (current->sigdepth==4) continue;
		if (current->sleeping) {
			current->frame.ax=-4;
			current->sleeping=0;
		}
		if (current->retrying) {
			long op=current->frame.ax;
			int restart=(a.flags&1) &&
				(op==READ || op==WRITE || op==WAIT || op==WAITX || op==FLOCK || op==FCTL);
			if (!restart) {
				fifo_abort();
				current->frame.ip+=2;
				current->frame.ax=-4;
				current->poll_active=0;
			}
			current->retrying=0;
		}
		uint64_t sp=current->frame.sp;
		if (sp<STACK+256 || sp>TOP) { retire(139,11); return 1; }
		sp=((sp-128)&~15ULL)-8;
		if (!accessible(sp,8,1)) { retire(139,11); return 1; }
		*(uint64_t *)sp=a.restorer;
		struct sigctx *c=current->sigctx+current->sigdepth++;
		c->frame=current->frame;
		c->mask=current->held ? current->heldmask : current->sigmask;
		current->held=0;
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
		if (uptime>=current->wake) {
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
	if (how>3) return -22;
	uint32_t next=0;
	if (in) { if (!accessible(in,4,0)) return -14; __builtin_memcpy(&next,(void *)in,4); }
	if (out) { if (!accessible(out,4,1)) return -14; __builtin_memcpy((void *)out,&current->sigmask,4); }
	if (in) {
		if (how==3) { current->heldmask=current->sigmask; current->held=1; }
		if (how==0) current->sigmask|=next;
		else if (how==1) current->sigmask&=~next;
		else current->sigmask=next;
		current->sigmask&=~(SIGBIT(9)|SIGBIT(19));
	}
	return 0;
}
static void sig_unhold(void)
{
	if (current->held) current->sigmask=current->heldmask;
	current->held=0;
}
static long sig_return(void)
{
	if (!current->sigdepth) return -22;
	struct sigctx *c=current->sigctx+--current->sigdepth;
	current->frame=c->frame;
	current->sigmask=c->mask;
	restore_fp(c->fp);
	return current->frame.ax;
}
static int sig_send(int pid,int sig)
{
	if (sig<0 || sig>=32) return -22;
	int found=0,self=0,denied=0;
	for each(p) {
		if (!task_live(p)) continue;
		if (pid>0 && p->pid!=pid) continue;
		if (!pid && p->pgid!=current->pgid) continue;
		if (pid<-1 && p->pgid!=-(int64_t)pid) continue;
		if (pid==-1 && (p==current || p==tasks)) continue;
		if (sig && p==tasks && p->sigaction[sig].handler<2) { denied=1; continue; }
		if (current->uid && current->uid!=p->ruid && current->uid!=p->suid &&
		    current->ruid!=p->ruid && current->ruid!=p->suid && !(sig==18 && current->sid==p->sid)) {
			denied=1; continue;
		}
		found=1;
		if (p==current) self=sig;
		else if (sig) sig_queue(p,sig);
	}
	if (self) sig_queue(current,self);
	return found ? 0 : denied ? -1 : -3;
}
static long session_op(int op,uint64_t pid,uint64_t group)
{
	if (op==SETSID) {
		for each(p) if (task_live(p) && p->pgid==current->pid) return -1;
		return current->pgid=current->sid=current->pid;
	}
	struct task *p=tasks;
	while (p && (!task_live(p) || (uint64_t)p->pid!=(pid ? pid : (uint64_t)current->pid))) p=p->next;
	if (!p) return -3;
	if (op==GETPGID) return p->pgid;
	if (op==GETSID) return p->sid;
	if (group>0x7fffffff) return -22;
	if (p!=current && p->parent!=current->pid) return -3;
	if (p!=current && p->didexec) return -13;
	if (p->sid==p->pid || p->sid!=current->sid) return -1;
	if (!group || group==(uint64_t)p->pid) { p->pgid=p->pid; return 0; }
	return foreground(p->sid,group,&p->pgid) ? -1 : 0;
}
static int quantum(int nice)
{
	return 1+(19-nice)/8;
}
static int priority_match(struct task *p,uint64_t which,uint64_t who)
{
	if (!task_live(p)) return 0;
	if (which==0) return (uint64_t)p->pid==(who ? who : (uint64_t)current->pid);
	if (which==1) return (uint64_t)p->pgid==(who ? who : (uint64_t)current->pgid);
	return p->ruid==(who ? who : current->ruid);
}
static int priority_op(int op,uint64_t which,uint64_t who,int value)
{
	if (which>2 || who>0x7fffffff) return -22;
	if (value<-20) value=-20;
	if (value>19) value=19;
	int found=0,best=20;
	for each(p) {
		if (!priority_match(p,which,who)) continue;
		found=1;
		if (p->nice<best) best=p->nice;
		if (op==SETPRIO && current->uid) {
			if (current->uid!=p->ruid && current->uid!=p->uid) return -1;
			if (value<p->nice) return -13;
		}
	}
	if (!found) return -3;
	if (op==GETPRIO) return best+20;
	for each(p) if (priority_match(p,which,who)) {
		p->nice=value;
		if (p->quantum>quantum(value)) p->quantum=quantum(value);
	}
	return 0;
}
static int group_op(int op,uint64_t n,uint64_t addr)
{
	if (op==GETGROUPS) {
		if (!n) return current->ngroups;
		if (n<current->ngroups) return -22;
		if (!accessible(addr,current->ngroups*4,1)) return -14;
		__builtin_memcpy((void *)addr,current->groups,current->ngroups*4);
		return current->ngroups;
	}
	uint32_t ids[NGROUPS];
	if (current->uid || current==tasks) return -1;
	if (n>NGROUPS) return -22;
	if (!accessible(addr,n*4,0)) return -14;
	__builtin_memcpy(ids,(void *)addr,n*4);
	for (uint64_t i=0;i<n;i++) if (ids[i]>65535) return -22;
	__builtin_memcpy(current->groups,ids,n*4);
	current->ngroups=n;
	return 0;
}
static int stat_result(int op,uint64_t dst,uint64_t times,const struct mxstatx *x,const struct mxtime *t)
{
	size_t size=op==STAT || op==FSTAT ? sizeof(x->st) : sizeof(*x);
	if (op==STAT || op==FSTAT) times=0;
	if (!accessible(dst,size,1) || (times && !accessible(times,3*sizeof(*t),1))) return -14;
	__builtin_memcpy((void *)dst,x,size);
	if (times) __builtin_memcpy((void *)times,t,3*sizeof(*t));
	return 0;
}
static long path_operation(int op,char path[192],uint64_t b,uint64_t c,unsigned flags)
{
	int nofollow=op==LSTATX || (flags&MX_AT_NOFOLLOW),rc;
	char other[192];
	switch (op) {
	case OPEN: case OPENMODE:
		if (op==OPEN) c=0666;
		if (b>255 || c>07777) return -22;
		return open_path(path,b,c&~current->umask,flags);
	case STAT: case STATX: case LSTATX: {
		struct mxstatx x; struct mxtime t[3];
		rc=path_status(path,&x,t,nofollow);
		return rc ? rc : stat_result(op,b,c,&x,t);
	}
	case UTIMENS: {
		struct mxtime times[2];
		if (b && !accessible(b,sizeof(times),0)) return -14;
		if (b) __builtin_memcpy(times,(void *)b,sizeof(times));
		return file_utimens_path(path,b?times:0,nofollow);
	}
	case CHOWN:
		if (b>UINT32_MAX || c>UINT32_MAX) return -22;
		if (current->uid) return -1;
		if ((rc=pty_slot(path))>=0) {
			if ((uint32_t)b!=UINT32_MAX) ptys[rc].uid=b;
			if ((uint32_t)c!=UINT32_MAX) ptys[rc].gid=c;
			return 0;
		}
		if ((rc=dev_of(path))>=0) {
			if ((uint32_t)b!=UINT32_MAX) devices[rc-DEV_HANDLE].uid=b;
			return 0;
		}
		return file_chown_path(path,(uint32_t)b,(uint32_t)c,nofollow);
	case CHMOD: {
		if (b>07777) return -22;
		if (dev_of(path)>=0) return -13;
		if ((rc=pty_slot(path))>=0) {
			if (current->uid && current->uid!=ptys[rc].uid) return -1;
			ptys[rc].mode=b;
			return 0;
		}
		long fd=file_open_meta(path,flags&MX_AT_NOFOLLOW);
		if (fd<0) return fd;
		rc=file_chmod(fd,b); file_close(fd); return rc;
	}
	case ACCESSX: {
		if (b>7) return -22;
		int effective=flags&MX_AT_EACCESS;
		return path_access(path,b,nofollow,effective?current->uid:current->ruid,effective?current->gid:current->rgid);
	}
	case MKDIR: case MKDIRMODE:
		if (b>07777) return -22;
		return file_mkdir(path,(op==MKDIR && !b ? 0777 : b)&~current->umask);
	case MKFIFO:
		if (b>0777 || c) return -22;
		return file_mkfifo(path,b&~current->umask);
	case SYMLINK:
		rc=user_string(b,other,sizeof(other));
		return rc ? rc : file_symlink(other,path);
	case UNLINK: return file_unlink(path);
	case RMDIR: return file_rmdir(path);
	case READLINK:
		if (!c || c>0x7fffffff || !accessible(b,c,1)) return -14;
		return file_readlink(path,(char *)b,c);
	case RENAME: case LINK:
		if ((rc=user_path(b,other))) return rc;
		return op==RENAME ? file_rename(path,other) : file_link(path,other,0);
	case CHDIR: case CHROOT: {
		struct mxstatx x;
		if (op==CHROOT && current->uid) return -1;
		if ((rc=path_status(path,&x,0,0))) return rc;
		if (x.st.type!=DIR) return -20;
		if ((rc=file_access_path(path,1,0,current->uid,current->gid))) return rc;
		if (op==CHROOT) {
			if (!(rc=file_resolve(path))) return -22;
			if (rc<0) return rc;
			current->root=rc; path[1]=0;
		}
		__builtin_strcpy(current->cwd,path);
		return 0;
	}
	default: return -38;
	}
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
		if (a.dirfd<0 || a.dirfd>=NFD) return -9;
		if (a.b>UINT32_MAX || a.c>UINT32_MAX) return -22;
		if (current->uid) return -1;
		return file_chown_fd(slot_fd(a.dirfd),(uint32_t)a.b,(uint32_t)a.c);
	}
	char path[192],other[192];
	int rc=at_user_path(a.dirfd,a.path,path);
	if (rc) return rc;
	if (second && (rc=at_user_path(a.dirfd2,a.b,other))) return rc;
	switch (a.op) {
	case RENAME: return file_rename(path,other);
	case LINK: return file_link(path,other,!!(a.flags&MX_AT_FOLLOW));
	default: return path_operation(a.op,path,a.b,a.c,a.flags);
	}
}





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
	while (csr!=csw && pty_input(console,conq+csr%sizeof(conq),1)==1) csr++;
}
static void terminate_task(struct task *p, int status)
{
	p->forced_exit = status;
	ready(p);
}
static int canceljob(struct task *leader, int closing)
{
	if (!closing && !leader->jobactive)
		return 0;
	int id = leader->pid, rc = closing ? 143 : 130;
	if (!closing)
		leader->cancelled = 1;
	for each(p)
		if (p != leader && p != current && task_live(p) && (int)p->session == id)
			terminate_task(p, rc);
	if (current != leader && task_live(current) && (int)current->session == id)
		terminate_task(current, rc);
	if (closing && task_live(leader))
		terminate_task(leader, rc);
	return 1;
}
static int handle_events(int h,int events,int nowait)
{
	int out=0,in=events&MPOLLIN,write=events&MPOLLOUT;
	if (sock_handle(h)) return sockevents(h-SOCK_HANDLE,events);
	if (h==SERIAL_HANDLE) h=CONSOLE_HANDLE;
	if (tty_of(h)==CONSOLE_HANDLE) con_poll();
	if (tty_of(h)>=0) return pty_events(tty_of(h),events,nowait);
	if (h>=PIPE_HANDLE && h<PTY_HANDLE) {
		struct pipe *p=PIPE_OF(h);
		if (h&PIPE_WRITE) {
			if (!p->readers) out|=MPOLLERR;
			else if (write && p->count<=PIPE_SIZE-PAGE) out|=MPOLLOUT;
		}
		if (h&PIPE_READ) {
			if (in && p->count) out|=MPOLLIN;
			if (!p->writers) out|=MPOLLHUP;
		}
		return out;
	}
	switch (h) {
	case KBD_HANDLE: return kbd_ready() ? in : 0;
	case MOUSE_HANDLE: return mouse_ready() ? in : 0;
	case FB_HANDLE: return write;
	case AUDIO_HANDLE: return audioready() ? write : 0;
	case MIC_HANDLE: return micready() ? in : 0;
	case RANDOM_HANDLE: case URANDOM_HANDLE: return write|(random_ready() ? in : 0);
	default: return in|write;
	}
}
static long dispatch(long nr, long arg, uint64_t buf, uint64_t len)
{
	switch (nr) {
	case OPENMODE: case OPEN: case STAT: case STATX: case LSTATX: case UTIMENS: case CHMOD: case CHOWN:
	case CHDIR: case CHROOT: case MKFIFO: case MKDIR: case MKDIRMODE: case RMDIR: case UNLINK: case RENAME:
	case LINK: case SYMLINK: case READLINK: case ACCESSX: {
		char path[192]={0};
		int rc=user_path(arg,path);
		return rc ? rc : path_operation(nr,path,buf,len,0);
	}
	case GETCWD: {
		size_t size=__builtin_strlen(current->cwd)+1;
		if (size>buf) return -34;
		if (!accessible(arg,size,1)) return -14;
		__builtin_memcpy((void *)arg,current->cwd,size);
		return 0;
	}
	case READDIR: case READDIRX: {
		struct direntx60 ent;
		size_t cap=len ? 61 : 32,size=nr==READDIR ? cap : cap==61 ? sizeof(ent) : sizeof(struct direntx);
		if (len>1 || !accessible(buf,size,1)) return -14;
		int rc=file_readdir(slot_fd(arg),&ent);
		if (rc<1) return rc;
		if (__builtin_strlen(ent.name)>=cap) return -36;
		if (nr==READDIR) __builtin_strcpy((char *)buf,ent.name);
		else {
			__builtin_memcpy((void *)buf,&ent,offsetof(struct direntx60,name));
			__builtin_strcpy((char *)buf+offsetof(struct direntx60,name),ent.name);
		}
		return 1;
	}
	case FSTAT: case FSTATX: {
		struct mxstatx x; struct mxtime t[3];
		int rc=handle_status(slot_fd(arg),&x,t);
		return rc ? rc : stat_result(nr,buf,len,&x,t);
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
		if (fd==-1) { for (fd=0;fd<NFD && current->fd[fd];fd++) {} }
		if ((unsigned)fd>=NFD) return buf==(uint64_t)-1 ? -24 : -9;
		if (fd==arg) return fd;
		close_fd(fd); reference(h,1); current->fd[fd]=h+1;
		current->fdstate[fd]=current->fdstate[arg]&~FD_CLOEXEC;
		return fd;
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
		unsigned mode=h<0 ? 0 : current->fdstate[arg]&3;
		if (h<0 || buf>WR || (mode!=RW && mode!=buf)) return -9;
		return !!handle_events(h,buf==WR ? MPOLLOUT : MPOLLIN,current->fdstate[arg]&FD_NONBLOCK);
	}
	case POLL: {
		int64_t timeout=(int64_t)len;
		if (buf>NFD || timeout<-1 || timeout>0x7fffffff) return -22;
		if (buf && !accessible(arg,buf*8,1)) return -14;
		struct mxpollfd *pf=(void *)arg;
		int ready=0;
		for (uint64_t i=0;i<buf;i++) {
			int fd=pf[i].fd,h=slot_fd(fd);
			pf[i].revents=fd<0 ? 0 : h<0 ? 32 : handle_events(h,pf[i].events,current->fdstate[fd]&FD_NONBLOCK);
			ready+=!!pf[i].revents;
		}
		if (ready || !timeout) { current->poll_active=0; return ready; }
		if (!current->poll_active) {
			current->poll_active=1; current->poll_timed=timeout>0;
			current->poll_at=uptime+(timeout+9)/10;
		}
		if (current->poll_timed && (int32_t)(uptime-current->poll_at)>=0) {
			current->poll_active=0; return 0;
		}
		return RETRY_IO;
	}
	case PTYOPEN: {
		if (!accessible(arg,8,1)) return -14;
		int slot=1;
		while (slot<nptys && ptys[slot].used) slot++;
		if (slot==nptys && (nptys>=NPTY/2 || grow_table(&ptys,&nptys,sizeof(*ptys)))) return -24;
		int a=-1,b=-1;
		for (int i=0;i<NFD;i++) if (!current->fd[i]) { if (a<0) a=i; else { b=i; break; } }
		if (b<0) return -24;
		if (buf && pty_name(slot,buf,len)) return -22;
		struct pty *p=ptys+slot;
		__builtin_memset(p,0,sizeof(*p));
		if (!(p->in.data=(uint8_t *)alloc_table())) return -12;
		if (!(p->out.data=(uint8_t *)alloc_table())) { free_page((uintptr_t)p->in.data); return -12; }
		p->used=1; p->mrefs=p->srefs=1; p->uid=current->uid; p->gid=current->gid; p->mode=0620;
		p->term=console->term;
		p->term.iflag=MX_ICRNL;
		p->term.oflag=p->term.cflag=p->term.lflag=0;
		p->term.cc[5]=1; p->term.cc[6]=0;
		p->win.rows=25; p->win.cols=80;
		current->fd[a]=PTY_HANDLE+slot*2+1; current->fdstate[a]=RW;
		current->fd[b]=PTY_HANDLE+slot*2+2; current->fdstate[b]=RW;
		((int *)arg)[0]=a; ((int *)arg)[1]=b;
		return 0;
	}
	case TTYNAME: {
		int h=slot_fd(arg);
		if (h<0) return -9;
		if (dev_handle(h) || sock_handle(h)) return -25;
		if (h<3) {
			if (!buf || len<10 || !accessible(buf,10,1)) return -34;
			__builtin_memcpy((void *)buf,"/dev/cons",10);
			return 0;
		}
		if (h<PTY_HANDLE || !(h&1)) return -25;
		return pty_name((h-PTY_HANDLE)/2,buf,len);
	}
	case PTYWIN: case TTYGET: case TTYSET: case TTYGETPGRP: case TTYSETPGRP: {
		int h=slot_fd(arg);
		return h<0 ? -9 : tty_of(h)<0 ? -25 : pty_control(nr,tty_of(h),buf,len);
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
		if (buf>=8 && buf<=10) {
			int64_t lock[4];
			if (!accessible(len,sizeof(lock),1)) return -14;
			task_copy_in(len,lock,sizeof(lock));
			int rc=file_record(handle,buf-8,lock,current->pid);
			if (!rc && buf==8) __builtin_memcpy((void *)len,lock,sizeof(lock));
			return rc;
		}
		if (buf==6 || buf==7) {
			if (len>=NFD) return -22;
			unsigned n=len;
			while (n<NFD && current->fd[n]) n++;
			if (n==NFD) return -24;
			int handle=slot_fd(fd);
			reference(handle,1);
			current->fd[n]=current->fd[fd];
			current->fdstate[n]=(current->fdstate[fd]&~FD_CLOEXEC)|(buf==7?FD_CLOEXEC:0);
			return n;
		}
		if (buf==0 || buf==5) {
			if (len>=NFD) return -22;
			int n=(int)len;
			if (n<0) for (n=0;n<NFD && current->fd[n];n++) {}
			if (n>=NFD) return -24;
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
	case GETGROUPS: case SETGROUPS: return group_op(nr,arg,buf);
	case GETPRIO: case SETPRIO: return priority_op(nr,arg,buf,(int)len);
	case CPUTIME: {
		if (!accessible(arg,sizeof(struct mxcputime),1)) return -14;
		struct mxcputime t={(uint)current->cpu_ticks,(uint)(current->cpu_ticks>>32),
			(uint)current->child_ticks,(uint)(current->child_ticks>>32)};
		__builtin_memcpy((void *)arg,&t,sizeof(t));
		return 0;
	}
	case INSTALL: return current->uid ? -1 : installrun(arg,buf,len);
	case GETENTROPY: {
		if (buf && !accessible(arg,buf,1)) return -14;
		if (buf>256) return -5;
		if (!random_ready()) return RETRY_IO;
		random_fill((void *)arg,buf);
		return 0;
	}
	case HOSTNAME: {
		if (len>1) return -22;
		if (len) {
			if (current->uid) return -1;
			if (!buf || buf>64) return -22;
			if (!accessible(arg,buf,0)) return -14;
			for (uint64_t i=0;i<buf;i++) if (((uint8_t *)arg)[i]<33 || ((uint8_t *)arg)[i]>126) return -22;
			__builtin_memcpy(hostname,(void *)arg,buf); hostname[buf]=0;
			return 0;
		}
		size_t n=__builtin_strlen(hostname)+1;
		if (buf<n) return -36;
		if (!accessible(arg,n,1)) return -14;
		__builtin_memcpy((void *)arg,hostname,n);
		return 0;
	}
	case JOBCTL: {
		if (arg==0) {
			if (buf>1 || (buf==1 && current->parent!=1)) return -1;
			current->session=current->pid; return 0;
		}
		if (arg<3 && current->session!=current->pid) return 0;
		if (arg==1) { current->jobactive=1; current->cancelled=0; return 0; }
		if (arg==2) { int rc=current->cancelled; current->jobactive=current->cancelled=0; return rc; }
		if (arg==3 || arg==4) {
			int pid=(int)buf;
			for each(p) {
				if (task_live(p) && p->parent==current->pid && p->pid==pid)
					return canceljob(p,arg==4);
			}
			return -1;
		}
		return -22;
	}
	case PIPE: return pipe_open(arg);
	case LSEEK: {
		int h=slot_fd(arg);
		if (h>=0 && (h<3 || h>=FILES)) return -29;
		return file_seek(h,(long)buf,len);
	}
	case CLOSE: return close_fd(arg);
	case READ: {
		if (len && !accessible(buf,len,1)) return -14;
		int rh=slot_fd(arg);
		if (rh>=0 && (rh<3 || rh==SERIAL_HANDLE)) {
			if ((current->fdstate[arg]&3)==WR) return -9;
			con_poll();
			rh=CONSOLE_HANDLE;
		}
		if (dev_handle(rh)) {
			if ((current->fdstate[arg]&3)==WR) return -9;
			long r=dev_read(rh,(char *)buf,len);
			return r==RETRY_IO && (current->fdstate[arg]&FD_NONBLOCK) ? -11 : r;
		}
		if (sock_handle(rh)) return sock_io(arg,(char *)buf,len,0);
		if (rh>=PTY_HANDLE) {
			long r=pty_io(rh,(void *)buf,len,0,current->fdstate[arg]&FD_NONBLOCK);
			if (r==RETRY_IO && (current->fdstate[arg]&FD_NONBLOCK)) return -11;
			return r;
		}
		if (rh>=PIPE_HANDLE) {
			long r=pipe_io(rh,(void *)buf,len,0);
			return r==RETRY_IO && (current->fdstate[arg]&FD_NONBLOCK) ? -11 : r;
		}
		return file_read(slot_fd(arg),(void *)buf,len);
	}
	case WRITE: {
		int wh=slot_fd(arg);
		if (wh>=0 && wh<3) {
			if (!(current->fdstate[arg]&3)) return -9;
			wh=CONSOLE_HANDLE;
		}
		if (dev_handle(wh)) {
			if (!(current->fdstate[arg]&3)) return -9;
			if (len && !accessible(buf,len,0)) return -14;
			return dev_write(wh,(char *)buf,len,current->fdstate[arg]&FD_NONBLOCK);
		}
		if (sock_handle(wh)) {
			if (len && !accessible(buf,len,0)) return -14;
			return sock_io(arg,(char *)buf,len,1);
		}
		if (wh>=PTY_HANDLE) {
			if (len && !accessible(buf,len,0)) return -14;
			long r=pty_io(wh,(void *)buf,len,1,current->fdstate[arg]&FD_NONBLOCK);
			if (r==RETRY_IO && (current->fdstate[arg]&FD_NONBLOCK)) return -11;
			return r;
		}
		if (wh>=PIPE_HANDLE) {
			if (len && !accessible(buf,len,0)) return -14;
			long r=pipe_io(wh,(void *)buf,len,1);
			return r==RETRY_IO && (current->fdstate[arg]&FD_NONBLOCK) ? -11 : r;
		}
		if (wh<0) return -9;
		if (len && !accessible(buf,len,0)) return -14;
		return file_write(wh,(void *)buf,len);
	}
	case 0x100: {
		if (!accessible(buf,16,1)) return -14;
		if (arg!=1 && arg!=4) return -22;
		if (arg==1 && !epoch_valid) return -5;
		int64_t ts[2]={(arg==1 ? epoch : 0)+uptime/100,(uptime%100)*10000000};
		__builtin_memcpy((void *)buf,ts,sizeof(ts));
		return 0;
	}
	case SLEEP:
		if ((uint64_t)arg>0x7fffffff || buf) return -22;
		current->sleeping=arg>0;
		if (arg) { current->wake=uptime+arg; current->state=SLEEPING; }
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
	case ALARM: {
		int32_t left=current->alarm_at-uptime;
		if ((uint64_t)arg>21474836) return -22;
		uint32_t remaining=current->alarm_active && left>0 ? (left+99)/100 : 0;
		current->alarm_active=arg>0;
		current->alarm_every=0;
		current->alarm_at=uptime+(uint32_t)arg*100;
		return remaining;
	}
	case 0x101: {
		int32_t left=current->alarm_at-uptime;
		uint32_t now[2]={current->alarm_active ? left>0 ? left : 1 : 0,current->alarm_active ? current->alarm_every : 0};
		if (len) {
			if (!accessible(len,sizeof(now),1)) return -14;
			__builtin_memcpy((void *)len,now,sizeof(now));
		}
		if (arg<0) return 0;
		if (arg>0x7fffffff || buf>0x7fffffff) return -22;
		current->alarm_active=arg>0;
		current->alarm_at=uptime+arg;
		current->alarm_every=buf;
		return 0;
	}
	case GETPID: return current->pid;
	case GETPPID: return current->parent;
	case GETPGID: case GETSID: case SETPGID: case SETSID: return session_op(nr,arg,buf);
	case MONOTICKS: return uptime;
	case SBRK: return heap_grow(arg);
	case SOCKETCALL: return socketcall(arg,buf,len);
	default: return -38;
	}
}
static void fp_save(unsigned char *p)
{
	if (xsave) asm volatile("xsave64 (%0)" ::"r"(p),"a"(3),"d"(0):"memory");
	else asm volatile("fxsave64 (%0)" ::"r"(p):"memory");
}
static uint64_t table_entry(uint64_t *table) { return table ? (uintptr_t)table|7 : 0; }
static int task_tables(struct task *p)
{
	if (!p->pages) p->pages=(uint64_t *)alloc_table();
	if (!p->stack_pt) p->stack_pt=(uint64_t *)alloc_table();
	return p->pages && p->stack_pt;
}
static void load_tables(uint64_t *pages,uint64_t *stack)
{
	struct cpu *me=this_cpu();
	me->pdpt[1]=table_entry(pages);
	me->stack_directory[(STACK>>21)&511]=table_entry(stack);
	uint64_t cr;
	asm volatile("mov %%cr3,%0; mov %0,%%cr3":"=r"(cr)::"memory");
}
static void switch_to(struct task *p)
{
	this_cpu()->now=p;
	load_tables(p->pages,p->stack_pt);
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
	promise(p->lent); p->lent=0;
}
static void unhold(struct task *p)
{
	for each(q) if (q->heldby==p->pid) {
		q->heldby=0;
		if (q->state==PARKED) ready(q); else q->resume=RUNNABLE;
	}
}
static int fork_task(int lend)
{
	struct task *p=tasks;
	if (next_pid==0x7fffffff) return -11;
	while (p->state!=UNUSED) if (!p->next && !(p->next=alloc_block(sizeof(*p)))) return -12; else p=p->next;
	if (!task_tables(p)) return -12;
	for (unsigned d=0;d<=512;d++) {
		if (d<512 && !current->pages[d]) continue;
		uint64_t base=d==512 ? STACK&~0x1fffffULL : BASE+((uint64_t)d<<21);
		uint64_t *table=d==512 ? current->stack_pt : (void *)(current->pages[d]&FRAME_MASK);
		for (size_t i=0;i<512;i++) if (table[i]) {
			uint64_t *dest=slot(p,base+i*PAGE,1);
			if (!dest || share_page(table[i]&FRAME_MASK,lend)) { clear_pages(p); load_tables(current->pages,current->stack_pt); return -12; }
			if (table[i]&2) table[i]=(table[i]&~2ULL)|SHARED;
			*dest=table[i];
			p->lent+=lend;
		}
	}
	load_tables(current->pages,current->stack_pt);
	for (size_t i=0;i<sizeof(p->fp);i++) p->fp[i]=0;
	fp_save(p->fp);
	p->frame=current->frame; p->frame.ax=0;
	p->sigpending=0; p->sigmask=current->sigmask; p->sigdepth=0;
	for (unsigned i=1;i<32;i++){p->sigaction[i]=current->sigaction[i];}

	p->wake=p->cpu_ticks=p->child_ticks=p->poll_at=0;
	p->status=p->waitstatus=0;
	p->retrying=0;
	p->alarm_at=0; p->alarm_active=0; p->fifo=0; p->tty_active=0; p->jobevent=0; p->didexec=0;
	p->poll_active=p->poll_timed=0;
	p->sleeping=0;
	p->heap=heap_start; p->end=brk; p->tls=current->tls;
	__builtin_memcpy(p->cwd,current->cwd,sizeof(p->cwd));
	__builtin_memcpy(p->cmdline,current->cmdline,sizeof(p->cmdline));
	__builtin_memcpy(p->name,current->name,sizeof(p->name));
	p->pid=next_pid++; p->parent=current->pid;
	for (int i=0;i<NFD;i++) {
		p->fd[i]=current->fd[i];
		p->fdstate[i]=current->fdstate[i];
		reference(slot_fd(i),1);
	}
	p->uid=current->uid; p->gid=current->gid; p->ruid=current->ruid; p->rgid=current->rgid;
	p->suid=current->suid; p->sgid=current->sgid; p->umask=current->umask; p->nice=current->nice;
	p->root=current->root; p->ngroups=current->ngroups;
	__builtin_memcpy(p->groups,current->groups,sizeof(p->groups));
	p->pgid=current->pgid; p->sid=current->sid;
	p->session=current->session; p->jobactive=0; p->cancelled=0; p->forced_exit=0;
	p->heldby=0;
	ready(p);
	if (lend) { current->heldby=p->pid; current->state=PARKED; }
	tracefork(p->pid);
	event(TFORK,p->pid,0,0,0);
	return p->pid;
}
static void run(struct task *p)
{
	struct cpu *me=this_cpu();
	if (me->now->state!=DEAD && me->now->state!=UNUSED) fp_save(me->now->fp);
	me->now->cpu=0;
	switch_to(p);
	if (p==&idle) return;
	p->cpu=me;
	switches++;
	event(TSWITCH,p->pid,0,0,0);
	restore_fp(p->fp);
}
static struct context *schedule(void)
{
	struct cpu *me=this_cpu();
	schedules++;
	again:
	struct task *p=me->last;
	do {
		p=p->next ? p->next : tasks;
		if (p->state!=RUNNABLE || (p->cpu && p->cpu!=me)) continue;
		me->last=p;
		if (p!=current) run(p);
		p->quantum=quantum(p->nice);
		if (p->forced_exit) { retire(p->forced_exit,0); goto again; }
		if (sig_deliver()) goto again;
		return &p->frame;
	} while (p!=me->last);
	if (!task_live(tasks)) fail("init exited");
	if (current!=&idle) run(&idle);
	me->idle=1;
	unsigned busy=0;
	for (unsigned i=0;i<cpu_count;i++) busy+=cpus[i]->now!=&idle;
	if (!busy) storage_commit(2);
	unlock();
	asm volatile("sti; hlt; cli" ::: "memory");
	lock();
	me->idle=0;
	goto again;
}
static void session_exit(void)
{
	if (current->pid!=current->sid) return;
	for (struct pty *p=ptys+1;p<ptys+nptys;p++) if (p->used && p->sid==current->sid) {
		int fg=p->fg;
		p->sid=p->fg=0;
		tty_signal(current->sid,fg,1); tty_signal(current->sid,fg,18);
	}
}
static void retire(int status,int signal)
{
	current->fifo=0;
	for (int i=0;i<NFD;i++) close_fd(i);
	storage_commit(0);
	clear_pages(current);
	unhold(current);
	load_tables(0,0);
	free_page((uintptr_t)current->pages); free_page((uintptr_t)current->stack_pt);
	current->pages=current->stack_pt=0;
	event(TEXIT,current->pid,status,0,0);
	traceend(current->pid);
	current->status=status; current->waitstatus=signal ? signal : (status&255)<<8;
	current->forced_exit=0; current->jobevent=0;
	current->state=DEAD;
	session_exit();
	for each(p) if (p!=tasks && p->state!=UNUSED && p->parent==current->pid) {
		p->parent=current!=tasks;
		if (p->state==DEAD && !p->parent) p->state=UNUSED;
		else if (p->state==DEAD) notify_parent(p);
	}
	if (current->parent) notify_parent(current);
	else if (current!=tasks) current->state=UNUSED;
}
static struct context *finish(int status,int signal)
{
	retire(status,signal);
	return schedule();
}
static long wait_task(int pid,uint64_t dest,int extended,unsigned options)
{
	if (options&~7u) return -22;
	if (dest && !accessible(dest,sizeof(int),1)) return -14;
	int any=0;
	for each(p) {
		if (p==tasks || p->state==UNUSED || p->parent!=current->pid || (pid>0 && p->pid!=pid) ||
		    (!pid && p->pgid!=current->pgid) || (pid<-1 && p->pgid!=-(int64_t)pid)) continue;
		any=1;
		if (extended && p->jobevent && (options&(p->jobevent==0xffff ? 4 : 2))) {
			if (dest) *(int *)dest=p->jobevent;
			p->jobevent=0;
			return p->pid;
		}
		if (p->state==DEAD) {
			if (dest) *(int *)dest=extended ? p->waitstatus : p->status;
			current->child_ticks+=p->cpu_ticks+p->child_ticks;
			p->state=UNUSED;
			return p->pid;
		}
	}
	if (!any) return -10;
	if (options&1) return 0;
	current->state=WAITING;
	current->retrying=1;
	current->frame.ip-=2;
	return extended ? WAITX : WAIT;
}
static int replace_image(uint64_t,uint64_t,uint64_t);
static void clock_tick(void)
{
	uptime++;
	for (unsigned i=1;i<cpu_count;i++) if (cpus[i]->now!=&idle) cpu_send(cpus[i]->apic,33);
	device_tick();
	storage_commit(20);
	wakeio();
	for each(p) {
		if (p->state==SLEEPING && uptime>=p->wake) { ready(p); p->sleeping=0; }
		if (p->alarm_active && (int32_t)(uptime-p->alarm_at)>=0) {
			p->alarm_active=p->alarm_every>0;
			p->alarm_at=uptime+p->alarm_every;
			sig_queue(p,14);
		}
	}
	if (!graphics) {
		con_poll();
		framebuffer_flush();
	}
}
static void service(unsigned vector)
{
	random_event(vector);
	if (vector>=64) { msi_deliver(vector-64); timer_ack(); }
	else if (vector<48) timer_ack();
	else { irqs[vector-48]++; netirq(vector-48); line_ack(vector-48); }
	if (vector==32) { irqs[0]++; clock_tick(); }
}
void interrupt(unsigned vector)
{
	lock();
	service(vector);
	unlock();
}
static struct context *handle(const struct context *f)
{
	current->frame=*f;
	if (f->irq) {
		int tick=f->irq==32 || f->irq==33;
		if (tick) current->cpu_ticks++;
		service(f->irq);
		if (tick && current->state==RUNNABLE && !current->forced_exit && current->quantum>1) {
			current->quantum--;
			if (!sig_deliver()) return &current->frame;
		}
		return schedule();
	}
	if (f->ax<NSYS && !current->retrying) { calls[f->ax]++; event(TENTER,f->ax,f->di,f->si,f->dx); }
	if (f->ax!=READ) current->tty_active=0;
	if (f->ax==POLL && current->held) current->held=2;
	else sig_unhold();
	if (f->ax==EXIT) return finish(f->di&255,0);
	long result;
	if (f->ax==FORK) result=fork_task(f->di==1);
	else if (f->ax==EXEC) result=replace_image(f->di,f->si,f->dx);
	else if (f->ax==WAIT || f->ax==WAITX)
		result=wait_task(f->di,f->si,f->ax==WAITX,f->ax==WAITX ? f->dx : 0);
	else if (current->fifo && (f->ax==OPEN || f->ax==OPENMODE || f->ax==ATOP)) result=fifo_resume();
	else result=dispatch(f->ax,f->di,f->si,f->dx);
	if (result==RETRY_IO && f->ax!=SIGRETURN) {
		current->frame.ip-=2; current->state=IO_WAIT; current->retrying=1;
	} else {
		current->frame.ax=result;
		if (current->held==2) sig_unhold();
		if (current->state==RUNNABLE) { current->retrying=0; event(TRETURN,f->ax,result,0,0); }
	}
	if ((current->sigpending&~current->sigmask) &&
	    (current->state==SLEEPING || current->state==IO_WAIT || current->state==WAITING)) current->state=RUNNABLE;
	if (current->state==RUNNABLE && current->forced_exit) return finish(current->forced_exit,0);
	if (current->state==RUNNABLE && sig_deliver()) return schedule();
	return current->state==RUNNABLE ? &current->frame : schedule();
}
struct context *handle_context(const struct context *f)
{
	lock();
	struct context *next=handle(f);
	unlock();
	return next;
}
struct context *exception(struct context *f,uint64_t error)
{
	uint64_t addr;
	asm volatile("mov %%cr2,%0" : "=r"(addr));
	int user=(f->cs&3)==3;
	if (user) lock();
	if (user && f->irq==14 && ((error&3)==3 ? own_page(addr&-PAGE) : !(error&1) && addr>=STACK && addr<TOP && new_page(addr&-PAGE))) { unlock(); return f; }
	put("exception vector="); hex(f->irq); put(" rip="); hex(f->ip);
	put(" error="); hex(error); put(" cr2="); hex(addr); put(" cs="); hex(f->cs); put(" fl="); hex(f->flags);
	uint64_t c0,c4; asm volatile("mov %%cr0,%0":"=r"(c0)); asm volatile("mov %%cr4,%0":"=r"(c4));
	put(" cr0="); hex(c0); put(" cr4="); hex(c4); put("\n");
	if (user) {
		f=finish(current==tasks ? 256+f->irq : 128+11,11);
		unlock();
		return f;
	}
	fail("kernel exception");
}
static int within(uint64_t off, uint64_t n, size_t size) { return off <= size && n <= size-off; }
#define MAX_ARGS 2048
static struct {
	unsigned count[2],used;
	unsigned at[2][MAX_ARGS];
	char text[128*1024];
} args;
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
	if (!k) args.used=0;
	if (!vec) return 0;
	for (unsigned i=0;i<=MAX_ARGS;i++) {
		if (!accessible(vec,8,0)) return -14;
		uint64_t addr;
		__builtin_memcpy(&addr,(void *)vec,8);
		if (!addr) return 0;
		if (i==MAX_ARGS) return -7;
		int rc=user_string(addr,args.text+args.used,sizeof(args.text)-args.used);
		if (rc) return rc;
		args.at[k][args.count[k]++]=args.used; vec+=8;
		while (args.text[args.used++]);
	}
	return -7;
}
static int load(long fd)
{
	static union { Elf64_Ehdr header; unsigned char byte[PAGE]; } image;
	const Elf64_Ehdr *h = &image.header;
	size_t size = file_seek(fd,0,2);
	long got = file_seek(fd,0,0) ? -5 : file_read(fd,&image,sizeof(image));
	if (got < (long)sizeof(*h)) return -8;
	const unsigned char ident[] = {0x7f,'E','L','F',2,1,1,ELFOSABI_STANDALONE,1};
	for (size_t i = 0; i < sizeof(ident); i++) if (ident[i] != h->e_ident[i]) return -8;
	if (h->e_machine != EM_X86_64 || h->e_type != ET_EXEC || h->e_version != 1 ||
	    h->e_ehsize != sizeof(*h) || h->e_phentsize != sizeof(Elf64_Phdr) ||
	    !within(h->e_phoff,h->e_phnum*sizeof(Elf64_Phdr),got)) return -8;
	const Elf64_Phdr *ph = (void *)(image.byte+h->e_phoff);
	int entry = 0;
	heap_start = BASE;
	uint64_t tls = 0, tlsfile = 0, tlsmem = 0, tlsalign = 1;
	for (size_t i = 0; i < h->e_phnum; i++) {
		Elf64_Phdr p = ph[i];
		if (p.p_type == PT_DYNAMIC || p.p_type == PT_INTERP) return -8;
		if (p.p_type != PT_LOAD && p.p_type != PT_TLS) continue;
		if (!within(p.p_offset,p.p_filesz,size) || p.p_filesz > p.p_memsz ||
		    (p.p_align > 1 && ((p.p_align & (p.p_align-1)) ||
		    (p.p_type == PT_LOAD && ((p.p_offset^p.p_vaddr)&(p.p_align-1)))))) return -8;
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
		if (file_seek(fd,p.p_offset,0)<0 || file_read(fd,(void *)p.p_vaddr,p.p_filesz)!=(long)p.p_filesz) return -5;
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
	if (tlsfile && (file_seek(fd,tls,0)<0 || file_read(fd,(void *)heap_start,tlsfile)!=(long)tlsfile)) return -5;
	*(uint64_t *)tp = tp;
	current->tls=tp;
	msr(0xc0000100,tp);
	brk = heap_start += PAGE;
	uint64_t text=TOP-args.used,sp=(text-(args.count[0]+args.count[1]+5)*8)&~15ULL;
	if (!accessible(sp,TOP-sp,1)) return -12;
	__builtin_memcpy((void *)text,args.text,args.used);
	uint64_t *v=(void *)sp;
	*v++=args.count[0];
	for (unsigned k=0;k<2;k++) {
		for (unsigned i=0;i<args.count[k];i++) *v++=text+args.at[k][i];
		*v++=0;
	}
	*v++=0; *v=0;
	size_t used=0;
	for (unsigned i=0;i<args.count[0] && used<sizeof(current->cmdline)-1;i++) {
		if (i) current->cmdline[used++]=' ';
		const char *arg=args.text+args.at[0][i];
		while (*arg && used<sizeof(current->cmdline)-1) current->cmdline[used++]=*arg++;
	}
	current->cmdline[used]=0;
	const char *leaf=args.count[0] ? args.text : "";
	for (const char *s=leaf;*s;s++) if (*s=='/') leaf=s+1;
	copy(current->name,leaf,sizeof(current->name));
	current->frame=(struct context){.ip=h->e_entry,.sp=sp,.cs=35,.ss=27,.flags=0x202};
	return 0;
}
static struct mxstatx program_file;
static long open_program(const char *path)
{
	struct mxtime times[3];
	long fd=file_open_exec(path);
	if (fd<0) return fd;
	int rc=!file_executable(fd) ? -13 : file_statx(fd,&program_file,times) ? -8 : 0;
	if (!rc) return fd;
	file_close(fd);
	return rc;
}
static int run_init(void)
{
	static const char name[]="init";
	long fd=open_program("/bin/init");
	if (fd<0) return fd;
	current->cwd[0]='/'; current->cwd[1]=0; current->state=RUNNABLE;
	current->pid=current->pgid=current->sid=1; current->parent=0; current->forced_exit=0;
	for (int i=0;i<3;i++) { current->fd[i]=i+1; current->fdstate[i]=i ? WR : RD; }
	args.count[0]=1; args.used=sizeof(name);
	__builtin_memcpy(args.text,name,sizeof(name));
	int rc=load(fd);
	file_close(fd);
	if (rc) return rc;
	reset_fp();
	current->cpu=this_cpu();
	unlock();
	resume(&current->frame);
}
static int replace_image(uint64_t pathname,uint64_t argv,uint64_t env)
{
	static struct task temp;
	char path[192];
	int rc=user_path(pathname,path);
	if (!rc) rc=copy_args(argv,0);
	if (!rc) rc=copy_args(env,1);
	if (rc) return rc;
	long fd=open_program(path);
	if (fd<0) return fd;
	struct task *old=current;
	if (!task_tables(&temp)) { file_close(fd); return -12; }
	switch_to(&temp);
	rc=load(fd);
	file_close(fd);
	if (!rc) {
		clear_pages(old);
		unhold(old);
		uint64_t *pages=old->pages,*stack=old->stack_pt;
		old->pages=temp.pages; old->stack_pt=temp.stack_pt;
		temp.pages=pages; temp.stack_pt=stack;
		old->heap=temp.heap; old->end=temp.end; old->tls=temp.tls; old->frame=temp.frame;
		__builtin_memcpy(old->cmdline,temp.cmdline,sizeof(old->cmdline));
		__builtin_memcpy(old->name,temp.name,sizeof(old->name));
		for (unsigned i=1;i<32;i++) if (old->sigaction[i].handler>1) old->sigaction[i]=(struct sigact){0};
		old->sigdepth=0; old->didexec=1;
		if (program_file.st.mode&04000) old->uid=program_file.uid;
		if (program_file.st.mode&02000) old->gid=program_file.gid;
		old->suid=old->uid; old->sgid=old->gid;
		reset_fp();
	} else clear_pages(&temp);
	switch_to(old);
	if (!rc) for (int fd=0;fd<NFD;fd++)
		if (old->fdstate[fd]&FD_CLOEXEC) close_fd(fd);
	return rc;
}
void run_userspace(void)
{
	boot_cpu.now=tasks;
	setup();
	console_open();
	if (!task_tables(tasks)) fail("out of memory");
	switch_to(tasks);
	epoch_valid=rtcepoch(&epoch)==0;
	if (!timer_start()) fail("PIT routing unavailable");
	netinit();
	audioinit();
	inputinit();
	int usb=usb_start();
	for (int i=0;usb && !root_found() && i<1000;i++) { usb_poll(); delay(10000); }
	current->root=1; current->uid=current->ruid=current->suid=0;
	current->gid=current->rgid=current->sgid=0;
	if (!mount_boot_root()) fail("no XII root");
	current->umask=022;
	boot_cpu.apic=cpu_apic();
	start_cpus();
	run_init();
	fail("init exited");
}
