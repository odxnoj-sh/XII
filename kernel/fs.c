#include "k.h"
#include "kernel/minixfs.h"
#define NN 1024
#define ND 1400
#define NMAX 32768
#define EMAX 32768
#define PAGES 8192u
#define DIRECT 32u
#define INDIRECT 8u
struct inode {
	int type, mode, links, refs, aux, pid, size;
    uint uid, gid, diskino, disklinks;
    struct mxtime time[3];
	const uchar *rom;
	uint romsize;
	uchar *pages[DIRECT];
	uchar **indirect[INDIRECT];
};
struct dent {
	int ino, dir;
	char name[61];
};
struct file {
	int refs, node, flags, pos, size, slot, lock;
	char *snap;
};
#define NCHUNK (PAGE/sizeof(struct inode))
#define ECHUNK (PAGE/sizeof(struct dent))
static struct inode nodes[NN];
static struct dent names[ND];
static struct inode *nodechunks[(NMAX-NN+NCHUNK-1)/NCHUNK];
static struct dent *namechunks[(EMAX-ND+ECHUNK-1)/ECHUNK];
static uint nodecap=NN,namecap=ND;
static struct inode *nodeat(uint i){return i<NN?nodes+i:nodechunks[(i-NN)/NCHUNK]+(i-NN)%NCHUNK;}
static struct dent *nameat(uint i){return i<ND?names+i:namechunks[(i-ND)/ECHUNK]+(i-ND)%ECHUNK;}
#define NODE(i) (*nodeat(i))
#define ENT(i) (*nameat(i))
static int grownodes(void)
{
    if(nodecap>=NMAX)return -1;
    uint c=(nodecap-NN)/NCHUNK;
    if(!nodechunks[c]){void *p=page();if(!p)return -1;nodechunks[c]=p;}
    nodecap+=NCHUNK;
    return 0;
}
static int grownames(void)
{
    if(namecap>=EMAX)return -1;
    uint c=(namecap-ND)/ECHUNK;
    if(!namechunks[c]){void *p=page();if(!p)return -1;namechunks[c]=p;}
    namecap+=ECHUNK;
    return 0;
}
static uint nodehint=2;
static int newnode(void)
{
    for(uint pass=0;pass<2;pass++){
        uint start=pass?2:nodehint,stop=pass?nodehint:nodecap;
        for(uint i=start;i<stop;i++)
            if(!nodeat(i)->type){nodehint=i+1;return i;}
    }
    if(grownodes()<0)return -1;
    uint i=nodecap-NCHUNK;
    while(i<nodecap&&nodeat(i)->type)i++;
    if(i==nodecap)return -1;
    nodehint=i+1;
    return i;
}
static struct file files[NOPEN];
static int (*diskcontents)(uint,uint,void *,uint);
static int diskwritable, diskfault;
static int (*diskwrite)(int,uint,const void *,uint);
static int (*diskresize)(int,uint);
static int (*diskcreate)(int,const char *,int,int,const char *);
static int (*diskremove)(int,int,int,const char *);
static int (*disklink)(int,int,const char *);
static int (*diskmove)(int,int,int,int,const char *,const char *);
static void (*diskcollect)(int);
static int (*diskmeta)(int,uint,uint,uint,const struct mxtime *);



static struct mxtime wall;
static int wall_valid, loading_times;
void fsclocktick(void)
{
    if(!wall_valid)return;
    wall.ns+=10000000u;
    if(wall.ns==1000000000u){wall.ns=0;if(++wall.lo==0)wall.hi++;}
}
static void stamp(struct inode *n,uint mask)
{
    if(loading_times||!wall_valid||n->diskino)return;
    for(int j=0;j<3;j++)if(mask&(1u<<j))n->time[j]=wall;
}
#define NPTY 64
struct ptyqueue { uint head, count; };
struct pty { int node, master, sid, fg, eof; uint ready; struct ptyqueue q[2]; struct mxtermios term; struct mxwinsize win; };
static struct pty ptys[NPTY];
static int procroot, cons, ptsdir;
const char *knames[] =
    { "version", "arch", "hostname", "boot", "cpu", "uptime", "memory", "frames", "scheduler",
"interrupts", "syscalls", "devices", "files", "trace", "tracectl", "storage", "limits", "network", "identity", "tracesummary","rtc","power","heap","pci","partitions",0 };
const char *pnames[] = { "status", "stat", "maps", "fd", "cmdline", 0 };

static int entry(int dir, const char *s)
{
	for (uint i = 0; i < namecap; i++)
		if (ENT(i).ino && ENT(i).dir == dir && eq(ENT(i).name, s))
			return i;
	return -1;
}

static int parent(int dir)
{
	if (dir == 1)
		return 1;
	for (uint i = 0; i < namecap; i++)
		if (ENT(i).ino == dir)
			return ENT(i).dir;
	return NODE(dir).pid ? procroot : 0;
}

static int attach(int dir, int node, const char *s)
{
	if (dir < 1 || (uint)dir >= nodecap || NODE(dir).type != DIR || node < 1 || (uint)node >= nodecap ||
	    !*s || eq(s, ".") || eq(s, "..") || len(s) > 60 || entry(dir, s) >= 0)
		return -1;
	for (uint i = 0;; i++) {
		if (i == namecap && grownames() < 0)
			return -1;
		if (!ENT(i).ino) {
			ENT(i).ino = node;
			ENT(i).dir = dir;
			copy(ENT(i).name, s, sizeof(ENT(i).name));
			NODE(node).links++;
            stamp(nodeat(dir),6);stamp(nodeat(node),4);
			return node;
		}
	}
}

static int create(int dir, const char *s, int typ, int mode, int aux, int pid)
{
	int i = newnode();
	if (i < 0)
		return -1;
	if (attach(dir, i, s) < 0)
		return -1;
	NODE(i).type = typ;
	NODE(i).mode = mode;
	NODE(i).aux = aux;
	NODE(i).pid = pid;
	stamp(nodeat(i),7);
	return i;
}





static uchar *filepage(struct inode *n, uint j)
{
    if (j >= PAGES) return 0;
    if (j < DIRECT) return n->pages[j];
    j -= DIRECT;
    uchar **table = n->indirect[j/1024];
    return table ? table[j%1024] : 0;
}
static int putpage(struct inode *n, uint j, uchar *p)
{
    if (j >= PAGES || !p || filepage(n,j)) return -1;
    if (j < DIRECT) { n->pages[j]=p; return 0; }
    j -= DIRECT;
    uchar **table = n->indirect[j/1024];
    if (!table) {
        table = (void *)page();
        if (!table) return -1;
        n->indirect[j/1024] = table;
    }
    table[j%1024]=p;
    return 0;
}
static void clearpages(struct inode *n)
{
    for (uint j=0;j<DIRECT;j++) if (n->pages[j]) {
        release(n->pages[j]); n->pages[j]=0;
    }
    for (uint i=0;i<INDIRECT;i++) if (n->indirect[i]) {
        uchar **t=n->indirect[i];
        for (uint j=0;j<1024;j++) if(t[j]) release(t[j]);
        release(t); n->indirect[i]=0;
    }
}


static int resizefile(struct inode *n, uint length)
{
    if(n->type!=REG || length>PAGES*PAGE)return -22;
    if(length<(uint)n->size){
        uint keep=(length+PAGE-1)/PAGE;
        for(uint j=keep;j<DIRECT;j++)if(n->pages[j]){release(n->pages[j]);n->pages[j]=0;}
        for(uint i=0;i<INDIRECT;i++)if(n->indirect[i]){
            uchar **t=n->indirect[i];uint occupied=0;
            for(uint j=0;j<1024;j++)if(t[j]){
                if(DIRECT+i*1024+j>=keep){release(t[j]);t[j]=0;}else occupied++;
            }
            if(!occupied){release(t);n->indirect[i]=0;}
        }
        if(length%PAGE){uchar *p=filepage(n,length/PAGE);if(p)memset(p+length%PAGE,0,PAGE-length%PAGE);}
        if(n->romsize>length)n->romsize=length;
        if(!n->romsize)n->rom=0;
    }
    n->size=length;
    return 0;
}
static uint countpages(struct inode *n)
{
    uint k=0;
    for(uint j=0;j<DIRECT;j++) k+=!!n->pages[j];
    for(uint i=0;i<INDIRECT;i++) if(n->indirect[i])
        for(uint j=0;j<1024;j++) k+=!!n->indirect[i][j];
    return k;
}

static void clear(int i)
{
	struct inode *n = nodeat(i);
	clearpages(n);
	n->rom = 0;
	n->romsize = 0;
	n->size = 0;
}

static void collect(int i)
{
	if (!NODE(i).refs && !NODE(i).links) {
        if(NODE(i).diskino && !NODE(i).disklinks && diskcollect)diskcollect(i);
        if(NODE(i).type==PTY)memset(ptys+NODE(i).aux,0,sizeof(struct pty));
		clear(i);
		memset(nodeat(i), 0, sizeof(NODE(i)));
	}
}

static void detach(int e)
{
	int i = ENT(e).ino;
    stamp(nodeat(ENT(e).dir),6);stamp(nodeat(i),4);
	ENT(e).ino = 0;
	NODE(i).links--;
	collect(i);
}



static int permitted(const struct inode *n,uint mask)
{
    uint shift=6;
    if(cur && cur->uid && cur->uid!=n->uid){
        shift=cur->gid==n->gid?3:0;
        for(uint i=0;i<cur->ngroups;i++)if(cur->groups[i]==n->gid){shift=3;break;}
    }
    return (((uint)n->mode>>shift)&mask)==mask;
}

static int mayremove(int dir,int ino)
{
    return !(NODE(dir).mode&01000)||!cur||!cur->uid||cur->uid==NODE(dir).uid||cur->uid==NODE(ino).uid;
}




static int pathroot(void){return cur&&cur->root?cur->root:1;}
static int under(int node,int root)
{
    for(uint j=0;j<nodecap&&node>0&&(uint)node<nodecap;j++){
        if(node==root)return 1;
        if(node==1)break;
        node=parent(node);
    }
    return 0;
}
static int anchor(const char *name)
{
    int e=entry(1,name);return e<0?0:ENT(e).ino;
}
static int walkat(int base,const char *s,int mode,char *last)
{
    char path[PATH],expanded[PATH];int hops=0;
    if(!*s)return -2;
    if(len(s)>=PATH)return -36;
    copy(path,s,PATH);s=path;
    int root=pathroot();int dir=*s=='/'?root:base;
    if(root!=1&&!under(dir,root))return -13;
    while(*s){
        while(*s=='/')s++;
        if(!*s)break;
        char part[61];int n=0;
        while(*s&&*s!='/'){if(n==60)return -36;part[n++]=*s++;}part[n]=0;
        if(dir<1||(uint)dir>=nodecap||NODE(dir).type!=DIR)return -20;
        if(!permitted(nodeat(dir),1))return -13;
        if(mode==1&&!*s){if(eq(part,".")||eq(part,".."))return -22;copy(last,part,61);return dir;}
        if(eq(part,"."))continue;
        if(eq(part,"..")){if(dir==root)continue;dir=parent(dir);if(!dir)return -2;continue;}
        if(dir==procroot&&cur&&eq(part,"self")){struct buf b={part,0,31};num(&b,cur->pid);part[b.n]=0;}
        int e=entry(dir,part);
        if(e<0){if(mode==3&&!*s){copy(last,part,61);return dir;}return -2;}
        int ino=ENT(e).ino;struct inode*nptr=nodeat(ino);
        if(nptr->type==LNK&&(mode!=2||*s)){
            uint n=nptr->size,tail=len(s);
            if(++hops>16)return -40;
            if(!n)return -2;
            if(n>=PATH||n+tail>=PATH)return -36;
            if(contents(ino,0,expanded,n)!=(int)n)return -5;
            memcpy(expanded+n,s,tail+1);
            if(expanded[0]=='/')dir=root;
            memcpy(path,expanded,n+tail+1);s=path;continue;
        }
        if(mode==3&&!*s){copy(last,part,61);return dir;}
        dir=ino;
        if(*s&&NODE(dir).type!=DIR)return -20;
    }
    return mode==1||mode==3?-22:dir;
}
static int walk(const char *s,int wantparent,char *last)
{return walkat(cur?cur->cwd:0,s,wantparent,last);}
int lookup(const char *s){return walk(s,0,0);}
static int newlink(int base,const char *name,const char *target)
{
    char last[61];int d=walkat(base,name,1,last);uint n=len(target);
    if(!n)return -2;
    if(n>=PATH)return -36;
    if(d<1)return d;
    if(NODE(d).diskino&&!diskwritable)return -30;
    if(!permitted(nodeat(d),3))return -13;
    if(entry(d,last)>=0)return -17;
    if(NODE(d).diskino){int r=diskcreate(d,last,LNK,0777,target);return r<0?r:0;}
    int i=create(d,last,LNK,0777,0,0);if(i<0)return -28;
    struct inode *node=nodeat(i);node->pages[0]=(void*)page();
    if(!node->pages[0]){detach(entry(d,last));return -12;}
    memcpy(node->pages[0],target,n);node->size=n;node->uid=cur->uid;node->gid=cur->gid;return 0;
}

static int add(const char *s, int t, int m, int aux)
{
	char last[61];
	int d = walk(s, 1, last);
	return d < 1 ? -1 : create(d, last, t, m, aux, 0);
}

