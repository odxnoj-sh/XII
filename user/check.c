#include "u.h"
static int fail(const char *s)
{
	put(2, "failed ");
	put(2, s);
	put(2, "\n");
	return 1;
}

static int field(const char *p, const char *k)
{
	char b[2048];
	int f = open(p, RD);
	if (f < 0)
		return -1;
	int n = read(f, b, sizeof(b) - 1);
	close(f);
	if (n < 0)
		return -1;
	b[n] = 0;
	for (int i = 0; i < n;) {
		int j = 0;
		while (k[j] && b[i + j] == k[j])
			j++;
		if (!k[j] && b[i + j] == ' ') {
			int x = i + j + 1;
			int e = x;
			while (e < n && b[e] != '\n')
				e++;
			b[e] = 0;
			return integer(b + x);
		}
		while (i < n && b[i++] != '\n');
	}
	return -1;
}

static int path(char *d, int pid, const char *file)
{
	char number[12];
	int i = 11;
	number[i] = 0;
	do {
		number[--i] = '0' + pid % 10;
		pid /= 10;
	} while (pid);
	char dir[48];
	join(dir, 48, "/proc", number + i);
	return join(d, 96, dir, file);
}

static int hasfd(int pid, int fd)
{
	char file[96], b[1024];
	path(file, pid, "fd");
	int f = open(file, RD);
	if (f < 0)
		return 0;
	int n = read(f, b, sizeof(b) - 1);
	close(f);
	if (n < 0)
		return 0;
	b[n] = 0;
	for (int i = 0; i < n;) {
		int value = 0;
		while (b[i] >= '0' && b[i] <= '9')
			value = value * 10 + b[i++] - '0';
		if (value == fd)
			return 1;
		while (i < n && b[i++] != '\n');
	}
	return 0;
}

static int countfd(int fds)
{
	int x = open("/dev/null", RD);
	if (x < 0)
		return -1;
	int r = dup(x, fds);
	close(x);
	return r;
}

