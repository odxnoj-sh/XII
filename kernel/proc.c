#include "k.h"
struct proc procs[NP], *cur;
uint ticks, irqs[16], calls[NSYS], switches, uptime_seconds;
static uint second_ticks;
static int nextpid = 1;
static char args[2][MAXARG][MAXSTR];
static int argc[2];
struct elf {
	uchar ident[16];
	ushort type, machine;
	uint ver, entry, ph, sh, flags;
	ushort eh, pe, pn, se, sn, si;
};
struct phdr {
	uint type, off, va, pa, filesz, memsz, flags, align;
};
static char *phys(struct proc *p, uint va)
{
	return (char *)(userpte(p,(va-BASE)/PAGE) & ~4095u) + (va % PAGE);
}

static int vector(uint v, int which)
{
	argc[which] = 0;
	if (!v)
		return 0;
	for (int i = 0; i <= MAXARG; i++) {
		if (!valid(v, 4, 0))
			return -1;
		uint s = *(uint *)v;
		v += 4;
		if (!s)
			return 0;
		if (i == MAXARG || ustr(s, args[which][i], MAXSTR) < 0)
			return -1;
		argc[which]++;
	}
	return -1;
}

static int load(struct proc *p, const char *path)
{
	int chars = 0;
	for (int i = 0; i < argc[0]; i++)
		chars += len(args[0][i]) + 1;
	if (chars > (int)sizeof(p->args))
		return -7;
	int id = lookup(path);
	struct elf h;
	struct phdr ph;
	if(id<1)return id;
    if(!executable(id))return -13;
    if (contents(id, 0, &h, sizeof(h)) != sizeof(h)
	    || *(uint *)h.ident != 0x464c457f || h.ident[4] != 1 || h.ident[5] != 1
	    || h.ident[6] != 1 || h.machine != 3 || h.type != 2 || h.ver != 1 || h.eh != sizeof(h)
	    || h.pe != sizeof(ph) || h.pn > 16 || h.ph > 32u*1024*1024)
		return -8;
	static struct proc temp;
	struct proc *t = &temp;
	if (space(t) < 0)
		return -12;
    int error=-8;
	int entry = 0;
	for (int i = 0; i < h.pn; i++) {
		if (contents(id, h.ph + i * sizeof(ph), &ph, sizeof(ph)) != sizeof(ph))
			goto bad;
		if (ph.type == 2 || ph.type == 3)
			goto bad;
		if (ph.type != 1)
			continue;
		if (ph.filesz > ph.memsz
		    || (ph.align > 1
			&& ((ph.align & (ph.align - 1)) || ((ph.va - ph.off) & (ph.align - 1)))))
			goto bad;
		if (!ph.memsz)
			continue;
		if (ph.va < BASE || ph.va >= TOP - 17 * PAGE || ph.memsz > TOP - 17 * PAGE - ph.va
		    || ph.filesz > ph.memsz || ph.off > 32u*1024*1024 || ph.filesz > 32u*1024*1024 - ph.off || (ph.flags & 3) == 3)
			goto bad;
		if (h.entry >= ph.va && h.entry - ph.va < ph.filesz && (ph.flags & 1))
			entry = 1;
		for (uint va = ph.va & ~4095u; va < ph.va + ph.memsz; va += PAGE)
			if (map(t, va, ph.flags & 2) < 0){error=-12;goto bad;}
		for (uint j = 0; j < ph.filesz;) {
			uint va = ph.va + j, m = PAGE - va % PAGE;
			if (m > ph.filesz - j)
				m = ph.filesz - j;
			if (contents(id, ph.off + j, phys(t, va), m) != (int)m)
				goto bad;
			j += m;
		}
	}
	if (!entry)
		goto bad;
	for (uint va = TOP - 16 * PAGE; va < TOP; va += PAGE)
		if (map(t, va, 1) < 0){error=-12;goto bad;}
	uint sp = TOP, ptr[2][MAXARG + 1], vec[2];
	for (int k = 0; k < 2; k++) {
		for (int i = 0; i < argc[k]; i++) {
			int n = len(args[k][i]) + 1;
			sp -= n;
			ptr[k][i] = sp;
			for (int j = 0; j < n; j++)
				*phys(t, sp + j) = args[k][i][j];
		} ptr[k][argc[k]] = 0;
	}
	sp &= ~3u;
	for (int k = 1; k >= 0; k--) {
		for (int i = argc[k]; i >= 0; i--) {
			sp -= 4;
			*(uint *)phys(t, sp) = ptr[k][i];
		} vec[k] = sp;
	}
	sp -= 4;
	*(uint *)phys(t, sp) = vec[1];
	sp -= 4;
	*(uint *)phys(t, sp) = vec[0];
	sp -= 4;
	*(uint *)phys(t, sp) = argc[0];
	activate(0);
	drop(p);
	p->brkbase=BASE;for(int j=0;j<USER_PAGES-17;j++)if(userpte(t,j))p->brkbase=BASE+(j+1)*PAGE;p->brkend=p->brkbase;
	p->pd = t->pd;
	p->pt = t->pt;
	t->pd = t->pt = 0;
	activate(p);
	const char *name = path;
	for (const char *s = path; *s; s++)
		if (*s == '/')
			name = s + 1;
	copy(p->name, name, 32);
	struct buf b = { p->args, 0, sizeof(p->args) - 1 };
	for (int i = 0; i < argc[0]; i++) {
		if (i)
			word(&b, " ");
		word(&b, args[0][i]);
	}
	p->args[b.n] = 0;
	*p->f = (struct frame) {.eip = h.entry,.esp = sp,.cs = 27,.ss = 35,.flags = 0x202,
	    .ds = 35, .es = 35, .fs = 35, .gs = 35 };
	fpreset(p);
	return 0;
      bad:drop(t);
	return error;
}