static int protocols[3],connectiondirs[NETSLOTS];
static const char*endpointnames[]={"ctl","data","local","remote","status"};
int netdir(int slot,int kind,int opening){
 if(slot<0||slot>=NETSLOTS||kind<NTCP||kind>NICMP)return -1;
 int parent=protocols[kind-NTCP];char label[2]={(char)('0'+slot),0};
 if(opening){
     int dir=create(parent,label,DIR,0500,0,0);
     if(dir<0)return -1;
     connectiondirs[slot]=dir;NODE(dir).uid=cur->uid;
     for(int j=0;j<NFIELDS;j++){
         int id=create(dir,endpointnames[j],NET,j<2?0600:0400,NEND+slot*NFIELDS+j,0);
         if(id<0){netdir(slot,kind,0);return -1;}
         NODE(id).uid=cur->uid;
     }
     return 0;
 }
 for(uint e=0;e<namecap;e++)if(ENT(e).ino&&ENT(e).dir==connectiondirs[slot])detach(e);
 int e=entry(parent,label);if(e>=0)detach(e);connectiondirs[slot]=0;return 0;
}
void networkfiles(void){
 if(!ethernet)return;
 int root=add("/net",DIR,0555,0),eth=create(root,"ether0",DIR,0555,0,0);
 const char*labels[]={"addr","status","stats","ip","route","dns"};
 for(int i=0;i<6;i++)create(i<3?eth:root,labels[i],NET,i<3?0444:0644,NADDR+i,0);
 create(eth,"type",NET,0444,NTYPE,0);
 for(int i=3;i<6;i++)create(eth,labels[i],NET,0644,NADDR+i,0);
 const char*proto[]={"tcp","udp","icmp"};
 for(int i=0;i<3;i++){protocols[i]=create(root,proto[i],DIR,0555,0,0);create(protocols[i],"clone",NET,0444,NTCP+i,0);}
}

extern uchar _binary_build_root_start[], _binary_build_root_end[];
void fsinit(void)
{
	wall_valid=rtcepoch(&wall.lo)==0;
	NODE(1) = (struct inode) {.type = DIR,.mode = 0755,.links = 1 };
    stamp(nodeat(1),7);
	const char *dirs[] =
	    { "/bin", "/dev", "/etc", "/home", "/kern", "/proc", "/tmp", "/usr", "/usr/share", "/usr/share/fonts",
   "/usr/share/misc", "/usr/share/man", "/usr/include", "/usr/include/sys", "/usr/include/arpa", "/usr/include/netinet", "/usr/include/net", "/usr/lib", "/var", "/var/log", "/var/run", "/etc/cpkg", "/etc/cpkg/keys", "/var/db", "/var/db/cpkg", "/var/cache", "/var/cache/cpkg", "/usr/local", "/usr/local/bin", "/usr/local/lib", "/usr/local/share", 0 };
	for (int i = 0; dirs[i]; i++)
		if (add(dirs[i], DIR, 0755, 0) < 0)
			panic("root directory");
	int dev = lookup("/dev"), kern = lookup("/kern");
    NODE(lookup("/tmp")).mode=01777;
	procroot = lookup("/proc");
    ptsdir=create(dev,"pts",DIR,0555,0,0);if(ptsdir<0)panic("pty directory");
	const char *ds[] = { "cons", "null", "zero", "kbd", "serial", "vga" };
	const int dmode[] = { 0622, 0666, 0666, 0600, 0600, 0200 };
	for (int i = 0; i < 6; i++) {
		if (i == 3 && !kbd_available)
			continue;
		int id = create(dev, ds[i], DEV, dmode[i], i == 5 ? 8 : i, 0);
		if (id < 0)
			panic("root device creation");
		if (!i)
			cons = id;
	}
	if (hasfb && create(dev,"fb",DEV,0600,6,0) < 0)
		panic("framebuffer device creation");
	if (hasmouse && create(dev,"mouse",DEV,0400,7,0) < 0)
		panic("mouse device creation");
	if (hasaudio && create(dev,"audio",DEV,0666,9,0) < 0)
		panic("audio device creation");
	if (hasmic && create(dev,"mic",DEV,0400,10,0) < 0)
		panic("microphone device creation");
	for (int i = 0; knames[i]; i++)
        if (*knames[i])
		if (create(kern, knames[i], INFO, (i == 13 || i == 14 || i == 21) ? 0600 : 0444, i, 0) < 0)
			panic("kernel information file creation");
	NODE(dev).mode = NODE(kern).mode = NODE(procroot).mode = 0555;
	uchar *p = _binary_build_root_start, *end = _binary_build_root_end;
	while (p < end) {
		uint n;
		if (end - p < 68)
			panic("root header");
		memcpy(&n, p, 4);
		if (n > (uint)(end - p - 68) || p[67] || n > PAGES * PAGE)
			panic("root extent");
		int id = add((char *)p + 4, REG, p[5] == 'b' ? 0555 : 0444, 0);
		if (id < 0)
			panic("root path");
		NODE(id).rom = p + 68;
		NODE(id).romsize = n;
		NODE(id).size = n;
		p += 68 + n;
	}
}

int contents(int i, uint off, void *d, uint n)
{
    if(i<1||(uint)i>=nodecap||(NODE(i).type!=REG&&NODE(i).type!=LNK)) return -1;
    struct inode *f=nodeat(i);
    if(off >= (uint)f->size) return 0;
    if(n > (uint)f->size-off) n=f->size-off;
    if(f->diskino)return diskcontents&&!diskfault?diskcontents(f->diskino,off,d,n):-5;
    uint total=n;
    while(n){
        uint j=off/PAGE,k=off%PAGE,m=PAGE-k;
        if(m>n)m=n;
        uchar *p=filepage(f,j);
        if(p)memcpy(d,p+k,m);
        else {
            uint r=f->rom&&off<f->romsize?f->romsize-off:0;
            if(r>m)r=m;
            if(r)memcpy(d,f->rom+off,r);
            memset((char*)d+r,0,m-r);
        }
        off+=m;d=(char*)d+m;n-=m;
    }
    return total;
}


int executable(int i)
{
	return i > 0 && (uint)i < nodecap && NODE(i).type == REG && permitted(nodeat(i),1);
}

static int fdslot(int first)
{
	for (int i = first; i < NF; i++)
		if (cur->fd[i] < 0)
			return i;
	return -1;
}

static int opened(int node, int flags)
{
	int fd = fdslot(0);
	if (fd < 0)
		return -24;
	for (int i = 0; i < NOPEN; i++)
		if (!files[i].refs) {
			struct file *f = &files[i];
			*f = (struct file) {.refs = 1,.node = node,.flags = flags & ~CLOEXEC };
			struct inode *n = nodeat(node);
			if(n->type==NET){f->slot=netopen(n->aux);if(f->slot==-1){f->refs=0;return -1;}}
			if(n->type==DEV&&n->aux==6&&displayopen()<0){f->refs=0;return -1;}
			if(n->type==DEV&&(n->aux==9||n->aux==10)){int r=n->aux==9?audioopen():micopen();if(r<0){f->refs=0;return r;}}
			if (n->type == INFO && n->pid && cur->uid) {
                int allowed=0;for(int j=0;j<NP;j++)if(procs[j].state && procs[j].pid==n->pid && procs[j].uid==cur->uid)allowed=1;
                if(!allowed){f->refs=0;return -1;}
            }
            if (n->type == INFO && (flags & 3) != WR) {
				f->snap = (void *)page();
				if (!f->snap) {
					f->refs = 0;
					return -1;
				}
				f->size = info(n->aux, n->pid, f->snap, PAGE);
			}
			n->refs++;
			cur->fd[fd] = i;
            cur->cloexec &= ~(1ull<<fd);if(flags&CLOEXEC)cur->cloexec|=1ull<<fd;
			return fd;
		}
	return -24;
}

int sockattach(int slot,int flags)
{
    int i=newnode();
    if(i<0)return -23;
    NODE(i).type=SOCK;
    NODE(i).mode=0600;
    NODE(i).uid=cur->uid;
    int fd=opened(i,RW|flags);
    if(fd<0){collect(i);return fd==-1?-23:fd;}
    files[cur->fd[fd]].slot=slot;
    return fd;
}

int sockslot(uint fd,int *flags)
{
    if(fd>=NF||cur->fd[fd]<0)return -9;
    struct file *f=files+cur->fd[fd];
    if(NODE(f->node).type!=SOCK)return -88;
    *flags=f->flags;
    return f->slot;
}

static void shut(struct proc *p, int fd)
{
	int k = p->fd[fd];
	if (k < 0)
		return;
	p->fd[fd] = -1; p->cloexec &= ~(1ull<<fd);
	struct file *f = files + k;
	if (!--f->refs) {
		if (f->snap)
			release(f->snap);
		if(NODE(f->node).type==SOCK)sockclose(f->slot);
		if(NODE(f->node).type==NET)netclose(f->slot);
		if(NODE(f->node).type==DEV&&NODE(f->node).aux==6)displayclose();
		if(NODE(f->node).type==DEV&&NODE(f->node).aux==9)audioclose();
		if(NODE(f->node).type==DEV&&NODE(f->node).aux==10)micclose();
		if(NODE(f->node).type==DEV&&NODE(f->node).aux==3&&(f->flags&3)!=RD)kbdraw(0);
        if(NODE(f->node).type==PTY && f->slot==1){
            struct pty *p=ptys+NODE(f->node).aux;p->master=0;
            if(p->sid){int sid=p->sid,fg=p->fg;p->sid=p->fg=0;ttysignal_session(sid,fg,1);ttysignal_session(sid,fg,18);}
            for(uint j=0;j<namecap;j++)if(ENT(j).ino==f->node&&ENT(j).dir==ptsdir){detach(j);break;}
        }
		NODE(f->node).refs--;
        if(NODE(f->node).type==FIFO&&!NODE(f->node).refs&&NODE(f->node).links){
            clear(f->node);NODE(f->node).aux=0;
        }
        collect(f->node);
	}
	wakeio();
}

void fifo_cancel(struct proc *p)
{
    if(p->fifo_pending){int fd=p->fifo_pending-1;p->fifo_pending=p->fifo_ready=0;shut(p,fd);}
}
static int fifo_peer(int node,int wr)
{
    for(int j=0;j<NOPEN;j++)if(files[j].refs&&files[j].node==node&&
       (wr?(files[j].flags&3)!=WR:(files[j].flags&3)!=RD))return 1;
    return 0;
}
static int fifo_resume(void)
{
    if(cur->fifo_ready){int fd=cur->fifo_pending-1;cur->fifo_pending=cur->fifo_ready=0;return fd;}
    int rc=retry();if(rc==-4)fifo_cancel(cur);return rc;
}
static int fifo_open(int node,int flags)
{
    struct inode*n=nodeat(node);int mode=flags&3;
    if(mode==WR&&(flags&NONBLOCK)&&!fifo_peer(node,1))return -6;
    if(!n->pages[0]){n->pages[0]=(void*)page();if(!n->pages[0])return -12;}
    int fd=opened(node,flags);
    if(fd<0){if(!n->refs){clear(node);n->aux=0;}return fd;}


    for(int j=0;j<NP;j++)if(procs[j].fifo_pending){
        struct proc*p=procs+j;int k=p->fd[p->fifo_pending-1];
        if(k>=0&&files[k].node==node){int m=files[k].flags&3;
            if(mode==RW||m!=mode)p->fifo_ready=1;}
    }
    wakeio();
    if(mode==RW||(flags&NONBLOCK)||fifo_peer(node,mode==WR))return fd;
    cur->fifo_pending=fd+1;cur->fifo_ready=0;return fifo_resume();
}
void rootfds(struct proc *p)
{
	p->cwd = 1;
	NODE(1).refs++;
	for (int i = 0; i < NF; i++)
		p->fd[i] = -1;
	if (opened(cons, RD) != 0 || opened(cons, WR) != 1 || opened(cons, WR) != 2)
		panic("init descriptors");
}

void inherit(struct proc *p, struct proc *q)
{
	p->cwd = q->cwd;p->root=q->root;p->cloexec=q->cloexec;
    if(p->root)NODE(p->root).refs++;
	NODE(p->cwd).refs++;
	for (int i = 0; i < NF; i++) {
		int k = p->fd[i] = q->fd[i];
		if (k >= 0)
			files[k].refs++;
	}
}

void closeexec(struct proc *p){for(int i=0;i<NF;i++)if(p->cloexec&(1ull<<i))shut(p,i);}

void closeall(struct proc *p)
{
	for (int i = 0; i < NF; i++)
		shut(p, i);
	NODE(p->cwd).refs--;
	collect(p->cwd);
	p->cwd = 0;
    if(p->root){int r=p->root;p->root=0;NODE(r).refs--;collect(r);}
    p->fifo_pending=p->fifo_ready=0;
}

void unproc(int pid)
{
	for (int pass = 0; pass < 2; pass++)
		for (uint i = 0; i < namecap; i++) {
			int j = ENT(i).ino;
			if (j && NODE(j).pid == pid && (NODE(j).type == DIR) == pass)
				detach(i);
		}
}

int procdir(int pid)
{
	char s[16] = { 0 };
	struct buf b = { s, 0, 15 };
	num(&b, pid);
	int dir = create(procroot, s, DIR, 0555, 0, pid);
	if (dir < 0)
		return -1;
	for (int i = 0; pnames[i]; i++)
		if (create(dir, pnames[i], INFO, 0400, i, pid) < 0) {
			unproc(pid);
			return -1;
		}
	return 0;
}

static int pipefd(uint a)
{
	if (!valid(a, 8, 1))
		return -1;
	int i=newnode();
	if (i<0)
		return -1;
	struct inode *n = nodeat(i);
	n->type = FIFO;
	n->pages[0] = (void *)page();
	if (!n->pages[0]) {
		n->type = 0;
		return -1;
	}
	int r = opened(i, RD);
	if (r < 0) {
		collect(i);
		return -1;
	}
	int w = opened(i, WR);
	if (w < 0) {
		shut(cur, r);
		return -1;
	}
	((int *)a)[0] = r;
	((int *)a)[1] = w;
	return 0;
}