static volatile int private = 91;
static int heapcheck(void);
static int capacitycheck(void);
static int stablecheck(void);
static int lendcheck(void);
int main(int ac, char **av)
{
    if(ac==2&&eq(av[1],"capacity")){if(capacitycheck())return fail("capacity regression");put(1,"capacity guest checks passed\n");return 0;}
	if(ac==2&&eq(av[1],"stable")){if(stablecheck())return fail("stability regression");put(1,"syscall boundaries, memory rollback, sparse files, FPU and segment isolation passed\n");return 0;}
	if(ac==2&&eq(av[1],"heap")){if(heapcheck())return fail("heap exhaustion");put(1,"heap and OOM rollback passed\n");return 0;}
	if(ac==2&&eq(av[1],"lend")){if(lendcheck())return fail("vfork");put(1,"vfork from a large program passed\n");return 0;}
	(void)av;
	int pid = S(GETPID, 0, 0, 0), cs;
	asm volatile ("mov %%cs,%0":"=r" (cs));
	if ((cs & 3) != 3)
		return fail("CPL");
	int f = open("/dev/zero", RD);
	char zeros[32];
	if (f < 0 || read(f, zeros, sizeof(zeros)) != 32)
		return fail("zero");
	for (int i = 0; i < 32; i++)
		if (zeros[i])
			return fail("zero contents");
	if (read(f, (char *)0x100000, 1) >= 0 || read(f, (void *)0xfffffff0, 128) >= 0
	    || read(f, (void *)main, 1) >= 0)
		return fail("user buffer validation");
	close(f);
	int p = fork(), s;
	if (!p) {
		private = 19;
		asm volatile ("movl 0x100000,%%eax":::"eax", "memory");
		exit(42);
	}
	if (p < 0 || wait(p, &s) != p || s != 142 || private != 91)
		return fail("kernel page protection");
	p = fork();
	if (!p) {
		asm volatile ("movb $0,(%0)"::"r" (main):"memory");
		exit(42);
	}
	if (p < 0 || wait(p, &s) != p || s != 142)
		return fail("read-only text");
	int before = field("/kern/memory", "allocated");
	int gate[2];
	if (S(PIPE, gate, 0, 0) < 0)
		return fail("pipe");
	p = fork();
	if (!p) {
		close(gate[1]);
		char c;
		int r = read(gate[0], &c, 1);
		exit(r == 1 && c == 'x' ? 37 : 99);
	}
	if (p < 0)
		return fail("fork");
	close(gate[0]);
	char file[96];
	path(file, p, "status");
	int snapshot = open(file, RD);
	struct stat st;
	if (snapshot < 0 || stat(file, &st) < 0 || field("/kern/memory", "allocated") <= before)
		return fail("live allocation");
	if (write(gate[1], "x", 1) != 1)
		return fail("pipe write");
	close(gate[1]);
	if (wait(p, &s) != p || s != 37 || stat(file, &st) == 0)
		return fail("reap");
	char buf[256];
	if (read(snapshot, buf, sizeof(buf)) <= 0)
		return fail("snapshot after reap");
	close(snapshot);
	if (field("/kern/memory", "allocated") != before)
		return fail("frame reclamation");

	if (S(PIPE, gate, 0, 0)<0)
		return fail("ready pipe");


	struct { uint handler, mask, restorer; } ignore = {1, 0, 0};
	if (S(SIGACTION, 13, &ignore, 0) < 0)
		return fail("ignore SIGPIPE");
	if (S(READY,gate[0],RD,0)!=0 || S(READY,gate[1],WR,0)!=1 ||
	    S(READY,gate[0],WR,0)>=0 || S(READY,gate[1],RD,0)>=0)
		return fail("ready direction");
	char full[4096]={0};
	if (write(gate[1],full,sizeof(full))!=sizeof(full) || S(READY,gate[1],WR,0)!=0)
		return fail("ready full pipe");
	close(gate[0]);
	if (S(READY,gate[1],WR,0)!=1 || write(gate[1],"x",1)>=0)
		return fail("ready broken pipe");
	close(gate[1]);
	if (field("/kern/memory", "allocated") != before)
		return fail("ready pipe reclamation");
	if (hasfd(pid, 19) || countfd(19) != 19 || !hasfd(pid, 19))
		return fail("descriptor inspection");
	close(19);
	if (hasfd(pid, 19))
		return fail("descriptor close");
	int t0 = field("/kern/scheduler", "switches"), i0 = field("/kern/interrupts", "irq0"), sc =
	    field("/kern/syscalls", "getpid");
	S(GETPID, 0, 0, 0);
	p = fork();
	if (!p) {
		for (;;)
			asm volatile ("pause");
	}
	if (p < 0)
		return fail("preemption fork");
	S(SLEEP, 6, 0, 0);
	path(file, p, "stat");
	if (field(file, "cpu_ticks") < 1 || field("/kern/scheduler", "switches") <= t0
	    || field("/kern/interrupts", "irq0") <= i0 || field("/kern/syscalls", "getpid") <= sc)
		return fail("timer preemption");
	if (S(KILL, p, 0, 0) < 0 || wait(p, &s) != p || s != 143)
		return fail("kill");
	char *args[] = { "/tmp/badelf", 0 };
	f = open(args[0], WR | CREATE | TRUNC);
	if (f < 0 || write(f, "ELF", 3) != 3)
		return fail("ELF test setup");
	close(f);
	S(CHMOD, args[0], 0700, 0);
	if (exec(args[0], args, env) >= 0)
		return fail("invalid ELF");
	S(UNLINK, args[0], 0, 0);
	put(1,
	    "CPL3 protection fork wait allocation reclamation snapshots descriptors preemption kill ELF validation passed\n");
	return 0;
}
static int heapcheck(void){
 uint start=(uint)sbrk(0);if((int)start<0)return 1;
 for(int i=0;i<20;i++){char*p=calloc(33,141);if(!p||p[4096])return 1;p[4096]=42;char*q=realloc(p,9977);if(!q||q[4096]!=42)return 1;free(q);}
 if((uint)sbrk(0)!=start)return 1;int z=open("/dev/zero",RD);
 if(sbrk(4096)==(void*)-1||read(z,(void*)(start+4095),2)>=0||sbrk(-4096)==(void*)-1)return 1;close(z);
 int before=field("/kern/memory","allocated"),gate[2],report[2],release[2],pids[5],n=0;
 if(S(PIPE,gate,0,0)||S(PIPE,report,0,0)||S(PIPE,release,0,0))return 1;
 for(;n<5;n++){int p=fork();if(p<0)break;if(!p){char c;if(read(gate[0],&c,1)!=1)exit(1);while(sbrk(17*4096)!=(void*)-1);uint end=(uint)sbrk(0);c=end+17*4096<=0x43fef000?'x':'v';write(report[1],&c,1);read(release[0],&c,1);exit(0);}pids[n]=p;}
 if(n==0)return 1;write(gate[1],"start",n);int exhausted=0;for(int i=0;i<n;i++){char c;if(read(report[0],&c,1)!=1)return 1;exhausted|=c=='x';}
 write(release[1],"ready",n);for(int i=0;i<n;i++){int s;if(wait(pids[i],&s)!=pids[i]||s)return 1;}for(int i=0;i<2;i++){close(gate[i]);close(report[i]);close(release[i]);}
 return !exhausted||field("/kern/memory","allocated")!=before;
}