static struct proc *slot(void)
{
	if (nextpid == 2147483647)
		return 0;
	for (int i = 0; i < NP; i++)
		if (!procs[i].state) {
			struct proc *p = procs + i;
			memset(p, 0, sizeof(*p));
			p->pid = nextpid++;
			if (procdir(p->pid) < 0)
				return 0;
			p->state = RUN;
			p->f = (struct frame *)(p->stack + 1536) - 1;
			return p;
		}
	return 0;
}

static int clone(void)
{
	if(cur->jobactive && cur->cancelled) return -1;
	struct proc *p = slot();
	if (!p)
		return -1;
	if (space(p) < 0)
		goto bad;
	for (int i = 0; i < USER_PAGES; i++)
		if (userpte(cur,i)) {
			if (map(p, BASE + i * PAGE, userpte(cur,i) & 2) < 0)
				goto bad;
			memcpy(phys(p, BASE + i * PAGE), phys(cur, BASE + i * PAGE), PAGE);
		}
	inherit(p, cur);
	p->brkbase=cur->brkbase;p->brkend=cur->brkend;
	p->parent = cur->pid;
	p->nice = cur->nice;
	p->session = cur->session;
	p->pgid = cur->pgid; p->sid = cur->sid; p->umask = cur->umask; p->uid=cur->uid; p->gid=cur->gid;
    p->ruid=cur->ruid;p->rgid=cur->rgid;p->suid=cur->suid;p->sgid=cur->sgid;
    p->ngroups=cur->ngroups;memcpy(p->groups,cur->groups,sizeof(p->groups));
    p->sigmask=cur->sigmask; p->sigdepth=cur->sigdepth;
    memcpy(p->sigaction,cur->sigaction,sizeof(p->sigaction));
    memcpy(p->sigflags,cur->sigflags,sizeof(p->sigflags));
    memcpy(p->sigcontext,cur->sigcontext,sizeof(p->sigcontext));
	fpsave(cur);
	memcpy(p->fp, cur->fp, sizeof(p->fp));
	*p->f = *cur->f;
	p->f->eax = 0;
	copy(p->name, cur->name, 32);
	copy(p->args, cur->args, sizeof(p->args));
	tracefork(p->pid);
	event(TFORK, p->pid, 0, 0, 0);
	return p->pid;
      bad:drop(p);
	unproc(p->pid);
	p->state = UNUSED;
	return -1;
}

void wakeio(void)
{
	for (int i = 0; i < NP; i++)
		if (procs[i].state == BLOCK && procs[i].wakeio)
			procs[i].state = RUN;
}

int retry(void)
{
	if(cur->sigpending&~cur->sigmask)return -4;
	cur->retrying = 1;
	cur->state = BLOCK;
	cur->wakeio = 1;
	cur->f->eip -= 2;
	return cur->f->eax;
}

int retryat(uint until)
{
	if(cur->sigpending&~cur->sigmask)return -4;
	cur->retrying=1;cur->state=BLOCK;cur->wakeio=3;cur->wake=until;cur->f->eip-=2;
	return cur->f->eax;
}