#define TQ 256
static struct mxtermios term={0,0,0,0,{3,28,8,21,4,1,0,26},115200,115200};
static uchar ttybuf[TQ];
static int ttylen,ttypos,ttyline,ttyeof,ttyfg=1;
static int ttybackground(void){return cur->sid!=1||cur->pgid!=ttyfg;}
static void ttyclear(void){ttylen=ttypos=ttyline=ttyeof=0;}
static void ttyecho(int c){if(term.lflag&TECHO)console(c,0);}
static int ttypump(void)
{
    if(ttyline||ttyeof)return 1;
    if(!(term.lflag&(TCANON|TECHO|TSIG)))return inputready(0);
    for(int j=0;j<TQ;j++){
        int c=input(0);if(c<0)break;
        if(term.lflag&TSIG){int sig=0;if(term.cc[0]&&c==term.cc[0])sig=2;else if(term.cc[1]&&c==term.cc[1])sig=3;else if(term.cc[7]&&c==term.cc[7])sig=20;
            if(sig){ttyclear();ttysignal(ttyfg,sig);break;}}
        if(!(term.lflag&TCANON)){ttybuf[0]=c;ttylen=ttyline=1;ttyecho(c);return 1;}
        if(term.cc[2]&&c==term.cc[2]){if(ttylen){ttylen--;if(term.lflag&TECHO){console(8,0);console(' ',0);console(8,0);}}continue;}
        if(term.cc[3]&&c==term.cc[3]){while(ttylen){ttylen--;if(term.lflag&TECHO){console(8,0);console(' ',0);console(8,0);}}continue;}
        if(term.cc[4]&&c==term.cc[4]){if(ttylen)ttyline=1;else ttyeof=1;return 1;}
        if(c=='\n'){ttybuf[ttylen++]=c;ttyline=1;ttyecho(c);return 1;}
        if(ttylen<TQ-1){ttybuf[ttylen++]=c;ttyecho(c);}
    }
    return ttyline||ttyeof;
}
static int ttyready(void){return !((term.lflag&TSIG)&&ttybackground())&&ttypump();}
static int ttyread(char*d,uint size)
{
    if((term.lflag&TSIG)&&ttybackground()){
        if(cur->sid!=1 || cur->pid==1 || cur->sigaction[21].handler==1 || (cur->sigmask&(1u<<20)))return -5;
        ttysignal(cur->pgid,21);return -4;
    }
    if(!ttyready())return -1;
    if(ttyeof){ttyclear();return 0;}
    if(ttyline){uint n=ttylen-ttypos;if(n>size)n=size;memcpy(d,ttybuf+ttypos,n);ttypos+=n;if(ttypos==ttylen)ttyclear();return n;}
    int c=input(0);if(c<0)return -1;d[0]=c;return 1;
}
static int ttyop(int op,uint fd,uint a,uint b)
{
    if(fd>=NF||cur->fd[fd]<0||files[cur->fd[fd]].node!=cons)return -25;
    if(op==TTYGET){if(!valid(a,sizeof(term),1))return -22;*(struct mxtermios*)a=term;return 0;}
    if(cur->sid!=1)return -25;
    if(op==TTYGETPGRP)return ttyfg;
    if(op==TTYSETPGRP){if(!a||a>2147483647u)return -22;for(int i=0;i<NP;i++)if(procs[i].state&&procs[i].state!=ZOMBIE&&procs[i].sid==1&&(uint)procs[i].pgid==a){ttyfg=a;wakeio();return 0;}return -22;}
    if(op!=TTYSET||b>2||!valid(a,sizeof(term),0))return -22;
    struct mxtermios next=*(struct mxtermios*)a;
    if(next.iflag||next.oflag||next.cflag||next.lflag&~15u||next.cc[5]!=1||next.cc[6]||next.ispeed!=115200||next.ospeed!=115200)return -22;
    if(b==2){ttyclear();for(int j=0;j<TQ&&input(0)>=0;j++);}
    else if((term.lflag^next.lflag)&TCANON){ttyeof=0;ttyline=ttylen>ttypos;}
    term=next;wakeio();return 0;
}



static int ptypeer(struct file *f)
{
    for(int j=0;j<NOPEN;j++)if(files[j].refs&&files[j].node==f->node&&files[j].slot!=f->slot)return 1;
    return 0;
}
static void ptyput(struct ptyqueue*q,char*ring,int c){ring[(q->head+q->count)%PAGE]=c;q->count++;}
static int ptybg(struct pty*p,int sig)
{
    if(!p->sid||cur->sid!=p->sid||cur->pgid==p->fg)return 0;
    if(cur->sigaction[sig].handler==1||(cur->sigmask&(1u<<(sig-1))))return sig==22?0:-5;
    ttysignal_session(p->sid,cur->pgid,sig);return -4;
}

static int ptymapinput(struct mxtermios *t,int c)
{
    if(c=='\r'){if(t->iflag&MX_IGNCR)return -1;if(t->iflag&MX_ICRNL)return '\n';}
    else if(c=='\n'&&(t->iflag&MX_INLCR))return '\r';
    return c;
}
static int ptyoutputlen(struct mxtermios*t,int c)
{return c=='\n'&&(t->oflag&(MX_OPOST|MX_ONLCR))==(MX_OPOST|MX_ONLCR)?2:1;}
static void ptyoutput(struct mxtermios*t,struct ptyqueue*q,char*ring,int c)
{if(ptyoutputlen(t,c)==2)ptyput(q,ring,'\r');ptyput(q,ring,c);}


static int ptyreadready(struct file*f,struct pty*p,uint count,uint size)
{
    uint min=p->term.cc[5],time=p->term.cc[6];int file=f-files;
    if(min>size)min=size;
    if(f->flags&NONBLOCK){cur->tty_read_active=0;return !!count;}
    if(count>=min && (min||count||!time)){cur->tty_read_active=0;return 1;}
    if(!time || (min&&!count)){cur->tty_read_active=0;return 0;}
    if(!cur->tty_read_active||cur->tty_read_file!=file||(min&&cur->tty_read_count!=count)){
        cur->tty_read_active=1;cur->tty_read_file=file;cur->tty_read_count=count;
        cur->tty_read_until=ticks+time*10;
    }
    if((int)(ticks-cur->tty_read_until)>=0){cur->tty_read_active=0;return 1;}
    return 2;
}
static int ptyinput(struct file*f,struct pty*p,char*buf,uint size)
{
    struct inode*n=nodeat(f->node);struct ptyqueue*q=p->q+1,*out=p->q;
    char*ring=(char*)n->pages[1],*echo=(char*)n->pages[0];uint i=0;int canon=!!(p->term.lflag&TCANON);
    for(;i<size;i++){
        if(canon&&(p->ready||p->eof))break;
        int c=ptymapinput(&p->term,(uchar)buf[i]);if(c<0)continue;
        int sig=0,erase=canon&&p->term.cc[2]&&c==p->term.cc[2],kill=canon&&p->term.cc[3]&&c==p->term.cc[3],eof=canon&&p->term.cc[4]&&c==p->term.cc[4];
        if(p->term.lflag&TSIG){if(p->term.cc[0]&&c==p->term.cc[0])sig=2;else if(p->term.cc[1]&&c==p->term.cc[1])sig=3;else if(p->term.cc[7]&&c==p->term.cc[7])sig=20;}
        if(sig){if(!(p->term.lflag&MX_NOFLSH)){q->head=q->count=p->ready=p->eof=0;out->head=out->count=0;}if(p->sid)ttysignal_session(p->sid,p->fg,sig);continue;}
        uint need=0;if(p->term.lflag&TECHO){if(erase)need=q->count?3:0;else if(kill)need=q->count?ptyoutputlen(&p->term,'\n'):0;else if(!eof)need=ptyoutputlen(&p->term,c);}
        else if(canon&&(p->term.lflag&MX_ECHONL)&&c=='\n'&&!eof)need=ptyoutputlen(&p->term,c);
        if(need>PAGE-out->count)break;
        if(erase){if(q->count)q->count--;if(need){ptyput(out,echo,8);ptyput(out,echo,' ');ptyput(out,echo,8);}continue;}
        if(kill){q->count=0;if(need)ptyoutput(&p->term,out,echo,'\n');continue;}
        if(eof){if(q->count)p->ready=q->count;else p->eof=1;continue;}
        if(canon&&q->count==PAGE-1&&c!='\n')continue;
        if(q->count==PAGE)break;
        ptyput(q,ring,c);if(need)ptyoutput(&p->term,out,echo,c);
        if(canon&&c=='\n')p->ready=q->count;
    }
    if(i){wakeio();return i;}return (f->flags&NONBLOCK)?-11:retry();
}
static int ptytransfer(struct file *f,int wr,char *buf,uint size)
{
    struct inode *n=nodeat(f->node);struct pty *p=ptys+n->aux;
    int peer=ptypeer(f),which=wr?f->slot:1-f->slot,canon=!!(p->term.lflag&TCANON);
    struct ptyqueue *q=p->q+which;
    if(!size)return 0;
    if(wr&&!peer)return -5;
    if(!f->slot){int bg=wr?(p->term.lflag&TTOSTOP?ptybg(p,22):0):ptybg(p,21);if(bg)return bg;}
    if(wr&&f->slot&&(p->term.iflag||p->term.lflag&(TCANON|TECHO|TSIG|MX_ECHONL)))return ptyinput(f,p,buf,size);
    if(wr&&!f->slot&&(p->term.oflag&MX_OPOST)){
        uint i=0;char *ring=(char*)n->pages[0];
        for(;i<size;i++){int c=(uchar)buf[i];if((uint)ptyoutputlen(&p->term,c)>PAGE-q->count)break;ptyoutput(&p->term,q,ring,c);}
        if(i){wakeio();return i;}return (f->flags&NONBLOCK)?-11:retry();
    }
    if(!wr&&!f->slot&&!canon&&peer){
        int ready=ptyreadready(f,p,q->count,size);
        if(!ready&&(f->flags&NONBLOCK))return -11;
        if(ready!=1){int rc=retry();if(ready==2&&rc!=-4)cur->wakeio=5;else if(rc==-4)cur->tty_read_active=0;return rc;}
        if(!q->count)return 0;
    }
    if(!wr&&(!peer||canon||f->slot))cur->tty_read_active=0;
    if(!wr&&!f->slot&&canon&&p->eof){p->eof=0;wakeio();return 0;}
    uint m=wr?PAGE-q->count:q->count;
    if(!wr&&!f->slot&&canon&&peer)m=p->ready;
    if(!m){if(!peer&&!wr)return 0;return (f->flags&NONBLOCK)?-11:retry();}
    if(size>m)size=m;
    uint at=wr?(q->head+q->count)%PAGE:q->head,first=PAGE-at;
    if(first>size)first=size;
    char *ring=(char*)n->pages[which];
    if(wr){memcpy(ring+at,buf,first);if(size>first)memcpy(ring,buf+first,size-first);q->count+=size;}
    else{memcpy(buf,ring+at,first);if(size>first)memcpy(buf+first,ring,size-first);q->head=(at+size)%PAGE;q->count-=size;if(!f->slot&&canon)p->ready=p->ready>size?p->ready-size:0;}
    wakeio();return size;
}
static int ptyevents(struct file *f,int events)
{
    struct pty *p=ptys+NODE(f->node).aux;int peer=ptypeer(f),out=0,canon=!!(p->term.lflag&TCANON);
    if(!peer)out|=MPOLLHUP;
    int readable=p->q[1-f->slot].count!=0;
    if(!f->slot&&canon&&peer)readable=p->ready||p->eof;
    else if(!f->slot&&peer&&!(f->flags&NONBLOCK)&&!p->term.cc[6]&&p->term.cc[5]>1)readable=p->q[1].count>=p->term.cc[5];
    int writable=p->q[f->slot].count<PAGE;
    if(f->slot&&canon&&(p->ready||p->eof))writable=0;
    if(f->slot&&(p->term.lflag&TECHO)&&p->q[0].count==PAGE)writable=0;
    if((f->flags&3)!=WR&&(events&MPOLLIN)&&readable)out|=MPOLLIN;
    if((f->flags&3)!=RD&&(events&MPOLLOUT)&&peer&&writable)out|=MPOLLOUT;
    return out;
}
static int ptyname(uint j,uint dst,uint cap)
{
    char path[16];struct buf b={path,0,15};
    word(&b,"/dev/pts/");num(&b,j);path[b.n++]=0;
    if(cap<(uint)b.n||!valid(dst,b.n,1))return -34;
    memcpy((void*)dst,path,b.n);return 0;
}
static int ptyopen(uint addr,uint name,uint cap)
{
    if(!valid(addr,8,1))return -22;

    if(name&&addr<name+16&&name<addr+8)return -22;
    int j;for(j=0;j<NPTY&&ptys[j].node;j++);if(j==NPTY)return -24;
    if(name&&ptyname(j,name,cap))return -22;
    char tag[4]={0};struct buf b={tag,0,3};num(&b,j);
    int i=create(ptsdir,tag,PTY,0600,j,0);if(i<0)return -12;
    struct inode *n=nodeat(i);struct pty *p=ptys+j;p->node=i;p->master=1;
    n->uid=cur->uid;n->gid=cur->gid;p->term=term;p->term.iflag=p->term.oflag=p->term.cflag=p->term.lflag=0;p->term.cc[5]=1;p->term.cc[6]=0;
    p->win=(struct mxwinsize){25,80,0,0};
    n->pages[0]=(void*)page();n->pages[1]=(void*)page();
    if(!n->pages[0]||!n->pages[1]){detach(entry(ptsdir,tag));return -12;}
    int m=opened(i,RW);if(m<0){detach(entry(ptsdir,tag));return -24;}
    files[cur->fd[m]].slot=1;
    int s=opened(i,RW);if(s<0){shut(cur,m);return -24;}
    ((int*)addr)[0]=m;((int*)addr)[1]=s;
    return 0;
}
static int ttynameop(uint fd,uint addr,uint cap)
{
    if(fd>=NF||cur->fd[fd]<0)return -9;
    struct file *f=files+cur->fd[fd];struct inode*n=nodeat(f->node);
    if(f->node==cons){if(cap<10||!valid(addr,10,1))return -34;memcpy((void*)addr,"/dev/cons",10);return 0;}
    if(n->type!=PTY||f->slot||!ptys[n->aux].master)return -25;
    return ptyname(n->aux,addr,cap);
}
static int ptyctl(int op,uint fd,uint addr,uint arg)
{
    if(fd>=NF||cur->fd[fd]<0)return -25;
    struct file *f=files+cur->fd[fd];struct inode*n=nodeat(f->node);
    if(n->type!=PTY)return -25;
    struct pty *p=ptys+n->aux;
    if(op==PTYWIN){
        if(arg==3){if(!f->slot){int bg=ptybg(p,22);if(bg)return bg;}return p->q[0].count&&p->master?retry():0;}
        if(arg==4){if(addr>2)return -22;if(!f->slot){int bg=ptybg(p,22);if(bg)return bg;}
            if(addr!=1){p->q[1]=(struct ptyqueue){0,0};p->ready=p->eof=0;}
            if(addr!=0)p->q[0]=(struct ptyqueue){0,0};
            wakeio();return 0;
        }
        if(arg==2){
            if(f->slot||!p->master||cur->pid!=cur->sid||cur->sid==1)return -13;
            if(p->sid&&p->sid!=cur->sid)return -13;
            for(int i=0;i<NPTY;i++)if(ptys+i!=p&&ptys[i].sid==cur->sid)return -13;
            p->sid=cur->sid;p->fg=cur->pgid;return 0;
        }
        if(arg>1||!valid(addr,sizeof(p->win),!arg))return -22;
        if(arg){struct mxwinsize next=*(struct mxwinsize*)addr;
            if(memcmp(&next,&p->win,sizeof(next))){p->win=next;if(p->sid)ttysignal_session(p->sid,p->fg,MX_SIGWINCH);}}
        else *(struct mxwinsize*)addr=p->win;
        return 0;
    }
    if(op==TTYGET){if(!valid(addr,sizeof(p->term),1))return -22;*(struct mxtermios*)addr=p->term;return 0;}
    if(op==TTYGETPGRP)return p->sid&&(f->slot||p->sid==cur->sid)?p->fg:-25;
    if(op==TTYSETPGRP){if(!p->sid||p->sid!=cur->sid)return -25;int bg=ptybg(p,22);if(bg)return bg;
        for(int i=0;i<NP;i++)if(procs[i].state&&procs[i].state!=ZOMBIE&&procs[i].sid==p->sid&&(uint)procs[i].pgid==addr){p->fg=addr;wakeio();return 0;}return -22;}
    if(op!=TTYSET)return -25;
    if(arg>2||!valid(addr,sizeof(p->term),0))return -22;
    struct mxtermios t=*(struct mxtermios*)addr;
    if((t.iflag&~7u)||(t.oflag&~3u)||t.cflag||(t.lflag&~63u)||t.ispeed!=115200||t.ospeed!=115200)return -22;
    if(!f->slot){int bg=ptybg(p,22);if(bg)return bg;}
    if(arg&&p->q[0].count&&p->master)return retry();
    if(arg==2){p->q[1]=(struct ptyqueue){0,0};p->ready=p->eof=0;}
    else if((p->term.lflag^t.lflag)&TCANON){p->ready=p->q[1].count;p->eof=0;}
    p->term=t;

    for(int i=0;i<NP;i++)if(procs[i].tty_read_active){int k=procs[i].tty_read_file;
        if(k>=0&&k<NOPEN&&files[k].refs&&files[k].node==f->node)procs[i].tty_read_active=0;}
    wakeio();return 0;
}