static int stablecheck(void)
{

	uint start = (uint)sbrk(0);
	int f = open("/dev/zero", RD), s, before;
	char b[16];
	if (f < 0 || start < 0x40000000u || start >= 0x44000000u)
		return fail("stable: check.c test block line 226");
	if (read(f, (void *)0, 0) != 0) return fail("stable boundary 1: read(f, (void *)0, 0) != 0");
	if (read(f, (void *)0, 1) >= 0) return fail("stable boundary 2: read(f, (void *)0, 1) >= 0");
	if (read(f, (void *)0x43ffffffu, 2) >= 0) return fail("stable boundary 3: read(f, (void *)0x43ffffffu, 2) >= 0");
	if (S(0,0,0,0) >= 0) return fail("stable boundary 4: S(0,0,0,0) >= 0");
	if (S(-1,0,0,0) >= 0) return fail("stable boundary 5: S(-1,0,0,0) >= 0");
	if (S(OPEN,0,RD,0) >= 0) return fail("stable boundary 6: S(OPEN,0,RD,0) >= 0");
	if (S(STAT,"/",0,0) >= 0) return fail("stable boundary 7: S(STAT,\"/\",0,0) >= 0");
	if (S(GETCWD,0,16,0) >= 0) return fail("stable boundary 8: S(GETCWD,0,16,0) >= 0");
	if (S(PIPE,0,0,0) >= 0) return fail("stable boundary 9: S(PIPE,0,0,0) >= 0");
	if (S(DUP,f,64,0) >= 0) return fail("stable boundary 10: S(DUP,f,64,0) >= 0");
	if (S(READY,f,3,0) >= 0) return fail("stable boundary 11: S(READY,f,3,0) >= 0");
	if (S(KILL,1,0,0) >= 0) return fail("stable boundary 12: S(KILL,1,0,0) >= 0");
	if (S(SLEEP,0x80000000u,0,0) >= 0) return fail("stable boundary 13: S(SLEEP,0x80000000u,0,0) >= 0");
	if (S(SLEEP,1,2,0) >= 0) return fail("stable boundary 14: S(SLEEP,1,2,0) >= 0");
	if (S(CLOSE,0xffffffffu,0,0) >= 0) return fail("stable boundary 15: S(CLOSE,0xffffffffu,0,0) >= 0");
	if (S(READDIR,f,b,0) >= 0) return fail("stable boundary 16: S(READDIR,f,b,0) >= 0");
	if (S(DUP,f,63,0) != 63) return fail("stable: last valid descriptor");
	if (close(63) < 0) return fail("stable: close last descriptor");
	if (sbrk(1) == (void *)-1 || sbrk(1) == (void *)-1)
		return fail("stable: check.c test block line 246");
	((char *)start)[1] = 99;
	if (sbrk(-1) == (void *)-1 || sbrk(1) == (void *)-1 ||
	    ((char *)start)[1] || sbrk(-2) == (void *)-1 ||
	    (uint)sbrk(0) != start || sbrk(-1) != (void *)-1)
		return fail("stable: check.c test block line 251");
	close(f);
	before = field("/kern/memory", "allocated");

	const char *path = "/tmp/stable-file";
	f = open(path, RW|CREATE|TRUNC);
	if (f < 0 || write(f,"0123456789",10) != 10)
		return fail("stable: check.c test block line 258");
	int g = open(path, WR|TRUNC);
	if (g < 0 || close(g) < 0 || write(f,"X",1) != 1 || close(f) < 0)
		return fail("stable: check.c test block line 261");
	f = open(path,RD);
	if (f < 0 || read(f,b,11) != 11 || b[10] != 'X')
		return fail("stable: check.c test block line 264");
	for (int i=0;i<10;i++) if (b[i]) return fail("stable: check.c test block line 265");
	close(f);
	if (S(UNLINK,path,0,0) < 0)
		return fail("stable: check.c test block line 268");

	asm volatile ("fld1":::"memory");
	int p = fork();
	if (!p) {
		asm volatile ("fld1; faddp":::"memory");
		S(SLEEP,3,0,0);
		int v; asm volatile ("fistpl %0":"=m"(v));
		exit(v==2?0:1);
	}
	if (p < 0) return fail("stable: check.c test block line 278");
	S(SLEEP,6,0,0);
	int v; asm volatile ("fistpl %0":"=m"(v));
	if (v != 1 || wait(p,&s) != p || s) return fail("stable: check.c test block line 281");
	ushort fs, gs;
	asm volatile ("xor %%eax,%%eax; mov %%ax,%%fs; mov %%ax,%%gs":::"eax","memory");
	S(GETPID,0,0,0);
	asm volatile ("mov %%fs,%0; mov %%gs,%1":"=r"(fs),"=r"(gs));
	asm volatile ("mov $35,%%ax; mov %%ax,%%fs; mov %%ax,%%gs":::"eax","memory");
	if (fs || gs) return fail("stable: check.c test block line 287");
	for (int i=0;i<48;i++) {
		p=fork();if(!p)exit(i);
		if(p<0||wait(p,&s)!=p||s!=i)return fail("stable: check.c test block line 290");
	}
	if (field("/kern/memory","allocated") != before) return fail("stable: frame reclamation");
	return 0;
}