static void signal_queue(struct proc *,int);
static void die(struct proc *p, int rc)
{
	if (p->pid == 1)
		panic("init exited");
	event(TEXIT, p->pid, rc, 0, 0);
	traceend(p->pid);
	p->state = ZOMBIE; p->jobevent=0;
	p->status = rc;
	p->waitstatus = (rc & 255) << 8;
	ptysessionexit(p);
	closeall(p);
	if (p == cur)
		activate(0);
	drop(p);
	for (int i = 0; i < NP; i++)
		if (procs[i].parent == p->pid)
			procs[i].parent = 1;
    for (int i=0;i<NP;i++) {
        if (procs[i].pid==p->parent && procs[i].state && procs[i].state!=ZOMBIE)
            signal_queue(procs+i,17);
    }
	wakeio();
}

/* Each interactive terminal has a session leader. A foreground command
 * and every descendant inherit the session, including orphaned children.
 * Cancel only the selected session, never init or another terminal. */
static int live(struct proc *p){return p->state==RUN||p->state==BLOCK||p->state==STOPPED;}
static int canceljob(struct proc *leader,int closing){
 if(!closing&&!leader->jobactive)return 0;
 int id=leader->pid,rc=closing?143:130;
 if(!closing)leader->cancelled=1;
 for(int i=0;i<NP;i++){
  struct proc *p=procs+i;
  if(p!=leader&&p!=cur&&live(p)&&p->session==id)die(p,rc);
 }
 if(cur!=leader&&live(cur)&&cur->session==id)die(cur,rc);
 if(closing&&live(leader))die(leader,rc);
 return 1;
}
static int jobctl(uint action,uint pid){
 if(action==JOB_REGISTER){
  if(pid>1||(pid==1&&cur->parent!=1))return -1;
  cur->session=cur->pid;cur->consolejob=pid==1;return 0;
 }
 if(action==JOB_BEGIN||action==JOB_END){
  if(cur->session!=cur->pid)return 0;
  if(action==JOB_BEGIN){cur->jobactive=1;cur->cancelled=0;return 0;}
  int rc=cur->cancelled;cur->jobactive=cur->cancelled=0;return rc;
 }
 if(action!=JOB_INTERRUPT&&action!=JOB_CLOSE)return -1;
 for(int i=0;i<NP;i++){
  struct proc *p=procs+i;
  if(p->state&&p->parent==cur->pid&&(uint)p->pid==pid)
   return canceljob(p,action==JOB_CLOSE);
 }
 return -1;
}
/* Run only at a user trap boundary or in the scheduler, never from
 * a nested IRQ while another kernel operation uses the address space. */
int consolejobactive(void){
 if(graphics)return 0;
 for(int i=0;i<NP;i++)if(live(procs+i)&&procs[i].consolejob&&procs[i].jobactive)return 1;
 return 0;
}
static void consolebreak(void){
 if(graphics)return;
 for(int i=0;i<NP;i++){
  struct proc *p=procs+i;
  if(live(p)&&p->consolejob&&p->jobactive){
   serialpoll();if(takebreak())canceljob(p,0);
   return;
  }
 }
}

static int waitchild(int pid, uint dest, int extended, int options)
{
	if (dest && !valid(dest, 4, 1))
		return -1;
	int any = 0;
	for (int i = 0; i < NP; i++) {
		struct proc *p = procs + i;
		if (!p->state || p->parent != cur->pid || (pid > 0 && pid != p->pid) || (pid == 0 && p->pgid != cur->pgid) || (pid < -1 && (uint)p->pgid != 0u-(uint)pid))
			continue;
		any = 1;
        if(extended && p->jobevent && ((p->jobevent==0xffff && (options&4)) || (p->jobevent!=0xffff && (options&2)))) {
            if(dest)*(int*)dest=p->jobevent; p->jobevent=0; return p->pid;
        }
		if (p->state == ZOMBIE) {
			if (dest)
				*(int *)dest = extended ? p->waitstatus : p->status;
			cur->child_ticks += ((unsigned long long)p->ticks_hi << 32 | p->ticks) + p->child_ticks;
			unproc(p->pid);
			p->state = UNUSED;
			return p->pid;
		}
	}
	return any ? ((options&1) ? 0 : retry()) : (extended?-10:-1);
}

void procinit(void)
{
	cur = slot();
	if (!cur)
		panic("init slot");
	cur->pgid = cur->sid = cur->pid;
	cur->umask = 022;
	rootfds(cur);
	argc[0] = 1;
	copy(args[0][0], "/bin/init", MAXSTR);
	if (load(cur, "/bin/init") < 0)
		panic("init ELF");
	kstack((uint)(cur->stack + 1536));
	enter(cur->f);
}

/* Signal contexts stay in kernel memory: user code cannot forge CS, EFLAGS,
 * or privileged registers on sigreturn. Signals 1..31; stop/continue events tracked separately. */