void ptysessionexit(struct proc *pr){if(pr->pid!=pr->sid)return;for(int i=0;i<NPTY;i++)if(ptys[i].sid==pr->sid){int fg=ptys[i].fg;ptys[i].sid=ptys[i].fg=0;ttysignal_session(pr->sid,fg,1);ttysignal_session(pr->sid,fg,18);}}

static int transfer(struct file *f, int wr, char *d, uint size)
{
	struct inode *n = nodeat(f->node);
	if ((wr && (f->flags & 3) == RD) || (!wr && (f->flags & 3) == WR) || n->type == DIR)
		return -1;
	if (!size)
		return 0;
    if(wr&&n->diskino&&n->type!=FIFO){
        if(!diskwritable)return -30;
        if(f->flags&APPEND)f->pos=n->size;
        int r=diskwrite(f->node,f->pos,d,size);
        if(r>0)f->pos+=r;
        return r;
    }
	if(n->type==NET){
 int id=n->aux;if(id>=NEND&&(id-NEND)%NFIELDS==NDATA)return netio(id,f->slot,wr,d,size,&f->pos);
 if(wr){int result=netio(id,f->slot,wr,d,size,&f->pos);if(result>=0){if(f->snap)release(f->snap);f->snap=0;f->pos=0;}return result;}
 if(!f->snap){f->snap=(void*)page();if(!f->snap)return -1;int off=0;f->size=netio(id,f->slot,0,f->snap,PAGE,&off);if(f->size<0){release(f->snap);f->snap=0;return -1;}}
 if(f->pos<0||f->pos>=f->size)return 0;uint remain=f->size-f->pos;if(size>remain)size=remain;memcpy(d,f->snap+f->pos,size);f->pos+=size;return size;
 }
	if(n->type==SOCK)return sockdata(f->slot,wr,d,size,f->flags);
	if(n->type==PTY)return ptytransfer(f,wr,d,size);
	if (n->type == FIFO) {
		int peers = fifo_peer(f->node,wr);
		if (wr && !peers) {pipesignal();return -32;}
		uint m = wr ? PAGE - n->size : (uint)n->size;
		if (!m || (wr && size<=PAGE && size>m))
            return peers ? ((f->flags&NONBLOCK)?-11:retry()) : 0;
		if (size > m)
			size = m;

        uint pos=wr?(n->aux+n->size)%PAGE:(uint)n->aux;
        uint first=PAGE-pos;if(first>size)first=size;
        char *buf=(char*)n->pages[0];
        if(wr){memcpy(buf+pos,d,first);if(size>first)memcpy(buf,d+first,size-first);n->size+=size;}
        else{memcpy(d,buf+pos,first);if(size>first)memcpy(d+first,buf,size-first);n->aux=(pos+size)%PAGE;n->size-=size;}
		wakeio();
		return size;
	}
	if (n->type == DEV) {
		int id = n->aux;
		if(id==6)return wr?displaywrite(d,size):displayread(d,size);
		if(id==7)return wr?-1:mouseread(d,size);
		if(id==9)return wr?audiowrite(d,size,f->flags&NONBLOCK):-1;
		if(id==10)return wr?-1:micread(d,size,f->flags&NONBLOCK);
		if(id==8){if(!wr||graphics)return -1;for(uint j=0;j<size;j++)vgaconsole(d[j]);return size;}
		if (id == 5) {
            if(cur->uid)return -1;
			if (!wr || size != 4 || d[0] != 's' || d[1] != 'y' || d[2] != 'n'
			    || d[3] != 'c')
				return -1;
			return commit() < 0 ? -1 : 4;
		}
		if (wr) {
            if(id==0&&(term.lflag&TTOSTOP)&&ttybackground()&&cur->sid==1&&cur->pid!=1&&cur->sigaction[22].handler!=1&&!(cur->sigmask&(1u<<21))){ttysignal(cur->pgid,22);return -4;}
			if (id == 3) {
				if (size != 1 || (d[0] != '0' && d[0] != '1'))
					return -1;
				kbdraw(d[0] == '1');
				return 1;
			}
			if (id == 0 || id == 4) {


				if (size > 64)
					size = 64;
				for (uint j = 0; j < size; j++) {
					if (id == 4 && !serial_available)
						return j ? (int)j : -1;
					console(d[j], id == 4);
					if (id == 4 && !serial_available)
						return j ? (int)j : -1;
				}
			}
			return size;
		}
		if (id == 1)
			return 0;
		if (id == 2) {
			memset(d, 0, size);
			return size;
		}
		if(id==0){int n=ttyread(d,size);if(n!=-1)return n;if(f->flags&NONBLOCK)return -11;int rc=retry();if(cur->state==BLOCK&&serial_available)cur->wakeio=2;return rc;}
        int c = input(id);
		if (c < 0) {
			if (id == 4 && !serial_available)
				return -1;
            if(f->flags&NONBLOCK)return -11;
			int rc = retry();
			if (id != 3 && serial_available)
				cur->wakeio = 2;
			return rc;
		}
		d[0] = c;
        uint done=1;if(id==3)while(done<size&&inputready(3)){
            c=input(3);if(c<0)break;d[done++]=c;
        }
		return done;
	}
	if (n->type == INFO) {
		if (wr && cur->uid)return -1;
        if (wr && n->aux == 21 && !n->pid) {
#ifdef XII_PANIC_TEST
            if (size == 5 && !memcmp(d, "panic", 5))
                panic("Manual kernel panic requested");
#endif
if(size==4&&d[0]=='h'&&d[1]=='a'&&d[2]=='l'&&d[3]=='t'){for(;;)asm volatile("cli;hlt");}if(size==6&&!memcmp(d,"reboot",6)){for(int i=0;i<100000;i++)if(!(in(0x64)&2)){out(0x64,0xfe);break;}}return -1;}
		if (wr) {
			if (n->aux == 14 && n->pid == 0)
				return control(d, size);
			if (n->aux == 15 && n->pid == 0) {
				int z = size;
				while (z > 0 && (d[z-1] == '\n' || d[z-1] == '\r'))
					z--;
				if (z == 6 && !memcmp(d, "commit", 6))
					return commit() == 0 ? size : -1;
				return -1;
			}
			return -1;
		}
		uint m = f->size - f->pos;
		if (size > m)
			size = m;
		memcpy(d, f->snap + f->pos, size);
		f->pos += size;
		return size;
	}
	if (!wr) {
		int m = contents(f->node, f->pos, d, size);
		if (m < 0)
			return m;
		if (m>=0) f->pos += m;
        if(m>0)stamp(n,1);
		return m;
	}
	if (f->flags & APPEND)
		f->pos = n->size;
	uint done = 0;
	while (done < size) {
		uint j = f->pos / PAGE, k = f->pos % PAGE, m = PAGE - k;
		if (j >= PAGES)
			break;
		if (m > size - done)
			m = size - done;
		uchar *p = filepage(n,j);
		if (!p) {
			p = (void *)page();
			if (!p)
				break;
			contents(f->node, j * PAGE, p, PAGE);
			if (putpage(n,j,p)<0) { release(p); break; }
		}
		memcpy(p + k, d + done, m);
		done += m;
		f->pos += m;
		if (f->pos > n->size)
			n->size = f->pos;
	}
	if(done)stamp(n,6);
	return done ? (int)done : -12;
}

void fdinfo(struct buf *b, struct proc *p)
{
	for (int i = 0; i < NF; i++)
		if (p->fd[i] >= 0) {
			num(b, i);
			word(b, " inode ");
			num(b, files[p->fd[i]].node);
			word(b, " offset ");
			num(b, files[p->fd[i]].pos);
			word(b, "\n");
		}
}

void fsstats(struct buf *b)
{
	int n = 0, o = 0, blocks = 0;
	uint bytes = 0;
	for (uint i = 1; i < nodecap; i++) {
		n += !!NODE(i).type;
		if (NODE(i).type == REG) {
			bytes = (uint)NODE(i).size > ~0u-bytes ? ~0u : bytes + (uint)NODE(i).size;
			blocks += countpages(nodeat(i));
		}
	} for (int i = 0; i < NOPEN; i++)
		o += !!files[i].refs;
	uint pipes=0;for(uint j=1;j<nodecap;j++)pipes+=NODE(j).type==FIFO;field(b,"pipes",pipes);
 field(b, "inodes", n);
	field(b, "open_files", o);
	field(b, "inode_capacity", nodecap - 1);
	field(b, "regular_bytes", bytes);
	field(b, "regular_ram_pages", blocks);
	field(b, "available_pages", usable - used);
	field(b, "page_size", PAGE);
}


static int seekfile(struct file *f, int off, uint whence)
{
    struct inode *n=nodeat(f->node);
    if(n->type!=REG) return n->type==DIR?-1:-29;
    int base;
    switch(whence) {case 0:base=0;break;case 1:base=f->pos;break;case 2:base=n->size;break;default:return -1;}
    if(off<0 ? 0u-(uint)off>(uint)base : (uint)off>PAGES*PAGE-(uint)base) return -1;
    f->pos=base+off;
    return f->pos;
}


static int fdmetadata(int op, uint fd, uint dst, uint wide)
{
    if (fd >= NF || cur->fd[fd] < 0) return -9;
    struct file *f = files + cur->fd[fd];
    struct inode *n = nodeat(f->node);
    if (op == FSTAT || op == FSTATX) {
        if(op==FSTATX && !valid(dst,sizeof(struct mxstatx),1))return -14;
        if (!valid(dst, sizeof(struct stat), 1)) return -1;
        *(struct stat *)dst = (struct stat){ n->type, n->mode,
            n->type == INFO && f->snap ? f->size : n->size, n->diskino?(int)n->disklinks:n->links, f->node };
        if(op==FSTATX){struct mxstatx *x=(void*)dst;x->uid=n->uid;x->gid=n->gid;}
        return 0;
    }
    if (n->type != DIR) return -20;
    if((f->flags&3)==WR)return -9;
    if (op == DIRREWIND) { f->pos = 0; return 0; }
    if (op != READDIRX || wide>1 || !valid(dst,wide?sizeof(struct direntx60):sizeof(struct direntx),1)) return -1;
    while ((uint)f->pos < namecap) {
        struct dent *e = nameat(f->pos); f->pos++;
        if (e->ino && e->dir == f->node) {
            if(wide){
                struct direntx60 *out=(void*)dst;
                memset(out,0,sizeof(*out));out->ino=e->ino;out->type=NODE(e->ino).type;
                copy(out->name,e->name,sizeof(out->name));
            }else{
                if(len(e->name)>31)return -36;
                struct direntx *out=(void*)dst;
                memset(out,0,sizeof(*out));out->ino=e->ino;out->type=NODE(e->ino).type;
                copy(out->name,e->name,sizeof(out->name));
            }
            return 1;
        }
    }
    return 0;
}