static int lendcheck(void)
{
    int size=field("/kern/memory","free")/10*6,status;
    if(size>48*1024*1024)size=48*1024*1024;
    char *p=malloc(size);
    volatile int mine=1;
    if(!p)return 1;
    for(int i=0;i<size;i+=4096)p[i]=1;
    int tight=field("/kern/memory","free")<size,child=fork();
    if(!child)exit(0);
    if(child>0&&wait(child,&status)!=child)return 1;
    if(tight&&child>0)return 1;
    uint start=S(MONOTICKS,0,0,0);
    child=vfork();
    if(!child){char *args[]={"true",0};mine=2;S(SLEEP,10,0,0);exec("/bin/true",args,env);exit(1);}
    if(child<0||mine!=1||(uint)S(MONOTICKS,0,0,0)-start<10||wait(child,&status)!=child||status)return 1;
    child=vfork();
    if(!child)exit(7);
    if(wait(child,&status)!=child||status!=7)return 1;
    for(int i=0;i<size;i+=4096)p[i]=2;
    free(p);
    return 0;
}
static int capacitycheck(void)
{
    const uint bytes=8u*1024*1024, maxfile=32u*1024*1024;
    int before=field("/kern/memory","allocated"), fd=-1, owned=0, rc=1;
    char name[96];struct stat st;
    if(path(name,S(GETPID,0,0,0),"capacity")<0)return 1;

    name[1]='t';name[2]='m';name[3]='p';
    for(int i=4;;i++){name[i]=name[i+1];if(!name[i])break;}

    for(int i=5;name[i];i++)if(name[i]=='/')name[i]='-';
    if(stat(name,&st)==0)return 1;
    char *p=malloc(bytes);
    if(!p)goto done;
    for(uint i=0;i<bytes;i+=4096)p[i]=(char)(i/4096);
    for(uint i=0;i<bytes;i+=4096)if((unsigned char)p[i]!=(unsigned char)(i/4096))goto done;
    fd=open("/dev/zero",RD);
    if(fd<0||read(fd,p,bytes)!=(int)bytes)goto done;
    close(fd);fd=-1;
    for(uint i=0;i<bytes;i+=4096)if(p[i])goto done;
    p[bytes-1]='Z';
    char *tail=sbrk(16);
    int child=fork(), status;
    if(!child){char *next=sbrk(16);exit(next!=tail+16||next[0]||next[15]);}
    if(child<0||wait(child,&status)!=child||status)goto done;
    sbrk(-16);
    child=fork();
    if(child==0){if(p[bytes-1]!='Z')exit(1);p[bytes-1]='X';exit(0);}
    if(child<0||wait(child,&status)!=child||status||p[bytes-1]!='Z')goto done;
    int gate[2],full=field("/kern/memory","allocated");
    if(S(PIPE,gate,0,0)<0)goto done;
    child=fork();
    if(child==0){char c;close(gate[1]);exit(field("/kern/memory","allocated")>full+256*1024||read(gate[0],&c,1)!=1||p[4096]||p[bytes-1]!='Z');}
    p[4096]='P';p[bytes-1]='P';
    write(gate[1],"x",1);close(gate[0]);close(gate[1]);
    if(child<0||wait(child,&status)!=child||status||p[4096]!='P'||p[bytes-1]!='P')goto done;
    fd=open(name,RW|CREATE);
    if(fd<0)goto done;
    owned=1;
    for(uint i=0;i<512*1024;i++)p[i]=(char)i;
    if(write(fd,p,512*1024)!=512*1024)goto done;
    if(S(LSEEK,fd,128*1024-1,0)!=128*1024-1||read(fd,p,2)!=2||(uchar)p[0]!=255||p[1]!=0)goto done;
    if(S(LSEEK,fd,maxfile-1,0)!=(int)(maxfile-1)||write(fd,"Z",1)!=1)goto done;
    if(stat(name,&st)<0||st.size!=(int)maxfile)goto done;
    if(S(LSEEK,fd,1,1)>=0||write(fd,"X",1)>=0)goto done;
    if(S(LSEEK,fd,maxfile-2,0)!=(int)(maxfile-2)||read(fd,p,4)!=2||p[0]||p[1]!='Z'||read(fd,p,1)!=0)goto done;
    if(S(LSEEK,fd,-1,0)>=0||S(LSEEK,fd,0,3)>=0)goto done;
    rc=0;
 done:
    if(fd>=0)close(fd);
    if(owned&&S(UNLINK,name,0,0)<0)rc=1;
    if(p)free(p);
    if(before<0||field("/kern/memory","allocated")!=before)rc=1;
    return rc;
}