#define SIGBIT(n) (1u << ((n)-1))
#define UNMASKABLE (SIGBIT(9)|SIGBIT(19))
static int signal_default_ignored(int sig){return sig==17||sig==MX_SIGWINCH;}
static int signal_supported(int sig)
{
    return sig>0 && sig<SIGCOUNT;
}
static void signal_queue(struct proc *,int);
#define STOPBITS (SIGBIT(19)|SIGBIT(20)|SIGBIT(21)|SIGBIT(22))
static void jobnotify(struct proc*p)
{
    for(int i=0;i<NP;i++)if(procs[i].state && procs[i].pid==p->parent && procs[i].state!=ZOMBIE)signal_queue(procs+i,17);
    wakeio();
}
static void stopprocess(struct proc*p,int sig)
{
    if(p->pid==1 || p->state==STOPPED || p->state==ZOMBIE)return;
    p->stopped_from=p->state;p->state=STOPPED;p->jobevent=(sig<<8)|127;jobnotify(p);
}
static void signal_queue(struct proc *p,int sig)
{
    if(sig==18){
        p->sigpending&=~STOPBITS;
        if(p->state==STOPPED){p->state=p->stopped_from;
            /* I/O may have become ready while stopped; retry it once. */
            if(p->state==BLOCK && p->retrying)p->state=RUN;
            p->stopped_from=0;p->jobevent=0xffff;jobnotify(p);}
        if(!p->sigaction[sig].handler)return;
    }
    if(STOPBITS&SIGBIT(sig))p->sigpending&=~SIGBIT(18);
    if(sig==19){stopprocess(p,sig);return;}
    if(p->pid==1 && !p->sigaction[sig].handler && sig!=17)return;
    if (sig==9) { die(p,128+sig); p->waitstatus=sig; return; }
    if (p->sigaction[sig].handler==1 || (signal_default_ignored(sig) && !p->sigaction[sig].handler)) return;
    p->sigpending|=SIGBIT(sig);
    if (p->state!=STOPPED && !(p->sigmask&SIGBIT(sig)) && (p->state==BLOCK || p->retrying)) {
        p->state=RUN;
        /* retry() saved the original syscall and rewound INT 80. */
        int restart=0;
        if (p->retrying && p->sigaction[sig].handler>1 && (p->sigflags[sig]&SA_RESTART_K)) {
            uint op=p->f->eax;
            restart=op==READ||op==WRITE||op==WAIT||op==WAITX||op==FLOCK;
        }
        if (p->retrying) { if(!restart)p->f->eip+=2; p->retrying=0; }
        if(!restart){fifo_cancel(p);p->f->eax=(uint)-4;}
        p->wakeio=0;p->poll_active=0;p->tty_read_active=0;
    }
}
void ttysignal_session(int sid,int pgid,int sig)
{
    if(sid<=0||pgid<=0)return;
    for(int i=0;i<NP;i++)if(procs[i].state && procs[i].state!=ZOMBIE && procs[i].pid!=1 && procs[i].sid==sid && procs[i].pgid==pgid)signal_queue(procs+i,sig);
}
void ttysignal(int pgid,int sig){ttysignal_session(1,pgid,sig);}
void pipesignal(void){signal_queue(cur,13);}
static int signal_action_common(int sig,uint in,uint out,int extended)
{
    if (!signal_supported(sig) || sig==9 || sig==19) return -22;
    uint size=sizeof(struct sigaction_k)+(extended?4:0);
    if ((in && !valid(in,size,0)) || (out && !valid(out,size,1))) return -22;
    struct sigaction_k next;uint flags=0;
    if (in) {
        next=*(struct sigaction_k *)in;
        if(extended)flags=*(uint *)(in+sizeof(next));
        if(flags&~7u)return -22;
        if (next.handler>1 && (!valid(next.handler,1,0)||!valid(next.restorer,1,0))) return -22;
        next.mask&=~UNMASKABLE;
    }
    if (out) {*(struct sigaction_k *)out=cur->sigaction[sig];
        if(extended)*(uint *)(out+sizeof(next))=cur->sigflags[sig];}
    if (in) {
        cur->sigaction[sig]=next;cur->sigflags[sig]=flags;
        if (next.handler==1 || (!next.handler && signal_default_ignored(sig))) cur->sigpending&=~SIGBIT(sig);
    }
    return 0;
}
static int signal_action(int sig,uint in,uint out){return signal_action_common(sig,in,out,0);}
static int signal_mask(uint how,uint in,uint out)
{
    if ((in && (!valid(in,4,0)||how>2)) || (out && !valid(out,4,1))) return -22;
    uint next=in?*(uint *)in:0;
    if (out) *(uint *)out=cur->sigmask;
    if (in) {
        if (how==0) cur->sigmask|=next;
        else if (how==1) cur->sigmask&=~next;
        else cur->sigmask=next;
        cur->sigmask&=~UNMASKABLE;
    }
    return 0;
}
static void signal_exec(struct proc *p)
{
    for (int i=1;i<SIGCOUNT;i++) if (p->sigaction[i].handler>1)
        {p->sigaction[i]=(struct sigaction_k){0,0,0};p->sigflags[i]=0;}
    p->sigdepth=0;
}
static int signal_return(void)
{
    if (!cur->sigdepth) return -22;
    struct sigcontext_k *s=cur->sigcontext+--cur->sigdepth;
    *cur->f=s->frame;
    cur->sigmask=s->mask;
    memcpy(cur->fp,s->fp,sizeof(cur->fp));
    fprestore(cur);
    return cur->f->eax;
}
/* Called only with cur's address space and FPU active, before ring-3 return. */
static void signal_deliver(void)
{
    uint ready=cur->sigpending&~cur->sigmask;
    for (int sig=1;sig<SIGCOUNT;sig++) if (ready&SIGBIT(sig)) {
        struct sigaction_k a=cur->sigaction[sig];
        if (a.handler==1 || (!a.handler && signal_default_ignored(sig))) { cur->sigpending&=~SIGBIT(sig); continue; }
        if (!a.handler) { cur->sigpending&=~SIGBIT(sig); if(STOPBITS&SIGBIT(sig)){stopprocess(cur,sig);return;} if(sig==18)continue; die(cur,128+sig); cur->waitstatus=sig; return; }
        if (cur->sigdepth==SIGDEPTH) continue;
        if(cur->retrying){
            uint op=cur->f->eax;
            if(!(cur->sigflags[sig]&SA_RESTART_K) || !(op==READ||op==WRITE||op==WAIT||op==WAITX||op==FLOCK)){
                fifo_cancel(cur);cur->f->eip+=2;cur->f->eax=(uint)-4;cur->poll_active=0;
            }
            cur->retrying=0;cur->wakeio=0;cur->tty_read_active=0;
        }
        uint sp=(cur->f->esp&~3u)-12;
        if (!valid(sp,12,1)||!valid(a.restorer,1,0)||!valid(a.handler,1,0)) {
            die(cur,139);cur->waitstatus=11;return;
        }
        struct sigcontext_k *s=cur->sigcontext+cur->sigdepth++;
        s->frame=*cur->f;s->mask=cur->sigmask;
        fpsave(cur);memcpy(s->fp,cur->fp,sizeof(s->fp));
        uint flags=cur->sigflags[sig];
        cur->sigpending&=~SIGBIT(sig);cur->sigmask|=a.mask;
        if(!(flags&SA_NODEFER_K))cur->sigmask|=SIGBIT(sig);
        if(flags&SA_RESETHAND_K){cur->sigaction[sig]=(struct sigaction_k){0,0,0};cur->sigflags[sig]=0;}
        uint *stack=(uint *)sp;stack[0]=0;stack[1]=sig;stack[2]=a.handler;
        cur->f->esp=sp;cur->f->eip=a.restorer;
        cur->f->flags&=~0x500u; /* clear DF and TF for C handler */
        return;
    }
}
/* Sessions are identifiers only: no controlling-tty or job control yet. */
char hostname[65]="minixel";
static int hostop(uint a,uint b,uint c)
{
    if(c>1)return -22;
    if(c){
        if(cur->uid)return -1;
        if(!b||b>64)return -22;
        if(!valid(a,b,0))return -14;
        const char *s=(void*)a;
        for(uint j=0;j<b;j++)if((uchar)s[j]<33||(uchar)s[j]>126)return -22;
        memcpy(hostname,s,b);hostname[b]=0;return 0;
    }
    uint n=len(hostname)+1;
    if(b<n)return -36;
    if(!valid(a,n,1))return -14;
    memcpy((void*)a,hostname,n);return 0;
}
static struct proc *livepid(int pid)
{
    if (!pid) return cur;
    if (pid < 0) return 0;
    for (int i=0; i<NP; i++)
        if (procs[i].pid==pid && procs[i].state && procs[i].state!=ZOMBIE)
            return procs+i;
    return 0;
}
static int sessionop(int op, int pid, int group)
{
    if (op==SETSID) {
        for (int i=0; i<NP; i++)
            if (procs[i].state && procs[i].pgid==cur->pid) return -1;
        cur->pgid=cur->sid=cur->pid;
        return cur->sid;
    }
    struct proc *p=livepid(pid);
    if (!p) return -1;
    if (op==GETPGID) return p->pgid;
    if (op==GETSID) return p->sid;
    /* A parent may set a direct child's group before the child execs. */
    if (group<0 || p->sid==p->pid || p->sid!=cur->sid) return -1;
    if (p!=cur && (p->parent!=cur->pid || p->didexec)) return -1;
    if (!group || group==p->pid) { p->pgid=p->pid; return 0; }
    for (int i=0; i<NP; i++)
        if (procs[i].state && procs[i].state!=ZOMBIE && procs[i].sid==p->sid && procs[i].pgid==group) {
            p->pgid=group; return 0;
        }
    return -1;
}
static int sigsend(int pid, int sig)
{
    if (sig && !signal_supported(sig)) return -22;
    int found=0, self=0, denied=0;
    for (int i=0; i<NP; i++) {
        struct proc *p=procs+i;
        if (!p->state || p->state==ZOMBIE) continue;
        if (pid>0 && p->pid!=pid) continue;
        if (!pid && p->pgid!=cur->pgid) continue;
        if (pid < -1 && (uint)p->pgid!=0u-(uint)pid) continue;
        if (pid==-1 && (p==cur || p->pid==1)) continue;
        if (sig && p->pid==1) {denied=1;continue;}
        if (cur->uid && cur->uid!=p->ruid && cur->uid!=p->suid && cur->ruid!=p->ruid && cur->ruid!=p->suid && !(sig==18 && cur->sid==p->sid)) {denied=1;continue;}
        found=1;
        if (!sig) continue;
        /* Kill self last: die(cur) drops the active address space. */
        if (p==cur) { self=1; continue; }
        signal_queue(p,sig);
    }
    if (self) signal_queue(cur,sig);
    return found?0:denied?-1:-3;
}
/* No set-ID executable semantics; effective changes are explicitly requested. */
static int credential(int op,uint which,uint id)
{
    if(op==GETCRED){switch(which){case 0:return cur->uid;case 1:return cur->gid;case 2:return cur->ruid;case 3:return cur->rgid;case 4:return cur->suid;case 5:return cur->sgid;default:return -22;}}
    if(which>1 || id>2147483647u)return -22;
    uint *effective=which?&cur->gid:&cur->uid;
    uint *real=which?&cur->rgid:&cur->ruid,*saved=which?&cur->sgid:&cur->suid;
    if(cur->pid==1 && id)return -13;
    if(cur->uid && id!=*real && id!=*saved)return -13;
    if(op==SETCRED && !cur->uid)*real=*saved=id;
    *effective=id;return 0;
}
static int groupop(int op,uint n,uint addr)
{
    if(op==GETGROUPS){
        if(!n)return cur->ngroups;
        if(n<cur->ngroups || (cur->ngroups && !valid(addr,cur->ngroups*4,1)))return -22;
        if(cur->ngroups)memcpy((void *)addr,cur->groups,cur->ngroups*4);
        return cur->ngroups;
    }
    if(cur->uid || cur->pid==1)return -13;
    if(n>NGROUPS || (n && !valid(addr,n*4,0)))return -22;
    uint *ids=(void *)addr;
    for(uint i=0;i<n;i++)if(ids[i]>2147483647u)return -22;
    if(n)memcpy(cur->groups,ids,n*4);
    cur->ngroups=n;return 0;
}
/* Nice values are bounded. Every runnable process still gets a turn.
 * Timer quantum 1..5 ticks, with default 3. Other IRQs may rotate earlier. */