static int reserved_tree(int dir)
{
    int dev = anchor("dev"), kern = anchor("kern"), net = anchor("net");
    for (uint depth = 0; depth < nodecap; depth++) {
        if (dir == net || dir == dev || dir == kern || dir == procroot) return 1;
        if (dir == 1) return 0;
        if (dir < 1 || (uint)dir >= nodecap) return 1;
        dir = parent(dir);
    }
    return 1;
}



static int moveentryat(int base,int base2,const char *from,const char *to)
{
    char a[61], b[61];
    int src = walkat(base,from,1,a), dst = walkat(base2,to,1,b);
    if(src<1)return src;if(dst<1)return dst;
    if((NODE(src).diskino||NODE(dst).diskino)&&!diskwritable)return -30;
    if(reserved_tree(src)||reserved_tree(dst))return -13;
    if (!permitted(nodeat(src),3) || !permitted(nodeat(dst),3)) return -13;
    int old = entry(src, a), new = entry(dst, b);
    if (old < 0) return -2;
    int ino = ENT(old).ino;
    if(NODE(1).diskino&&((src==1&&eq(a,".xii-root"))||(dst==1&&eq(b,".xii-root"))))return -16;
    if(new>=0&&ENT(new).ino==ino)return 0;
    if(NODE(ino).diskino||(new>=0&&NODE(ENT(new).ino).diskino)||NODE(src).diskino||NODE(dst).diskino){
        if(!diskwritable)return -30;
        if(!NODE(src).diskino||!NODE(dst).diskino||!NODE(ino).diskino)return -18;
        if(!mayremove(src,ino))return -13;
        if(NODE(ino).type==DIR){
            if(src==1||dst==1)return -16;
            for(int d=dst;d!=1;d=parent(d)){
                if(d==ino||d<1||(uint)d>=nodecap)return -22;
            }
        }
        if(new>=0){
            int victim=ENT(new).ino;struct inode *v=nodeat(victim);
            if(!v->diskino)return -18;
            if(!mayremove(dst,victim))return -13;
            if((v->type==DIR)!=(NODE(ino).type==DIR))return v->type==DIR?-21:-20;
            if(v->type==DIR){
                if(v->refs)return -16;
                for(uint j=0;j<namecap;j++)if(ENT(j).ino&&ENT(j).dir==victim)return -39;
            }
        }
        return diskmove(src,dst,old,new,a,b);
    }
    if(!mayremove(src,ino))return -13;
    struct inode *n = nodeat(ino);
    if (n->type != REG && n->type != DIR && n->type != LNK && n->type != FIFO) return -1;
    if (n->type == DIR) {

        if (src == 1 || dst == 1) return -1;
        int d = dst, depth;
        for (depth = 0; (uint)depth < namecap && d != 1; depth++) {
            if (d == ino) return -22;
            if (d < 1 || (uint)d >= nodecap) return -22;
            d = parent(d);
        }
        if (d != 1) return -22;
    }
    if (new >= 0) {
        int victim = ENT(new).ino;
        if(!mayremove(dst,victim))return -13;
        struct inode *v = nodeat(victim);
        if ((v->type==DIR)!=(n->type==DIR)) return v->type==DIR?-21:-20;
        if (v->type!=REG&&v->type!=DIR&&v->type!=LNK&&v->type!=FIFO) return -1;
        if (v->type == DIR) {
            if (v->refs) return -16;
            for (uint j = 0; j < namecap; j++)
                if (ENT(j).ino && ENT(j).dir == victim) return -39;
        }
    }
    if (new >= 0) detach(new);
    ENT(old).dir = dst;
    copy(ENT(old).name, b, sizeof(ENT(old).name));
    stamp(nodeat(src),6);stamp(nodeat(dst),6);stamp(n,4);
    return 0;
}




static int lockfile(int fd, uint flags)
{
    if (fd<0 || fd>=NF || cur->fd[fd]<0 || (flags&~15u)) return -22;
    int mode=flags&~4u;
    if (mode!=1 && mode!=2 && mode!=8) return -22;
    struct file *f=files+cur->fd[fd];
    if (NODE(f->node).type!=REG) return -22;
    if (mode==8) { f->lock=0; wakeio(); return 0; }
    if (f->lock==mode) return 0;
    if (f->lock) { f->lock=0; wakeio(); }
    for (int i=0;i<NOPEN;i++) {
        struct file *q=files+i;
        if (q!=f && q->refs && q->node==f->node && q->lock && (mode==2 || q->lock==2))
            return (flags&4u)?-11:retry();
    }
    f->lock=mode;
    return 0;
}


static int pollevents(int fd,int events)
{
    if (fd<0) return 0;
    if (fd>=NF || cur->fd[fd]<0) return MPOLLNVAL;
    struct file *f=files+cur->fd[fd];
    struct inode *n=nodeat(f->node);
    int rd=(f->flags&3)!=WR, wr=(f->flags&3)!=RD, out=0;
    if (n->type==FIFO) {
        int readers=0,writers=0;
        for(int j=0;j<NOPEN;j++)if(files[j].refs&&files[j].node==f->node){
            readers|=(files[j].flags&3)!=WR;writers|=(files[j].flags&3)!=RD;
        }
        if(rd){if(!writers)out|=MPOLLHUP;if(n->size&&(events&MPOLLIN))out|=MPOLLIN;}
        if(wr){if(!readers)out|=MPOLLERR;else if((uint)n->size<PAGE&&(events&MPOLLOUT))out|=MPOLLOUT;}
        return out;
    }
    if(n->type==SOCK)return sockevents(f->slot,events);
    if(n->type==PTY)return ptyevents(f,events);

    if (n->type==NET) return MPOLLERR;
    if (n->type==DEV && n->aux==4 && !serial_available) return MPOLLERR;
    if (rd && (events&MPOLLIN)) {
        if (n->type!=DEV || (n->aux!=0&&n->aux!=3&&n->aux!=4&&n->aux!=7&&n->aux!=10) || (n->aux==0?ttyready():n->aux==10?micready():inputready(n->aux))) out|=MPOLLIN;
    }
    if (wr && (events&MPOLLOUT) && n->type!=DIR && (n->type!=DEV||n->aux!=9||audioready())) out|=MPOLLOUT;
    return out;
}
static int pollfiles(uint addr,uint count,int timeout)
{
    if (count>NF || timeout<-1 || !valid(addr,count*sizeof(struct mxpollfd),1)) {cur->poll_active=0;return -22;}
    struct mxpollfd *p=(void*)addr;
    int ready=0;
    for (uint i=0;i<count;i++) {p[i].revents=pollevents(p[i].fd,p[i].events);if(p[i].revents)ready++;}
    if (ready || !timeout) {cur->poll_active=0;return ready;}
    if (!cur->poll_active) {
        cur->poll_active=1;cur->poll_timed=timeout>=0;
        cur->poll_until=ticks+((uint)timeout+9)/10;
    }
    if (cur->poll_timed && (int)(ticks-cur->poll_until)>=0) {cur->poll_active=0;return 0;}
    int rc=retry();if(rc==-4){cur->poll_active=0;return rc;}cur->wakeio=4;return rc;
}
static int filectl(uint fd,uint cmd,uint value)
{
    if(fd>=NF||cur->fd[fd]<0)return -9;
    struct file *f=files+cur->fd[fd];
    switch(cmd){
    case 1:return !!(cur->cloexec&(1ull<<fd));
    case 2:if(value&~1u)return -22;cur->cloexec=(cur->cloexec&~(1ull<<fd))|((unsigned long long)value<<fd);return 0;
    case 3:return f->flags&(3|APPEND|NONBLOCK);
    case 4:if(value&~(3u|APPEND|NONBLOCK))return -22;f->flags=(f->flags&~(APPEND|NONBLOCK))|(value&(APPEND|NONBLOCK));wakeio();return 0;
    case 0:case 5:{if(value>=NF)return -22;int n=fdslot(value);if(n<0)return -24;cur->fd[n]=cur->fd[fd];f->refs++;cur->cloexec&=~(1ull<<n);if(cmd==5)cur->cloexec|=1ull<<n;return n;}
    default:return -22;
    }
}



static int setfiletimes(int ino,uint ptr)
{
    struct inode *n=nodeat(ino);
    struct mxtime t[2]={{0,0,MX_UTIME_NOW},{0,0,MX_UTIME_NOW}};
    if(ptr){if(!valid(ptr,sizeof(t),0))return -14;memcpy(t,(void*)ptr,sizeof(t));}
    for(int j=0;j<2;j++)if(t[j].ns>=1000000000u&&t[j].ns!=MX_UTIME_NOW&&t[j].ns!=MX_UTIME_OMIT)return -22;
    if(t[0].ns==MX_UTIME_OMIT&&t[1].ns==MX_UTIME_OMIT)return 0;
    if(n->diskino&&!diskwritable)return -30;
    if((n->type!=REG&&n->type!=DIR&&n->type!=LNK&&n->type!=FIFO)||(n->type==DIR&&reserved_tree(ino)))return -13;
    int now=t[0].ns==MX_UTIME_NOW&&t[1].ns==MX_UTIME_NOW;
    if(cur->uid&&cur->uid!=n->uid){if(!now)return -1;if(!permitted(n,2))return -13;}
    if(!wall_valid&&(t[0].ns==MX_UTIME_NOW||t[1].ns==MX_UTIME_NOW))return -5;
    if(n->diskino){
        struct mxtime times[3];memcpy(times,n->time,sizeof(times));
        for(int j=0;j<2;j++)if(t[j].ns!=MX_UTIME_OMIT)times[j]=t[j].ns==MX_UTIME_NOW?wall:t[j];
        if(wall_valid)times[2]=wall;
        return diskmeta(ino,n->mode,n->uid,n->gid,times);
    }
    for(int j=0;j<2;j++)if(t[j].ns!=MX_UTIME_OMIT)n->time[j]=t[j].ns==MX_UTIME_NOW?wall:t[j];
    stamp(n,4);return 0;
}
static int fsopat(int op,uint a,uint b,uint c,int base,int base2,uint flags);
static int dirbase(int fd,uint path)
{
    if(!valid(path,1,0))return -14;
    if(*(char*)path=='/')return pathroot();
    if(fd==MX_AT_FDCWD)return cur->cwd;
    if(fd<0||fd>=NF||cur->fd[fd]<0)return -9;
    int n=files[cur->fd[fd]].node;
    return NODE(n).type!=DIR?-20:under(n,pathroot())?n:-13;
}
static int changeowner(int ino,uint uid,uint gid)
{
    struct inode *n=nodeat(ino);
    if(n->diskino&&!diskwritable)return -30;
    if(cur->uid || (n->type!=REG && n->type!=DIR && n->type!=LNK && n->type!=FIFO && n->type!=DEV) || (n->type==DIR && reserved_tree(ino)))return -13;
    if((uid!=~0u && uid>2147483647u)||(gid!=~0u && gid>2147483647u))return -22;
    if(n->diskino)return diskmeta(ino,n->mode,uid==~0u?n->uid:uid,gid==~0u?n->gid:gid,0);
    if(uid!=~0u)n->uid=uid;
    if(gid!=~0u)n->gid=gid;
    stamp(n,4);return 0;
}
static int atoperation(uint ptr)
{
    if(!valid(ptr,sizeof(struct mxat),0))return -22;
    struct mxat a=*(struct mxat*)ptr;
    uint allowed=0;int second=0;
    switch(a.op){
    case STATX:case CHMOD:case UTIMENS:allowed=MX_AT_NOFOLLOW;break;
    case CHOWN:allowed=MX_AT_NOFOLLOW|MX_AT_EMPTY;break;
    case ACCESSX:allowed=MX_AT_NOFOLLOW|MX_AT_EACCESS;break;
    case OPENMODE:allowed=MX_AT_NOFOLLOW|MX_AT_DIRECTORY;break;
    case LINK:allowed=MX_AT_FOLLOW;second=1;break;
    case RENAME:second=1;break;
    case MKFIFO:case MKDIRMODE:case UNLINK:case RMDIR:case SYMLINK:case READLINK:case LSTATX:case CHDIR:break;
    default:return -22;
    }
    if(a.flags&~allowed)return -22;
    if(a.flags&MX_AT_EMPTY){
        if(!valid(a.path,1,0))return -14;
        if(*(char*)a.path)return -22;
        if(a.dirfd<0||a.dirfd>=NF||cur->fd[a.dirfd]<0)return -9;
        return changeowner(files[cur->fd[a.dirfd]].node,a.b,a.c);
    }
    int base=dirbase(a.dirfd,a.path),base2=second?dirbase(a.dirfd2,a.b):base;
    if(base<1)return base;if(base2<1)return base2;
    return fsopat(a.op,a.path,a.b,a.c,base,base2,a.flags);
}
int fsop(int op,uint a,uint b,uint c)
{
    if(cur->fifo_pending&&(op==OPEN||op==OPENMODE||op==ATOP))return fifo_resume();
    return op==ATOP?atoperation(a):fsopat(op,a,b,c,cur->cwd,cur->cwd,0);
}
static int fsopat(int op, uint a, uint b, uint c,int base,int base2,uint flags)
{
    if(op==PTYOPEN)return ptyopen(a,b,c);
    if(op==TTYNAME)return ttynameop(a,b,c);
    if(op==PTYWIN){
        if(c>=3&&c<=4&&a<NF&&cur->fd[a]>=0&&files[cur->fd[a]].node==cons){
            if(c==3)return 0;
            if(b>2)return -22;
            if(b!=1){ttyclear();for(int j=0;j<TQ&&input(0)>=0;j++);}
            wakeio();return 0;
        }
        return ptyctl(op,a,b,c);
    }
    if(op>=TTYGET&&op<=TTYSETPGRP){
        if(a<NF&&cur->fd[a]>=0&&NODE(files[cur->fd[a]].node).type==PTY)return ptyctl(op,a,b,c);
        return ttyop(op,a,b,c);
    }
    if (op == POLL) return pollfiles(a,b,(int)c);
    if (op == FCTL) return filectl(a,b,c);
    if(op==FTRUNCATE || op==FCHMOD){
        if(a>=NF || cur->fd[a]<0)return -9;
        struct file *f=files+cur->fd[a];struct inode *n=nodeat(f->node);
        if(n->diskino&&!diskwritable)return -30;
        if(op==FTRUNCATE){if((f->flags&3)==RD)return -9;if(n->diskino)return diskresize(f->node,b);int r=resizefile(n,b);if(!r)stamp(n,6);return r;}
        if(b>(n->type==DIR?01777u:07777u))return -22;
        if((n->type!=REG&&n->type!=DIR&&n->type!=FIFO)||(cur->uid&&cur->uid!=n->uid)||(n->type==DIR&&reserved_tree(f->node)))return -13;
        if(n->diskino)return diskmeta(f->node,b,n->uid,n->gid,0);
        n->mode=b;stamp(n,4);return 0;
    }
	if (op == FLOCK) return lockfile((int)a,b);
	if (op == GETFL) { if(a>=NF || cur->fd[a]<0)return -1; return files[cur->fd[a]].flags & (3|APPEND); }
	if(op==FUTIMENS){if(a>=NF||cur->fd[a]<0)return -9;return setfiletimes(files[cur->fd[a]].node,b);}
    if (op == FSTAT || op == FSTATX || op == READDIRX || op == DIRREWIND){
        if(op==FSTATX&&c&&!valid(c,3*sizeof(struct mxtime),1))return -14;
        int r=fdmetadata(op,a,b,op==READDIRX?c:0);
        if(!r&&op==FSTATX&&c)memcpy((void*)c,NODE(files[cur->fd[a]].node).time,3*sizeof(struct mxtime));
        if(op==READDIRX&&r>0)stamp(nodeat(files[cur->fd[a]].node),1);
        return r;
    }
	if (op == RENAME) {
		char from[PATH], to[PATH];
		if (ustr(a,from,PATH)<0 || ustr(b,to,PATH)<0) return -1;
		return moveentryat(base,base2,from,to);
	}
	char path[PATH], last[61], other[PATH];
	int d=0, i, e;
	if(op==READY){if(a>=NF||cur->fd[a]<0)return -1;struct file*f=files+cur->fd[a];struct inode*n=nodeat(f->node);
 if((b!=RD&&b!=WR)||(b==RD&&(f->flags&3)==WR)||(b==WR&&(f->flags&3)==RD))return -1;
 if(n->type==FIFO){
  int peer=fifo_peer(f->node,b==WR);
  return b==WR?(!peer||(uint)n->size<PAGE):(!peer||n->size>0);
 }
 if(n->type==PTY){int ev=ptyevents(f,b==RD?MPOLLIN:MPOLLOUT);return !!(ev&(MPOLLIN|MPOLLOUT|MPOLLHUP|MPOLLERR));}
 if(b==RD&&n->type==DEV&&(n->aux==0||n->aux==3||n->aux==4||n->aux==7))return n->aux==0?ttyready():inputready(n->aux);
 if(n->type==DEV&&n->aux==9)return b==WR&&audioready();
 if(n->type==DEV&&n->aux==10)return b==RD&&micready();
 return 1;}
 if(op==ISATTY){
  if(a>=NF||cur->fd[a]<0)return 0;
  if(files[cur->fd[a]].node==cons)return 1;
  if(NODE(files[cur->fd[a]].node).type==PTY)return !files[cur->fd[a]].slot;
  if(files[cur->fd[a]].node<=0||NODE(files[cur->fd[a]].node).type!=FIFO)return 0;
  for(int j=0;j<NP;j++)if(procs[j].state&&procs[j].pid==cur->session&&procs[j].fd[0]==cur->fd[a])return 1;
  return 0;
 }
	if (op == LSEEK) {
		if(a>=NF||cur->fd[a]<0)return -9;
		return seekfile(files+cur->fd[a],(int)b,c);
	}
	if (op == PIPE)
		return pipefd(a);
	if (op == GETCWD) {
		char rev[PATH];
		int at = PATH - 1;
		rev[at] = 0;
		i = cur->cwd;
		if(!under(i,pathroot()))return -2;
        for (uint depth = 0; i != pathroot(); depth++) {
			if (i < 1 || (uint)i >= nodecap || depth >= nodecap)
				return -1;
			for (e = 0; (uint)e < namecap && ENT(e).ino != i; e++);
			if ((uint)e == namecap)
				return -1;
			int l = len(ENT(e).name);
			if (at < l + 1)
				return -34;
			at -= l;
			memcpy(rev + at, ENT(e).name, l);
			rev[--at] = '/';
			i = ENT(e).dir;
		}
		if (at == PATH - 1)
			rev[--at] = '/';
		uint l = PATH - at;
		if(l>b)return -34;
        if(!valid(a,l,1))return -14;
		memcpy((void *)a, rev + at, l);
		return 0;
	}
	if (op == READ || op == WRITE || op == CLOSE || op == DUP || op == READDIR) {
		if (a >= NF || cur->fd[a] < 0){if(op==READ)cur->tty_read_active=0;return -1;}
        struct file *f = &files[cur->fd[a]];
        if(op==READ&&(NODE(f->node).type!=PTY||!c||cur->tty_read_file!=cur->fd[a]))cur->tty_read_active=0;
		if (op == CLOSE) {
			shut(cur, a);
			return 0;
		}
		if (op == DUP) {
			int j = (int)b == -1 ? fdslot(0) : (int)b;
			if (j < 0 || j >= NF)
				return -1;
			if (j != (int)a) {
				shut(cur, j);
				cur->fd[j] = cur->fd[a];
				f->refs++;
			}
			return j;
		}
		if (op == READDIR) {
			if (c>1 || !valid(b,c?sizeof(struct dirent60):sizeof(struct dirent),1) || NODE(f->node).type != DIR)
				return -1;
			while ((uint)f->pos < namecap) {
				struct dent *en = nameat(f->pos); f->pos++;
				if (en->ino && en->dir == f->node) {
					if(!c&&len(en->name)>31)return -36;
                    copy((char *)b, en->name, c?61:32);
                    stamp(nodeat(f->node),1);
					return 1;
				}
			}
			return 0;
		}
		if (c > TOP-BASE || !valid(b, c, op == READ)){if(op==READ)cur->tty_read_active=0;return -1;}
		return transfer(f, op == WRITE, (char *)b, c);
	}
	if (ustr(a, path, PATH) < 0)
		return op==UTIMENS?-14:-1;
	if(op==SYMLINK){
        if(ustr(b,other,PATH)<0)return -22;
        d=walkat(base,path,1,last);if(d<1)return d;if(NODE(d).diskino&&!diskwritable)return -30;if(reserved_tree(d))return -13;
        return newlink(base,path,other);
    }
    if(op==READLINK){
        i=walkat(base,path,2,0);if(i<1)return i;
        if(NODE(i).type!=LNK)return -22;
        uint n=NODE(i).size;if(n>c)n=c;
        if(!c||!valid(b,n,1))return -22;
        int r=contents(i,0,(void*)b,n);if(r>0)stamp(nodeat(i),1);return r;
    }
    if(op==ACCESSX){
        if(b>7)return -22;
        uint uid=cur->uid,gid=cur->gid;
        if(!(flags&MX_AT_EACCESS)){cur->uid=cur->ruid;cur->gid=cur->rgid;}
        i=walkat(base,path,flags&MX_AT_NOFOLLOW?2:0,0);int ok=i>0 && permitted(nodeat(i),b);
        cur->uid=uid;cur->gid=gid;
        if(i>0&&NODE(i).diskino&&(b&2)&&!diskwritable)return -30;
        return ok?0:i<1?i:-13;
    }
    int nofollow=op==UNLINK||op==RMDIR||op==LSTATX||(op==LINK&&!(flags&MX_AT_FOLLOW))||(flags&MX_AT_NOFOLLOW);
    i = walkat(base,path,nofollow?2:0,0);
	if (op == OPEN || op == OPENMODE) {
        int extended = op == OPENMODE;
        if (extended && (c & ~0777u)) return -22;
        if ((b & EXCL) && !(b & CREATE)) return -22;
        if ((b & EXCL) && walkat(base,path,2,0)>=1) return -17;
        if ((flags&MX_AT_DIRECTORY) && (b&CREATE)) return -22;
        if ((flags&MX_AT_DIRECTORY) && i>0 && NODE(i).type!=DIR && NODE(i).type!=LNK) return -20;
		if ((b & ~255u) || (b & 3) == 3 || ((b & (TRUNC | APPEND)) && !(b & 3)))
			return -22;
		int newfile=0;
		if (i == -2 && (b & CREATE)) {
			d = walkat(base,path,3,last);
			if(d<1)return d;
            if(NODE(d).diskino&&!diskwritable)return -30;
        if(reserved_tree(d)||!permitted(nodeat(d),3))return -13;
            if(NODE(d).diskino)i=diskcreate(d,last,REG,extended?(c&~cur->umask):0644,0);
            else i=create(d,last,REG,extended?(c&~cur->umask):0644,0,0);
            if(i<0)return NODE(d).diskino?i:-28;
            newfile=1;
            if(newfile){NODE(i).uid=cur->uid;NODE(i).gid=cur->gid;}
		}
		if (i < 1)
			return i;
		struct inode *n = nodeat(i);
        if(n->type==LNK)return -40;
        if(n->diskino&&(b&3)!=RD&&!diskwritable)return -30;
        if((flags&MX_AT_DIRECTORY)&&n->type!=DIR)return -20;
		if (!newfile && (b & 3) != WR && !permitted(n,4) && !(n->type==INFO && n->pid))
			return -13;
		if ((b & 3) != RD && n->type == DIR)return -21;
        if ((b & 3) != RD && !newfile && !permitted(n,2))return -13;
		if(n->type==FIFO)return fifo_open(i,b&(3|NONBLOCK|CLOEXEC));
        int fd = opened(i, b & (31|NONBLOCK|CLOEXEC));if(fd<0&&newfile&&!n->diskino)detach(entry(d,last));
		if(fd>=0&&(b&TRUNC)&&n->type==REG){
            if(n->diskino){int r=diskresize(i,0);if(r<0){shut(cur,fd);return r;}}
            else {clear(i);stamp(n,6);}
        }
		return fd;
	}
	if (op == MKFIFO) {
        if(b&~0777u||c)return -22;
        d=walkat(base,path,1,last);if(d<1)return d;
        if(NODE(d).diskino&&!diskwritable)return -30;
        if(reserved_tree(d)||!permitted(nodeat(d),3))return -13;
        if(entry(d,last)>=0)return -17;
        if(NODE(d).diskino){int r=diskcreate(d,last,FIFO,b&~cur->umask,0);return r<0?r:0;}
        i=create(d,last,FIFO,b&~cur->umask,0,0);if(i<1)return -28;
        NODE(i).uid=cur->uid;NODE(i).gid=cur->gid;return 0;
    }
    if (op == MKDIR || op == MKDIRMODE) {
        if (op == MKDIRMODE && (b & ~01777u)) return -22;
		d = walkat(base,path,1,last);
		if(d<1)return d;
        if(NODE(d).diskino&&!diskwritable)return -30;
        if(reserved_tree(d)||!permitted(nodeat(d),3))return -13;
        if(entry(d,last)>=0)return -17;
        if(NODE(d).diskino){int r=diskcreate(d,last,DIR,op==MKDIRMODE?(b&~cur->umask):0755,0);return r<0?r:0;}
        i=create(d,last,DIR,op==MKDIRMODE?(b&~cur->umask):0755,0,0);
        if(i<1)return -28;NODE(i).uid=cur->uid;NODE(i).gid=cur->gid;return 0;
	}
	if (i < 1)
		return i;
	struct inode *n = nodeat(i);
	if(op==UTIMENS)return setfiletimes(i,b);
    if(op==CHROOT){
        if(cur->uid)return -1;
        if(n->type!=DIR)return -20;
        if(!permitted(n,1))return -13;

        int old=cur->cwd,oldroot=cur->root;
        n->refs+=2;cur->root=cur->cwd=i;
        NODE(old).refs--;collect(old);
        if(oldroot){NODE(oldroot).refs--;collect(oldroot);}
        return 0;
    }
	if (op == CHDIR) {
		if(n->type!=DIR)return -20;
        if(!permitted(n,1))return -13;
		int old = cur->cwd;
		n->refs++;
		cur->cwd = i;
		NODE(old).refs--;
		collect(old);
		return 0;
	}
    if (op == CHOWN) return changeowner(i,b,c);
    if (op == STAT || op == STATX || op==LSTATX) {
        if(op!=STAT&&c&&!valid(c,sizeof(n->time),1))return -14;
        if(op!=STAT && !valid(b,sizeof(struct mxstatx),1))return -1;
		if (!valid(b, sizeof(struct stat), 1))
			return -1;
		*(struct stat *)b = (struct stat) { n->type, n->mode, n->size, n->diskino?(int)n->disklinks:n->links, i };
        if(op!=STAT){struct mxstatx*x=(void*)b;x->uid=n->uid;x->gid=n->gid;if(c)memcpy((void*)c,n->time,sizeof(n->time));}
		return 0;
	}
	if (op == CHMOD) {
        if(n->diskino&&!diskwritable)return -30;
        if(n->type==LNK)return -38;
        if(b>(n->type==DIR?01777u:07777u))return -22;
        if((n->type!=REG&&n->type!=DIR&&n->type!=FIFO)||(cur->uid&&cur->uid!=n->uid)||(n->type==DIR&&reserved_tree(i)))return -13;
		if(n->diskino)return diskmeta(i,b,n->uid,n->gid,0);
        n->mode = b;stamp(n,4);
		return 0;
	}

	if (op == LINK) {
        if(n->diskino&&!diskwritable)return -30;
		if(n->type!=REG&&n->type!=LNK&&n->type!=FIFO)return -13;
        if(ustr(b,other,PATH)<0)return -14;
        d=walkat(base2,other,1,last);if(d<1)return d;
        if((NODE(d).diskino||n->diskino)&&!diskwritable)return -30;
        if(reserved_tree(d)||!permitted(nodeat(d),3))return -13;
        if(entry(d,last)>=0)return -17;
        if(NODE(d).diskino||n->diskino){if(!NODE(d).diskino||!n->diskino)return -18;return disklink(d,i,last);}
        return attach(d,i,last)>0?0:-28;
	}
	if (op == UNLINK || op == RMDIR) {
        if(n->diskino&&!diskwritable)return -30;
		d = walkat(base,path,1,last);
        if(d<1)return d;
        if(reserved_tree(d) || (n->type==DIR&&reserved_tree(i)))return -13;
		if (!permitted(nodeat(d),3))return -13;
        if((e = entry(d, last)) < 0 || ENT(e).ino != i)return -2;
		if(!mayremove(d,i))return -13;
        if(d==1&&NODE(1).diskino&&(n->type==DIR||eq(last,".xii-root")))return -16;
		if (op == RMDIR) {
			if (n->type != DIR)return -20;
            if(n->refs)return -16;
			for (uint j = 0; j < namecap; j++)
				if (ENT(j).ino && ENT(j).dir == i)
					return -39;
		} else if (n->type == DIR)
			return -21;
        if(n->diskino){
            if(!NODE(d).diskino)return -16;
            return diskremove(d,i,e,last);
        }
        detach(e);
        return 0;
	}
	return -1;
}