static int quantum(int nice)
{
    return 1 + (19 - nice) / 8;
}
static int priority_match(struct proc *p, uint which, uint who)
{
    if (!p->state || p->state==ZOMBIE) return 0;
    if (which==0) return p->pid==(int)(who?who:(uint)cur->pid);
    if (which==1) return p->pgid==(int)(who?who:(uint)cur->pgid);
    return p->ruid==(who?who:cur->ruid);
}
static int priority_op(int op,uint which,uint who,int value)
{
    if (which>2 || who>2147483647u) return -22;
    if (value < -20) value=-20;
    if (value > 19) value=19;
    int found=0,best=20;
    /* Validate all selected processes before making group changes. */
    for (int i=0;i<NP;i++) {
        struct proc *p=procs+i;
        if (!priority_match(p,which,who)) continue;
        found=1;
        if (p->nice<best) best=p->nice;
        if (op==SETPRIO && cur->uid) {
            if (cur->uid!=p->ruid && cur->uid!=p->uid) return -1;
            if (value<p->nice) return -13;
        }
    }
    if (!found) return -3;
    if (op==GETPRIO) return best+20; /* no collision with negative errno */
    for (int i=0;i<NP;i++) {
        struct proc *p=procs+i;
        if (!priority_match(p,which,who)) continue;
        p->nice=value;
        int q=quantum(value);
        if (p->quantum_left>q) p->quantum_left=q;
    }
    return 0;
}
static int cpu_time(uint dst)
{
    if (!valid(dst,sizeof(struct mxcputime),1)) return -14;
    *(struct mxcputime *)dst=(struct mxcputime){cur->ticks,cur->ticks_hi,
        (uint)cur->child_ticks,(uint)(cur->child_ticks>>32)};
    return 0;
}
static int dispatch(int op, uint a, uint b, uint c)
{
	char path[PATH];
	switch (op) {
	case JOBCTL: return jobctl(a,b);
	case FORK:
		return clone();
	case EXEC:
		if (ustr(a, path, PATH) < 0 || vector(b, 0) < 0 || vector(c, 1) < 0)
			return -1;
		{int r=load(cur,path);if(r<0)return r;}
		closeexec(cur);
        cur->didexec = 1;cur->suid=cur->uid;cur->sgid=cur->gid;
        signal_exec(cur);
		event(TEXEC, 0, 0, 0, 0);
		return 0;
	case SBRK:return grow((int)a);
	case MONOTICKS:return ticks;
	case GETPRIO: case SETPRIO:return priority_op(op,a,b,(int)c);
	case CPUTIME:return cpu_time(a);
    case GETENTROPY:return hwentropy(a,b);
    case SOCKETCALL:return socketcall(a,b,c);
    case HOSTNAME:return hostop(a,b,c);
    case CHROOT: case MKFIFO:return fsop(op,a,b,c);
	case FSTAT: case READDIRX: case DIRREWIND: case RENAME:
	case LSEEK:return fsop(op,a,b,c);
	case GETPID:
		return cur->pid;
	case EXIT:
		die(cur, a & 255);
		return 0;
	case WAIT:
        if ((int)a<=0 && (int)a!=-1) return -1;
		return waitchild(a, b, 0, 0);
    case WAITX:
        if (c&~7u) return -1;
        return waitchild(a,b,1,c);
    case GETCRED: case SETCRED: case SETEID: return credential(op,a,b);
    case GETGROUPS: case SETGROUPS: return groupop(op,a,b);
    case TTYGET: case TTYSET: case TTYGETPGRP: case TTYSETPGRP:
    case STATX: case FSTATX: case CHOWN: case ACCESSX: case UTIMENS: case FUTIMENS: return fsop(op,a,b,c);
    case GETPPID: return cur->parent;
    case GETPGID: case GETSID: case SETPGID: case SETSID: return sessionop(op,a,b);
    case SIGSEND: return sigsend(a,b);
    case SIGACTION: return signal_action(a,b,c);
    case SIGACTIONX: return signal_action_common(a,b,c,1);
    case SIGMASK: return signal_mask(a,b,c);
    case SIGPENDING: if (!valid(a,4,1)) return -22; *(uint *)a=cur->sigpending; return 0;
    case SIGRETURN: return signal_return();
    case ALARM: {
        if (a>21474836u) return -22;
        uint remaining=cur->alarm_active && (int)(cur->alarm_at-ticks)>0 ? (cur->alarm_at-ticks+99)/100 : 0;
        cur->alarm_active=!!a;cur->alarm_at=ticks+a*100;return remaining;
    }
    case UMASK: { uint old=cur->umask; cur->umask=a&0777; return old; }
    case OPENMODE: case MKDIRMODE: case GETFL: case FCTL: case FLOCK: case POLL: case FTRUNCATE: case FCHMOD: case PTYOPEN: case TTYNAME: case PTYWIN: return fsop(op,a,b,c);
	case SLEEP:
		if (a > 0x7fffffff || b > 1)
			return -1;
		cur->wake = ticks + a;
        /* Optional interruptible idle: wake on pipe/input IRQ or timeout. */
        cur->wakeio = b==1 ? 3 : 0;
        cur->state = a && !(b==1&&(inputready(3)||inputready(7))) ? BLOCK : RUN;
		return 0;
	case KILL:
		for (int i = 0; i < NP; i++)
			if (a > 1 && procs[i].state && procs[i].state != ZOMBIE
			    && (uint)procs[i].pid == a && (!cur->uid || cur->uid==procs[i].ruid || cur->uid==procs[i].suid || cur->ruid==procs[i].ruid || cur->ruid==procs[i].suid)) {
				die(procs + i, 143);
                procs[i].waitstatus = 15;
				return 0;
			}
		return -1;
	case READ: case WRITE: case OPEN: case CLOSE: case PIPE: case DUP:
	case CHDIR: case GETCWD: case STAT: case MKDIR: case UNLINK: case LINK:
    case SYMLINK: case READLINK: case LSTATX: case ATOP:
	case READDIR: case CHMOD: case RMDIR: case ISATTY: case READY:
		return fsop(op, a, b, c);
	default:
		return -1;
	}
}