struct saved {
	ushort id, dir, mode, type;
	uint size;
	char name[32];
};
static ushort savedid[NMAX];
static uchar savedent[EMAX];
int snapshot(int saving)
{
	char data[256];
	int home = anchor("home");
	if (home < 1)
		return -1;
	memset(savedid, 0, sizeof(savedid));
	memset(savedent, 0, sizeof(savedent));
	struct saved rec = { 0 };
	uint next = 2;
	if (saving) {
		savedid[home] = 1;
		int changed;
		do {
			changed = 0;
			for (uint e = 0; e < namecap; e++) {
				struct dent *d = nameat(e);
				if (!d->ino || !savedid[d->dir] || savedent[e])
					continue;
				struct inode *n = nodeat(d->ino);
				if (n->type != REG && n->type != DIR && n->type!=LNK && n->type!=FIFO)
					return -1;
				memset(&rec, 0, sizeof(rec));
				rec.dir = savedid[d->dir];
				if(len(d->name)>31)memcpy(rec.name,d->name,32);else copy(rec.name,d->name,32);
				if (savedid[d->ino]) {
					rec.id = savedid[d->ino];
				} else {
					rec.id = savedid[d->ino] = next++;
					rec.type = n->type | 0x4000 | ((n->uid || n->gid)?0x8000:0);
					rec.mode = n->mode;
					rec.size = n->type==FIFO?0:n->size;
				}
				if (storageio(&rec, sizeof(rec)) < 0)
					return -1;
                if(rec.name[31]){char tail[29]={0};copy(tail,d->name+32,29);if(storageio(tail,sizeof(tail))<0)return -1;}
                if(rec.type&0x8000){uint ids[2]={n->uid,n->gid};if(storageio(ids,sizeof(ids))<0)return -1;}
                if(rec.type&0x4000&&storageio(n->time,sizeof(n->time))<0)return -1;
				for (uint off = 0; off < rec.size;) {
					uint m = rec.size - off;
					if (m > sizeof(data))
						m = sizeof(data);
					if (contents(d->ino, off, data, m) != (int)m
					    || storageio(data, m) < 0)
						return -1;
					off += m;
				}
				changed = savedent[e] = 1;
			}
		} while (changed);
		memset(&rec, 0, sizeof(rec));
		return storageio(&rec, sizeof(rec));
	}
	savedid[1] = home;
    loading_times=1;
	for (uint k = 0; k <= EMAX; k++) {
		if (storageio(&rec, sizeof(rec)) < 0)
			break;
		if (!rec.id) {
			extern int storagefinished(void);
			if (storagefinished()){loading_times=0;return 0;}
			break;
		}
		if (rec.id >= NMAX || rec.dir >= next || !rec.dir
		    || NODE(savedid[rec.dir]).type != DIR || rec.mode > ((rec.type&0x3fff)==DIR?01777:07777)
		    || !*rec.name)
			break;
		char fullname[61]={0};memcpy(fullname,rec.name,32);
        if(rec.name[31]){
            if(storageio(fullname+32,29)<0||fullname[60])break;
            for(int j=0;j<32;j++)if(!fullname[j])goto bad;
        }
        int slash = 0;
        for (char *s = fullname; *s; s++)
			slash |= *s == '/';
		if (slash)
			break;
		uint ids[2]={0,0};struct mxtime times[3]={{0}};
        if(rec.type&0x8000){rec.type&=0x7fff;if(!rec.type||storageio(ids,sizeof(ids))<0||ids[0]>2147483647u||ids[1]>2147483647u)break;}
        if(rec.type&0x4000){
            rec.type&=0x3fff;
            if(!rec.type||storageio(times,sizeof(times))<0)break;
            if(times[0].ns>=1000000000u||times[1].ns>=1000000000u||times[2].ns>=1000000000u)break;
        }
        int d = savedid[rec.dir], i;
		if (!rec.type) {
			if (rec.id >= next || (NODE(savedid[rec.id]).type != REG && NODE(savedid[rec.id]).type!=LNK && NODE(savedid[rec.id]).type!=FIFO) || rec.size
			    || attach(d, savedid[rec.id], fullname) < 0)
				break;
			i = savedid[rec.id];
		} else {
			if (rec.id != next || rec.size > PAGES * PAGE
			    || (rec.type != REG && rec.type != DIR && rec.type!=LNK && rec.type!=FIFO) || (rec.type==LNK&&(!rec.size||rec.size>=PATH)) || ((rec.type == DIR||rec.type==FIFO)&& rec.size))
				break;
			i = create(d, fullname, rec.type, rec.mode, 0, 0);
			if (i < 0)
				break;
			NODE(i).uid=ids[0];NODE(i).gid=ids[1];memcpy(NODE(i).time,times,sizeof(times));
            savedid[next++] = i;
		}
		int e = entry(d, fullname);
		if (e < 0)
			goto bad;
		savedent[e] = 1;
		for (uint off = 0; off < rec.size;) {
			uint m = rec.size - off;
			if (m > PAGE)
				m = PAGE;
			uchar *p = (void *)page();
			if (!p)
				goto bad;
			if (putpage(nodeat(i),off/PAGE,p)<0) { release(p); goto bad; }
			if (storageio(p, m) < 0)
				goto bad;
            if(rec.type==LNK){for(uint j=0;j<m;j++)if(!p[j])goto bad;}
			off += m;
			NODE(i).size = off;
		}
	}
      bad:for (uint e = 0; e < namecap; e++)
		if (savedent[e])
			detach(e);
    loading_times=0;
	return -1;
}

int vfsmeta(int node,struct vfsmeta *m)
{
	if(node<1||(uint)node>=nodecap||!NODE(node).type)return -1;
	struct inode *n=nodeat(node);
	m->type=n->type;m->mode=n->mode;m->size=(uint)n->size;
	m->uid=n->uid;m->gid=n->gid;
	m->atime=n->time[0].lo;m->mtime=n->time[1].lo;m->ctime=n->time[2].lo;
	return 0;
}

int vfsdir(int dir,int index,char *name,int *node)
{
	if(index<0)return -1;
	for(uint j=0;j<namecap;j++){
		if(!ENT(j).ino||ENT(j).dir!=dir)continue;
		if(index--==0){
			int k=0;
			while(k<60&&ENT(j).name[k]){name[k]=ENT(j).name[k];k++;}
			name[k]=0;*node=ENT(j).ino;
			return 1;
		}
	}
	return 0;
}

void storedevice(void)
{
	if ((mounted||minixwriteable()) && create(anchor("dev"), "storectl", DEV, 0200, 5, 0) < 0)
		panic("storage device");
}



static struct minixfs minixvolume;
static int minixcontents(uint id,uint off,void *dst,uint n)
{
    struct minixino ino;
    if(minixinode(&minixvolume,id,&ino)<0)return -5;
    return minixread(&minixvolume,&ino,off,dst,n);
}
static int minixnode(int dir,const char *name,uint id,const struct minixino *ino)
{
    int type;
    switch(ino->mode&0170000){case 0100000:type=REG;break;case 0040000:type=DIR;break;case 0120000:type=LNK;break;case 0010000:type=FIFO;break;default:return -38;}
    if(ino->size>PAGES*PAGE||(type==DIR&&(ino->size%64||ino->size>EMAX*64u))||
       (type==LNK&&(!ino->size||ino->size>=PATH))||(type==FIFO&&ino->size))return -38;
    if(type==LNK){
        char target[PATH];
        if(minixread(&minixvolume,ino,0,target,ino->size)!=(int)ino->size)return -5;
        for(uint i=0;i<ino->size;i++)if(!target[i])return -5;
    }
    int node=create(dir,name,type,ino->mode&07777,0,0);
    if(node<0)return -28;
    struct inode *n=nodeat(node);n->diskino=id;n->disklinks=ino->links;
    n->uid=ino->uid;n->gid=ino->gid;n->size=ino->size;
    n->time[0]=(struct mxtime){ino->atime,0,0};
    n->time[1]=(struct mxtime){ino->mtime,0,0};
    n->time[2]=(struct mxtime){ino->ctime,0,0};
    return node;
}
int minixmount(uint sectors,int (*readsector)(uint,void *))
{
    if(diskcontents||entry(1,"xii")>=0)return -16;
    int r=minixopen(&minixvolume,sectors,readsector);if(r<0)return r;
    struct minixino ino;
    if(minixinode(&minixvolume,1,&ino)<0)return -5;
    int root=minixnode(1,"xii",1,&ino);if(root<0)return root;

    for(uint d=2;d<nodecap;d++){
        struct inode *dn=nodeat(d);
        if(!dn->diskino||dn->type!=DIR||dn->aux)continue;
        dn->aux=1;
        struct minixino di;
        if(minixinode(&minixvolume,dn->diskino,&di)<0){r=-5;goto fail;}
        int dot=0,dotdot=0;
        for(uint off=0;off<di.size;off+=64){
            uchar ent[64];char name[61];
            if(minixread(&minixvolume,&di,off,ent,64)!=64){r=-5;goto fail;}
            uint id=(uint)ent[0]|(uint)ent[1]<<8|(uint)ent[2]<<16|(uint)ent[3]<<24;
            if(!id)continue;
            uint k=0;while(k<60&&ent[4+k]){name[k]=ent[4+k];if(name[k]=='/'){r=-5;goto fail;}k++;}name[k]=0;
            if(!k){r=-5;goto fail;}
            if(eq(name,".")){if(dot++||id!=dn->diskino){r=-5;goto fail;}continue;}
            if(eq(name,"..")){uint expect=d==root?1:NODE(parent(d)).diskino;if(dotdot++||id!=expect){r=-5;goto fail;}continue;}
            if(entry(d,name)>=0){r=-5;goto fail;}
            if(minixinode(&minixvolume,id,&ino)<0){r=-5;goto fail;}
            int existing=0;
            if((ino.mode&0170000)!=0040000&&ino.links>1)
                for(uint i=2;i<nodecap;i++)if(NODE(i).diskino==id){existing=i;break;}
            if(existing){if(NODE(existing).type==DIR){r=-5;goto fail;}if(attach(d,existing,name)<0){r=-28;goto fail;}continue;}
            r=minixnode(d,name,id,&ino);if(r<0)goto fail;
        }
        if(!dot||!dotdot){r=-5;goto fail;}
    }
    for(uint i=2;i<nodecap;i++)if(NODE(i).diskino){
        struct inode *n=nodeat(i);
        if(n->type==DIR){
            uint links=2;for(uint j=0;j<namecap;j++)if(ENT(j).ino&&ENT(j).dir==(int)i&&NODE(ENT(j).ino).type==DIR)links++;
            if(links!=n->disklinks){r=-5;goto fail;}
        }else if((uint)n->links!=n->disklinks){r=-5;goto fail;}
        n->aux=0;
    }
    diskcontents=minixcontents;return 0;
fail:

    for(uint i=0;i<namecap;i++)if(ENT(i).ino&&NODE(ENT(i).ino).diskino)detach(i);
    memset(&minixvolume,0,sizeof(minixvolume));return r;
}





static void discardtree(int id)
{
    for(uint j=0;j<namecap;j++)if(ENT(j).ino&&ENT(j).dir==id){
        if(NODE(ENT(j).ino).type==DIR)discardtree(ENT(j).ino);
        detach(j);
    }
}
int minixroot(void)
{
    int e=entry(1,"xii");if(e<0)return 0;
    int root=ENT(e).ino;
    if(NODE(root).diskino!=1||entry(root,".xii-root")<0)return 0;
    const char *dirs[]={"bin","etc","home","usr","var","tmp",0};
    const char *pseudo[]={"dev","kern","proc",0};
    for(int j=0;dirs[j];j++){
        int x=entry(root,dirs[j]);if(x<0||NODE(ENT(x).ino).type!=DIR)return -5;
    }
    {int x=entry(root,"xii");if(x<0||NODE(ENT(x).ino).type!=DIR)return -5;}
    int bin=ENT(entry(root,"bin")).ino;
    const char *programs[]={"init","sh",0};
    for(int j=0;programs[j];j++){
        int x=entry(bin,programs[j]);if(x<0||NODE(ENT(x).ino).type!=REG||!(NODE(ENT(x).ino).mode&0100))return -5;
    }
    for(int j=0;pseudo[j];j++){
        int old=entry(1,pseudo[j]),x=entry(root,pseudo[j]);
        if(old<0||NODE(ENT(old).ino).type!=DIR)return -5;
        if(x>=0){int id=ENT(x).ino;if(NODE(id).type!=DIR)return -5;
            for(uint k=0;k<namecap;k++)if(ENT(k).ino&&ENT(k).dir==id)return -5;}
    }
    for(uint j=0;j<namecap;j++)if(ENT(j).ino&&ENT(j).dir==1&&(int)j!=e){
        int keep=0;for(int k=0;pseudo[k];k++)if(eq(ENT(j).name,pseudo[k]))keep=1;
        if(!keep){if(NODE(ENT(j).ino).type==DIR)discardtree(ENT(j).ino);detach(j);}
    }
    for(int j=0;pseudo[j];j++){int x=entry(root,pseudo[j]);if(x>=0)detach(x);}
    NODE(1)=NODE(root);NODE(1).links=1;
    for(uint j=0;j<namecap;j++)if(ENT(j).ino&&ENT(j).dir==root)ENT(j).dir=1;
    ENT(e).ino=0;memset(nodeat(root),0,sizeof(NODE(root)));
    return 1;
}



static int (*diskmark)(int);
static uint diskorphans;
static int minixstart(void)
{
    if(!diskwritable||diskfault)return -30;
    if(!diskorphans&&diskmark(MARK_DIRTY)<0){diskfault=1;diskwritable=0;return -5;}
    return 0;
}
static int minixfinish(int r)
{
    if(r<0||diskmark(diskorphans?MARK_KEEP:MARK_CLEAN)<0){diskfault=1;diskwritable=0;return r<0?r:-5;}
    return 0;
}
static void minixrefresh(int id,const struct minixino *ino)
{
    struct inode *n=nodeat(id);
    n->mode=ino->mode&07777;if(n->type!=FIFO)n->size=ino->size;n->disklinks=ino->links;
    n->uid=ino->uid;n->gid=ino->gid;
    n->time[0]=(struct mxtime){ino->atime,0,0};
    n->time[1]=(struct mxtime){ino->mtime,0,0};
    n->time[2]=(struct mxtime){ino->ctime,0,0};
}
static void minixstamp(struct minixino *ino,int data)
{
    if(wall_valid&&!wall.hi){ino->ctime=wall.lo;if(data)ino->mtime=wall.lo;}
}
static int minixvwrite(int id,uint off,const void *data,uint n)
{
    struct minixino ino;
    if(NODE(id).type!=REG)return -22;
    if(off>PAGES*PAGE||n>PAGES*PAGE-off||off>minixvolume.maxsize||n>minixvolume.maxsize-off)return -27;
    if(minixinode(&minixvolume,NODE(id).diskino,&ino)<0)return -5;
    uint need=0;int r=minixneed(&minixvolume,&ino,off,n,&need);if(r<0)return r;
    r=minixspace(&minixvolume,0,need);if(r<0)return r;
    r=minixstart();if(r<0)return r;
    r=minixwrite(&minixvolume,&ino,off,data,n);
    if(!r){minixstamp(&ino,1);r=minixsave(&minixvolume,NODE(id).diskino,&ino);}
    r=minixfinish(r);if(r<0)return r;
    minixrefresh(id,&ino);return n;
}
static int minixvresize(int id,uint size)
{
    struct minixino ino;
    if(NODE(id).type!=REG||size>PAGES*PAGE||size>minixvolume.maxsize)return -22;
    if(minixinode(&minixvolume,NODE(id).diskino,&ino)<0)return -5;
    int r=minixstart();if(r<0)return r;
    r=minixresize(&minixvolume,&ino,size);
    if(!r){minixstamp(&ino,1);r=minixsave(&minixvolume,NODE(id).diskino,&ino);}
    r=minixfinish(r);if(!r)minixrefresh(id,&ino);return r;
}
static int minixvcreate(int dir,const char *name,int type,int mode,const char *target)
{
    struct minixino parent,ino={0};uint id;
    if(cur->uid>65535||cur->gid>65535)return -22;
    if(type!=DIR&&type!=REG&&type!=LNK&&type!=FIFO)return -38;
    if(minixinode(&minixvolume,NODE(dir).diskino,&parent)<0)return -5;
    if(type==DIR&&parent.links==65535)return -28;
    uint need=(type==DIR||type==LNK);int r=minixdirneed(&minixvolume,&parent,&need,EMAX*64u);if(r<0)return r;
    r=minixspace(&minixvolume,1,need);if(r<0)return r;
    int v=create(dir,name,type,mode,0,0);if(v<0)return -28;
    ino.mode=(type==DIR?0040000:type==LNK?0120000:type==FIFO?0010000:0100000)|mode;
    ino.links=type==DIR?2:1;ino.uid=cur->uid;ino.gid=cur->gid;
    if(wall_valid&&!wall.hi)ino.atime=ino.mtime=ino.ctime=wall.lo;
    r=minixstart();if(r<0){detach(entry(dir,name));return r;}
    r=minixallocino(&minixvolume,&ino,&id);
    if(!r&&type==DIR){
        r=minixdiradd(&minixvolume,&ino,".",id);
        if(!r)r=minixdiradd(&minixvolume,&ino,"..",NODE(dir).diskino);
        if(!r)parent.links++;
    }
    if(!r&&type==LNK)r=minixwrite(&minixvolume,&ino,0,target,len(target));
    if(!r)r=minixsave(&minixvolume,id,&ino);
    if(!r)r=minixdiradd(&minixvolume,&parent,name,id);
    if(!r){minixstamp(&parent,1);r=minixsave(&minixvolume,NODE(dir).diskino,&parent);}
    r=minixfinish(r);if(r<0){detach(entry(dir,name));return r;}
    NODE(v).diskino=id;minixrefresh(v,&ino);minixrefresh(dir,&parent);return v;
}


static int minixunlinkino(int id,struct minixino *ino)
{
    if(ino->links){minixstamp(ino,0);return minixsave(&minixvolume,NODE(id).diskino,ino);}
    if(NODE(id).refs){
        int r=minixsave(&minixvolume,NODE(id).diskino,ino);
        if(!r)diskorphans++;
        return r;
    }


    int r=minixsave(&minixvolume,NODE(id).diskino,ino);
    if(r<0)return r;
    return minixdropino(&minixvolume,NODE(id).diskino,ino);
}
static void minixvcollect(int id)
{
    if(!diskorphans||!diskwritable)return;
    struct minixino ino;
    int r=minixinode(&minixvolume,NODE(id).diskino,&ino);
    if(!r&&ino.links)r=-5;
    if(!r)r=minixdropino(&minixvolume,NODE(id).diskino,&ino);
    diskorphans--;
    minixfinish(r);
}
static int minixvremove(int dir,int id,int ent,const char *name)
{
    struct minixino parent,ino;
    if(minixinode(&minixvolume,NODE(dir).diskino,&parent)<0||minixinode(&minixvolume,NODE(id).diskino,&ino)<0)return -5;
    if(!ino.links||(NODE(id).type==DIR&&(ino.links!=2||parent.links<3)))return -5;
    int r=minixstart();if(r<0)return r;
    r=minixdirdel(&minixvolume,&parent,name,NODE(id).diskino);
    if(!r){
        if(NODE(id).type==DIR){parent.links--;ino.links=0;}else ino.links--;
        r=minixunlinkino(id,&ino);
    }
    if(!r){minixstamp(&parent,1);r=minixsave(&minixvolume,NODE(dir).diskino,&parent);}
    r=minixfinish(r);if(r<0)return r;
    minixrefresh(dir,&parent);minixrefresh(id,&ino);
    if(!NODE(id).refs&&!ino.links)NODE(id).diskino=0;
    detach(ent);return 0;
}
static int minixvlink(int dir,int id,const char *name)
{
    struct minixino parent,ino;
    if(minixinode(&minixvolume,NODE(dir).diskino,&parent)<0||minixinode(&minixvolume,NODE(id).diskino,&ino)<0)return -5;
    if(ino.links==65535)return -28;
    uint need=0;int r=minixdirneed(&minixvolume,&parent,&need,EMAX*64u);if(r<0)return r;
    r=minixspace(&minixvolume,0,need);if(r<0)return r;
    if(attach(dir,id,name)<0)return -28;
    r=minixstart();if(r<0){detach(entry(dir,name));return r;}
    ino.links++;minixstamp(&ino,0);r=minixsave(&minixvolume,NODE(id).diskino,&ino);
    if(!r)r=minixdiradd(&minixvolume,&parent,name,NODE(id).diskino);
    if(!r){minixstamp(&parent,1);r=minixsave(&minixvolume,NODE(dir).diskino,&parent);}
    r=minixfinish(r);if(r<0){detach(entry(dir,name));return r;}
    minixrefresh(dir,&parent);minixrefresh(id,&ino);return 0;
}
static int minixvmove(int src,int dst,int ent,int replace,const char *from,const char *to)
{
    struct minixino a,b,ino,v;int id=ENT(ent).ino, victim=replace>=0?ENT(replace).ino:0;
    if(minixinode(&minixvolume,NODE(src).diskino,&a)<0||minixinode(&minixvolume,NODE(id).diskino,&ino)<0)return -5;
    if(src!=dst&&minixinode(&minixvolume,NODE(dst).diskino,&b)<0)return -5;
    struct minixino *target=src==dst?&a:&b;
    int directory=NODE(id).type==DIR;
    if(victim&&minixinode(&minixvolume,NODE(victim).diskino,&v)<0)return -5;
    if(directory&&(a.links<3||(src!=dst&&target->links==65535&&!victim)))return -28;
    if(victim&&(!v.links||(directory&&(v.links!=2||target->links<3))))return -5;
    if(!victim&&src!=dst){uint need=0;int r=minixdirneed(&minixvolume,target,&need,EMAX*64u);if(r<0)return r;
        r=minixspace(&minixvolume,0,need);if(r<0)return r;}
    int r=minixstart();if(r<0)return r;
    if(victim){
        r=minixdirdel(&minixvolume,target,to,NODE(victim).diskino);
        if(!r){if(directory){target->links--;v.links=0;}else v.links--;r=minixunlinkino(victim,&v);}
    }
    if(!r)r=minixdirdel(&minixvolume,&a,from,NODE(id).diskino);
    if(!r)r=minixdiradd(&minixvolume,target,to,NODE(id).diskino);
    if(!r&&directory&&src!=dst){
        r=minixdirdel(&minixvolume,&ino,"..",NODE(src).diskino);
        if(!r)r=minixdiradd(&minixvolume,&ino,"..",NODE(dst).diskino);
        if(!r){a.links--;b.links++;}
    }
    if(!r){minixstamp(&a,1);r=minixsave(&minixvolume,NODE(src).diskino,&a);}
    if(!r&&src!=dst){minixstamp(&b,1);r=minixsave(&minixvolume,NODE(dst).diskino,&b);}
    if(!r){minixstamp(&ino,0);r=minixsave(&minixvolume,NODE(id).diskino,&ino);}
    r=minixfinish(r);if(r<0)return r;
    if(victim){minixrefresh(victim,&v);if(!NODE(victim).refs&&!v.links)NODE(victim).diskino=0;detach(replace);}
    ENT(ent).dir=dst;copy(ENT(ent).name,to,sizeof(ENT(ent).name));
    minixrefresh(src,&a);if(src!=dst)minixrefresh(dst,&b);minixrefresh(id,&ino);return 0;
}
static int minixvmeta(int id,uint mode,uint uid,uint gid,const struct mxtime *times)
{
    struct minixino ino;
    if(uid>65535||gid>65535)return -22;
    if(times&&(times[0].hi||times[1].hi||times[2].hi))return -75;
    if(minixinode(&minixvolume,NODE(id).diskino,&ino)<0)return -5;
    ino.mode=(ino.mode&0170000)|mode;ino.uid=uid;ino.gid=gid;
    if(times){ino.atime=times[0].lo;ino.mtime=times[1].lo;ino.ctime=times[2].lo;}
    else minixstamp(&ino,0);
    int r=minixstart();if(r<0)return r;
    r=minixfinish(minixsave(&minixvolume,NODE(id).diskino,&ino));
    if(!r)minixrefresh(id,&ino);
    return r;
}
int minixenable(int (*writer)(uint,const void *),int (*mark)(int))
{
    if(!diskcontents||!writer||!mark||diskfault)return -22;
    minixvolume.write=writer;diskmark=mark;
    diskwrite=minixvwrite;diskresize=minixvresize;diskcreate=minixvcreate;
    diskremove=minixvremove;disklink=minixvlink;diskmove=minixvmove;diskmeta=minixvmeta;diskcollect=minixvcollect;
    diskwritable=1;return 0;
}
int minixreclaim(void)
{
    struct minixino ino;int r=minixstart();
    for(uint id=2;!r&&(id=minixorphan(&minixvolume,id,&ino));id++){
        r=minixfinish(minixdropino(&minixvolume,id,&ino));if(!r)r=minixstart();
    }
    return minixfinish(r);
}
int minixwriteable(void){return diskwritable;}
void diskstats(struct buf *b)
{
    uint inodes,zones;
    if(!minixvolume.zones||minixusage(&minixvolume,&inodes,&zones))return;
    field(b,"capacity_kib",minixvolume.zones-minixvolume.first);
    field(b,"free_kib",zones);
    field(b,"disk_inodes",minixvolume.inodes);
    field(b,"free_disk_inodes",inodes);
}