extern void keyirq(void);
struct frame *trap(struct frame *f)
{
	uint v = f->vector;
    /* IRQ callbacks may inspect the current user frame. Never publish a kernel frame. */
    if((f->cs&3)==3 && cur && cur->state==RUN)cur->f=f;
	if (v >= 32 && v < 48) {
		irqs[v - 32]++;
		event(TIRQ, v - 32, 0, 0, 0);
		if (v == 32) {
			ticks++;
            fsclocktick();
            netpoll();
            serialpoll();
            for (int i=0;i<NP;i++) {
                struct proc *p=procs+i;
                if (p->state && p->state!=ZOMBIE && p->alarm_active && (int)(ticks-p->alarm_at)>=0) {
                    p->alarm_active=0;signal_queue(p,14);
                }
            }
			if (++second_ticks == 100) {
				second_ticks = 0;
				uptime_seconds++;
			}
            /* Recover pending controller bytes even if an IRQ edge was lost. */
            if(kbd_available&&(in(0x64)&1)){keyirq();wakeio();}
			if ((f->cs & 3) == 3 && cur) {
				if (++cur->ticks==0) cur->ticks_hi++;
			}
			for (int i = 0; i < NP; i++)
				if (procs[i].state == BLOCK
				    && ((procs[i].wakeio==2 && inputready(0)) || (procs[i].wakeio==4 && ((procs[i].poll_timed && (int)(ticks-procs[i].poll_until)>=0) || (inputready(0)||inputready(7)))) || (procs[i].wakeio==5 && (int)(ticks-procs[i].tty_read_until)>=0) || ((procs[i].wakeio==0||procs[i].wakeio==3) && (int)(ticks - procs[i].wake) >= 0)))
					procs[i].state = RUN;
		}
		if (v == 33 || v==44) {
			keyirq();
			wakeio();
		}
		netirq(v - 32);
		if (v >= 40)
			out(0xa0, 32);
		out(0x20, 32);
		if ((f->cs & 3) == 0)
			return f;
	}
	/* A supervisor exception must never replace the saved user frame. */
	if ((f->cs & 3) != 3)
		panictrap(f);
	if (!cur || cur->state != RUN)
		panic("trap without runnable process");
	cur->f = f;
	if(v>=32&&v<48)consolebreak();
	if(v==32 && cur->state==RUN && cur->quantum_left>1) {
		cur->quantum_left--;
		signal_deliver();
		if(cur->state==RUN) return f;
	}
	if (v == 128) {
		uint op = f->eax;
		if (op && op < NSYS) {
			if (!cur->retrying) {
				calls[op]++;
				event(TENTER, op, f->ebx, f->ecx, f->edx);
			}
			cur->retrying = 0;
            if(op!=READ)cur->tty_read_active=0;
			uint ip = f->eip;
			int rc = dispatch(op, f->ebx, f->ecx, f->edx);
			f->eax = rc;
			if (cur->state != ZOMBIE && op != EXIT && !(op == EXEC && !rc)
			    && !(cur->state == BLOCK && cur->wakeio && f->eip == ip - 2))
				event(TRETURN, op, rc, 0, 0);
		} else
			f->eax = -1;
		if (cur->state == RUN) {
            signal_deliver();
            if (cur->state == RUN) return f;
        }
	} else if (v < 32 || v >= 48) {
		uint addr = 0;
		if (v == 14) {
			asm volatile ("mov %%cr2,%0":"=r" (addr));
			event(TFAULT, addr, f->error, f->eip, 0);
		}
		die(cur, 128 + v);
        cur->waitstatus = v==0 || v==16 || v==19 ? 8 : v==6 ? 4 : 11;
	}
	schedules++;int start = cur - procs;
	for (;;) {
        consolebreak();
        int again=0;
		for (int j = 1; j <= NP; j++) {
			struct proc *p = procs + ((start + j) % NP);
			if (p->state == RUN) {
				if (p != cur) {
					event(TSWITCH, p->pid, 0, 0, 0);
					p->switches++;
					switches++;
					if (cur->state != ZOMBIE)
						fpsave(cur);
					fprestore(p);
				}
				cur = p;
				p->quantum_left=quantum(p->nice);
				activate(p);
				kstack((uint)(p->stack + 1536));
				signal_deliver();
                if (cur->state == RUN) return p->f;
                start=cur-procs;again=1;
                break;
			}
		}
        if (again) continue;
		asm volatile ("sti; hlt; cli":::"memory");
	}
}
