#include "platform.h"
#include "../../abi.h"
#include "../minixfs.h"

/* UEFI 2.10 section 5.3. Sector addresses and inclusive partition ends are 64-bit. */
struct header {
	char signature[8];
	uint32_t revision,size,crc,reserved;
	uint64_t self,alternate,first,last;
	uint8_t guid[16];
	uint64_t table;
	uint32_t entries,stride,table_crc;
} __attribute__((packed));
struct part { uint8_t type[16],guid[16]; uint64_t first,last; } __attribute__((packed));
static const uint8_t linux_fs[16]={0xaf,0x3d,0xc6,0x0f,0x83,0x84,0x72,0x47,0x8e,0x79,0x3d,0x69,0xd8,0x47,0x7d,0xe4};
static uint64_t offset;
static int (*reader)(uint64_t,void *);
static struct minixfs mounted;
static int (*writer)(uint64_t,const void *),(*mounted_writer)(uint64_t,const void *);
static struct { uint sector; uint8_t data[512]; } pending[128];
static size_t changes;
static int recovering,hold_dirty;
static int commit(int);
static int flush_stage(void);
static int marker_write(uint8_t);
#define ORPHAN_LIMIT 16
static uint orphan_ids[ORPHAN_LIMIT];
static size_t orphan_count;

static int (*mounted_reader)(uint64_t,void *);
static uint64_t mounted_offset;
static int mounted_sector(uint lba,void *dst)
{
	if (lba>=mounted.sectors) return -5;
	for (size_t i=0;i<changes;i++) if (pending[i].sector==lba) {
		__builtin_memcpy(dst,pending[i].data,512); return 0;
	}
	return mounted_reader(mounted_offset+lba,dst);
}
static int stage(uint lba,const void *src)
{
	if (lba<2 || lba>=mounted.sectors) return -5;
	size_t i=0;
	while (i<changes && pending[i].sector!=lba) i++;
	if (i==128) return -28;
	if (i==changes) changes++;
	pending[i].sector=lba;
	__builtin_memcpy(pending[i].data,src,512);
	return 0;
}
static int volume_state(uint8_t *state)
{
	uint8_t mark[512];
	if (!mounted_reader || mounted_reader(mounted_offset,mark)<0 ||
	    __builtin_memcmp(mark,"MINIXEL-AMD64FS1",16) || mark[16]>2) return -5;
	*state=mark[16];return 0;
}
static void enable_writes(void)
{
	uint8_t state;
	if (mounted_writer && !volume_state(&state) && !state) { mounted.write=stage;mounted.flush=flush_stage; }
}
static void recover_dirty_volume(void)
{
	uint8_t state;
	if (!mounted_writer || volume_state(&state)<0 || !state) return;
	mounted.write=stage;mounted.flush=flush_stage;recovering=1;
	int rc=minixrecover(&mounted);
	if (rc>=0 && (rc==1 || state==2) && flush_stage()>=0 && marker_write(0)>=0) {
		recovering=0;mounted.write=stage;mounted.flush=flush_stage;return;
	}
	put("MINIX recovery refused rc=");hex((uint64_t)(uint32_t)rc);put(" state=");hex(state);put("\n");
	recovering=0;mounted.write=NULL;mounted.flush=NULL;changes=0;
}
static int commit(int rc)
{
	if (rc>=0 && changes) {
		uint8_t mark[512];
		rc=mounted_sector(0,mark);
		if (!rc && __builtin_memcmp(mark,"MINIXEL-AMD64FS1",16)) rc=-5;
		if (!rc) {
			mark[16]=recovering?2:1;
			rc=mounted_writer(mounted_offset,mark);
			for (size_t i=0;!rc && i<changes;i++)
				rc=mounted_writer(mounted_offset+pending[i].sector,pending[i].data);
			if (!rc && !orphan_count && !recovering && !hold_dirty) {
				mark[16]=0; rc=mounted_writer(mounted_offset,mark);
			}
		}
		if (rc<0) mounted.write=NULL;
	} else if (rc>=0 && !changes && !orphan_count && !recovering && !hold_dirty && mounted_writer) {
		uint8_t mark[512];
		if (!mounted_sector(0,mark) && !__builtin_memcmp(mark,"MINIXEL-AMD64FS1",16) && mark[16]) {
			mark[16]=0;
			rc=mounted_writer(mounted_offset,mark);
			if (rc<0) mounted.write=NULL;
		}
	}
	changes=0;
	return rc;
}
static int flush_stage(void){return commit(0);}
static int reclaim_inode(uint id,struct minixino *ino)
{
	int old_recovering=recovering,old_hold=hold_dirty;
	recovering=1;hold_dirty=1;
	int rc=minixdropino(&mounted,id,ino);
	recovering=old_recovering;hold_dirty=old_hold;
	return rc;
}
static int marker_write(uint8_t state)
{
	uint8_t mark[512];
	if (!mounted_writer || !mounted_reader || mounted_reader(mounted_offset,mark)<0 ||
	    __builtin_memcmp(mark,"MINIXEL-AMD64FS1",16)) return -5;
	mark[16]=state;
	return mounted_writer(mounted_offset,mark);
}
static int fsread(uint lba,void *dst) { return reader(offset+lba,dst); }
static int equal(const void *a,const void *b,size_t n)
{
	const uint8_t *x=a,*y=b;
	while (n--) if (*x++!=*y++) return 0;
	return 1;
}
static uint32_t crc32(uint32_t crc,const uint8_t *p,size_t n)
{
	while (n--) {
		crc^=*p++;
		for (int bit=0;bit<8;bit++) crc=(crc>>1) ^ (0xedb88320u & -(crc&1));
	}
	return crc;
}
static int probe_table(uint64_t sectors,uint64_t where)
{
	uint8_t buf[512] __attribute__((aligned(8)));
	if (reader(where,buf)<0) return 0;
	struct header h=*(struct header *)buf;
	if (!equal(h.signature,"EFI PART",8) || h.revision!=0x10000 ||
	    h.size<sizeof(h) || h.size>512 || h.reserved || h.self!=where ||
	    h.alternate!=(where==1?sectors-1:1) || h.first>h.last || h.last>=sectors-1 ||
	    h.first<2 || !h.entries || h.stride<128 || (h.stride&(h.stride-1))) return 0;
	for (int i=16;i<20;i++) buf[i]=0;
	if (~crc32(~0u,buf,h.size)!=h.crc) return 0;
	uint64_t n=(uint64_t)h.entries*h.stride;
	if (n>16*1024*1024) return 0;
	uint64_t blocks=(n+511)/512;
	if (h.table<2 || h.table>=sectors-1 || blocks>sectors-1-h.table ||
	    (where==1 ? h.table+blocks>h.first : h.table<=h.last)) return 0;
	uint32_t crc=~0u;
	for (uint64_t pos=0;pos<n;pos+=512) {
		if (reader(h.table+pos/512,buf)<0) return 0;
		crc=crc32(crc,buf,n-pos<512?n-pos:512);
	}
	if (~crc!=h.table_crc) return 0;
	for (uint64_t pos=0;pos<n;pos+=h.stride) {
		if (reader(h.table+pos/512,buf)<0) return 0;
		const struct part *p=(void *)(buf+pos%512);
		if (!equal(p->type,linux_fs,16) || p->first<h.first || p->last>h.last ||
		    p->last<p->first || p->last-p->first>=UINT32_MAX) continue;
		struct minixfs fs;
		struct minixino root;
		uint8_t ent[64];
		offset=p->first;
		if (minixopen(&fs,p->last-p->first+1,fsread)==0 && minixinode(&fs,1,&root)==0 &&
		    minixread(&fs,&root,0,ent,sizeof(ent))==sizeof(ent) &&
		    equal(ent,"\1\0\0\0.\0",6)) {
			if (!mounted_reader) {
				mounted=fs;
				mounted_reader=reader; mounted_writer=writer;
				mounted_offset=offset;
				mounted.sector=mounted_sector;
			}
			put("GPT MINIX V3 root lba="); hex(offset); put("\n");
			break;
		}
	}
	return 1;
}
void probe_partitions(uint64_t sectors,int (*read_sector)(uint64_t,void *),int (*write_sector)(uint64_t,const void *))
{
	uint8_t mbr[512];
	reader=read_sector; writer=write_sector;
	if (sectors<6 || reader(0,mbr)<0 || mbr[510]!=0x55 || mbr[511]!=0xaa) return;
	for (int i=0;i<4;i++) if (mbr[450+i*16]==0xee) {
		if (!probe_table(sectors,1)) probe_table(sectors,sectors-1);
		break;
	}
}

struct file {
	struct minixino ino;
	uint64_t pos;
	int kind,refs,lock; uint id,flags;
	char kbuf[192];
};
static struct file files[16];
extern uint64_t kernel_ticks(void);
extern int task_pid_at(unsigned);
static int inode_open(uint id)
{
	for (unsigned i=0;i<16;i++)
		if (files[i].refs && (files[i].kind==2 || files[i].kind==3 || files[i].kind==5) && files[i].id==id)
			return 1;
	return 0;
}
static int orphan_find(uint id)
{
	for (unsigned i=0;i<ORPHAN_LIMIT;i++) if (orphan_ids[i]==id) return (int)i;
	return -1;
}
static int orphan_add(uint id)
{
	if (orphan_find(id)>=0) return -5;
	for (unsigned i=0;i<ORPHAN_LIMIT;i++) if (!orphan_ids[i]) {
		orphan_ids[i]=id; orphan_count++; return 0;
	}
	return -28;
}
static void orphan_remove(unsigned slot)
{
	orphan_ids[slot]=0; orphan_count--;
}
static void inode_stamp(struct minixino *ino,unsigned mask)
{
	uint32_t now;
	if (task_walltime(&now)) return;
	if (mask&1) ino->atime=now;
	if (mask&2) ino->mtime=now;
	if (mask&4) ino->ctime=now;
}
static int inode_access_as(const struct minixino *ino,unsigned need,uint32_t uid,uint32_t gid)
{
	if (!uid) {
		if ((need&1) && (ino->mode&0170000)!=0040000 && !(ino->mode&0111)) return 0;
		return 1;
	}
	unsigned bits=uid==ino->uid?(ino->mode>>6)&7:gid==ino->gid?(ino->mode>>3)&7:ino->mode&7;
	return (bits&need)==need;
}
static int inode_access(const struct minixino *ino,unsigned need)
{
	return inode_access_as(ino,need,task_uid(),task_gid());
}
static int sticky_delete(const struct minixino *parent,const struct minixino *obj)
{
	return !(parent->mode&01000) || !task_uid() || task_uid()==parent->uid || task_uid()==obj->uid;
}
int file_mode_access(unsigned mode,uint32_t fileuid,uint32_t filegid,unsigned need,
		     uint32_t uid,uint32_t gid)
{
	struct minixino ino={.mode=0100000|(mode&07777),.uid=fileuid,.gid=filegid};
	return inode_access_as(&ino,need,uid,gid) ? 0 : -13;
}
static char *u64(char *p,uint64_t v)
{
	char tmp[24]; int n=0;
	do { tmp[n++]='0'+v%10; v/=10; } while (v);
	while (n) *p++=tmp[--n];
	return p;
}
static int info_text(const char *path,char *b,size_t cap)
{
	char *p=b; uint64_t t=kernel_ticks();
	const char *s=0;
	if (!__builtin_strcmp(path,"/kern/version")) s="MINIXEL 0.4\n";
	else if (!__builtin_strcmp(path,"/kern/arch")) s="x86_64\n";
	else if (!__builtin_strcmp(path,"/kern/hostname")) s="minixel\n";
	else if (!__builtin_strcmp(path,"/kern/cpu")) s="vendor AMD64\n";
	else if (!__builtin_strcmp(path,"/kern/identity")) s="uid 0\ngid 0\nuser root\n";
	else if (!__builtin_strcmp(path,"/kern/boot")) s="loader el-torito-bios\nroot minix-v3\n";
	else if (!__builtin_strcmp(path,"/kern/uptime")) {
		p=(char*)__builtin_memcpy(p,"ticks ",6)+6; p=u64(p,t);
		p=(char*)__builtin_memcpy(p,"\nhz 100\nseconds ",sizeof("\nhz 100\nseconds ")-1)+sizeof("\nhz 100\nseconds ")-1;
		p=u64(p,t/100); *p++='\n'; *p=0; s=b;
	} else if (!__builtin_strcmp(path,"/kern/rtc")) {
		uint32_t seconds;
		if(task_walltime(&seconds))s="clock unavailable\n";
		else{p=(char*)__builtin_memcpy(p,"epoch ",6)+6;p=u64(p,seconds);*p++='\n';*p=0;s=b;}
	} else if (!__builtin_strcmp(path,"/kern/memory") || !__builtin_strcmp(path,"/kern/frames")) {
		uint64_t total=total_bytes(),free=free_bytes();
		p=(char*)__builtin_memcpy(p,"total ",6)+6; p=u64(p,total); p=(char*)__builtin_memcpy(p,"\nallocated ",11)+11;
		p=u64(p,total-free); p=(char*)__builtin_memcpy(p,"\nfree ",6)+6; p=u64(p,free); *p++='\n'; *p=0; s=b;
	} else return 0;
	size_t n=__builtin_strlen(s);
	if (n>=cap) n=cap-1;
	__builtin_memcpy(b,s,n); b[n]=0;
	return (int)n;
}
static long open_depth_as(const char *path,unsigned flags,unsigned mode,unsigned options,int depth,int bypass,
			  uint32_t uid,uint32_t gid)
{
	const char *input=path; char original[192];
	__builtin_strncpy(original,path,sizeof(original)-1); original[sizeof(original)-1]=0;
	if ((flags&3)==3 || (flags&~(3u|CREATE|TRUNC|APPEND|EXCL))) return -22;
	if ((flags&(TRUNC|APPEND)) && !(flags&3)) return -22;
	if ((flags&(3|CREATE|TRUNC)) && !mounted.write) return -30;
	int fd=3;
	while (fd<16 && files[fd].kind) fd++;
	if (fd==16) return -24;
	struct file f={0};
	if (!__builtin_strcmp(path,"/proc")) {
		if (flags&(3|CREATE)) return -30;
		f.kind=4;
	} else if (!__builtin_strncmp(path,"/proc/",6)) {
		const char *name=path+6;
		int pid=0;
		while (*name>='0' && *name<='9') {
			int digit=*name++-'0';
			if (pid>(INT32_MAX-digit)/10) return -2;
			pid=pid*10+digit;
		}
		if (!pid || __builtin_strcmp(name,"/cmdline")) return -2;
		int n=task_cmdline(pid,f.kbuf,sizeof(f.kbuf));
		if (n<0) return n;
		if (flags&(3|CREATE)) return -30;
		f.kind=1; f.ino.size=n;
	} else if (!__builtin_strcmp(path,"/dev/pts")) {
		if (flags&(3|CREATE)) return -30;
		f.kind=6;
	} else if (!__builtin_strncmp(path,"/kern/",6) && info_text(path,f.kbuf,sizeof(f.kbuf))>0) {
		if (flags&(3|CREATE)) return -30;
		f.kind=1; f.ino.size=__builtin_strlen(f.kbuf);
	} else {
		if (!mounted_reader || *path++!='/') return -2;
		uint ino=1;
		for (;;) {
			if (minixinode(&mounted,ino,&f.ino)<0) return -5;
			while (*path=='/') path++;
			if (!*path) break;
			if ((f.ino.mode&0170000)!=0040000) return -20;
			if (!inode_access_as(&f.ino,1,uid,gid)) return -13;
			const char *name=path;
			while (*path && *path!='/') path++;
			size_t n=path-name;
			if (n>60) return -36;
			uint parent=ino; ino=0;
			for (uint off=0; f.ino.size-off>=64; off+=64) {
				struct { uint id; char name[60]; } ent;
				if (minixread(&mounted,&f.ino,off,&ent,sizeof(ent))!=sizeof(ent)) return -5;
				if (ent.id && equal(name,ent.name,n) && (n==60 || !ent.name[n])) {
					ino=ent.id;
					break;
				}
			}
			if (!ino) {
				if (!(flags&CREATE) || *path) return -2;
				if (!inode_access_as(&f.ino,3,uid,gid)) return -13;
				struct minixino newino={.mode=0100000|(mode&0777),.links=1,
					.uid=task_uid(),.gid=task_gid()};
				inode_stamp(&newino,7);
				char leaf[61]={0}; __builtin_memcpy(leaf,name,n);
				int rc=minixallocino(&mounted,&newino,&ino);
				if (!rc) rc=minixdiradd(&mounted,&f.ino,leaf,ino);
				if (!rc) { inode_stamp(&f.ino,6); rc=minixsave(&mounted,parent,&f.ino); }
				rc=commit(rc);
				if (rc) return rc;
			} else if (!*path && (flags&(CREATE|EXCL))==(CREATE|EXCL)) return -17;
			const char *rest=path;
			while (*rest=='/') rest++;
			if (*rest && ino) {
				struct minixino node;
				if (minixinode(&mounted,ino,&node)<0) return -5;
				if ((node.mode&0170000)==0120000) {
					if (depth>=8) return -40;
					char link[192],full[192]; size_t used=0;
					uint size=node.size;
					if (size>=sizeof(link) || minixread(&mounted,&node,0,link,size)!=(int)size) return -5;
					link[size]=0;
					if (link[0]!='/') {
						used=(size_t)(name-input);
						if (used>=sizeof(full)) return -36;
						__builtin_memcpy(full,original,used);
					}
					if (used+size>=sizeof(full)) return -36;
					__builtin_memcpy(full+used,link,size); used+=size;
					if (*rest) {
						if (used && full[used-1]!='/') full[used++]='/';
						size_t tail=__builtin_strlen(rest);
						if (used+tail>=sizeof(full)) return -36;
						__builtin_memcpy(full+used,rest,tail); used+=tail;
					}
					full[used]=0;
					return open_depth_as(full,flags,mode,options,depth+1,bypass,uid,gid);
				}
			}
		}
		unsigned type=f.ino.mode&0170000;
		if (type==0120000 && (options&MX_AT_NOFOLLOW)) return -40;
		if (type==0120000 && depth<8) {
			char link[192],full[192];
			uint n=f.ino.size;
			if (n>=sizeof(link)) return -36;
			if (minixread(&mounted,&f.ino,0,link,n)!=(int)n) return -5;
			link[n]=0;
			if (link[0]=='/') {
				__builtin_strncpy(full,link,sizeof(full)-1); full[sizeof(full)-1]=0;
			} else {
				char *slash=0;
				for (char *q=original;*q;q++) if (*q=='/') slash=q;
				size_t base=slash ? (size_t)(slash-original)+1 : 1;
				if (base+__builtin_strlen(link)>=sizeof(full)) return -36;
				__builtin_memcpy(full,original,base);
				__builtin_strcpy(full+base,link);
			}
			return open_depth_as(full,flags,mode,options,depth+1,bypass,uid,gid);
		}
		if (type==0120000) return -40;
		if (type!=0100000 && type!=0040000) return -38;
		if ((options&MX_AT_DIRECTORY) && type!=0040000) return -20;
		if (type==0040000 && flags) return -21;
		if (!bypass) {
			unsigned need=((flags&3)!=WR?4:0)|((flags&3)!=RD?2:0);
			if (need && !inode_access_as(&f.ino,need,uid,gid)) return -13;
		}
		if (flags&TRUNC) {
			int rc=minixresize(&mounted,&f.ino,0);
			inode_stamp(&f.ino,6);
			if (!rc) rc=minixsave(&mounted,ino,&f.ino);
			if ((rc=commit(rc))) return rc;
		}
		f.id=ino; f.flags=flags;
		f.kind=type==0040000 ? 3 : type==0120000 ? 5 : 2;
	}
	f.refs=1;
	files[fd]=f;
	return fd;
}
static long open_depth(const char *path,unsigned flags,unsigned mode,unsigned options,int depth,int bypass)
{
	return open_depth_as(path,flags,mode,options,depth,bypass,task_uid(),task_gid());
}
long file_open(const char *path,unsigned flags) { return open_depth(path,flags,0644,0,0,0); }
long file_open_meta(const char *path,unsigned options) { return open_depth(path,0,0,options,0,1); }
long file_open_exec(const char *path) { return file_open_meta(path,0); }
long file_read(long fd,void *dst,size_t len)
{
	if (fd<3 || fd>=16 || !files[fd].kind) return -9;
	struct file *f=&files[fd];
	if (f->kind==3) return -21;
	if ((f->flags&3)==WR) return -9;
	if ((f->kind==2||f->kind==5) && minixinode(&mounted,f->id,&f->ino)<0) return -5;
	if (f->pos>=f->ino.size) return 0;
	if (len>f->ino.size-f->pos) len=f->ino.size-f->pos;
	if (f->kind==1) {
		const char *src=f->kbuf;
		for (size_t i=0;i<len;i++) ((char *)dst)[i]=src[f->pos+i];
	} else {
		int rc=minixread(&mounted,&f->ino,f->pos,dst,len);
		if (rc<0) return rc;
		len=rc;
	}
	f->pos+=len;
	return len;
}
long file_write(long fd,const void *src,size_t n)
{
	if (fd<3 || fd>=16 || files[fd].kind!=2 || !(files[fd].flags&3)) return -9;
	if (!mounted.write) return -30;
	struct file *f=files+fd;
	if (minixinode(&mounted,f->id,&f->ino)<0) return -5;
	uint64_t pos=(f->flags&APPEND)?f->ino.size:f->pos;
	if (!n) return 0;
	if (n>8192) n=8192;
	if (pos>mounted.maxsize || n>mounted.maxsize-pos) return -27;
	int rc=minixwrite(&mounted,&f->ino,pos,src,n);
	inode_stamp(&f->ino,6);
	if (!rc) rc=minixsave(&mounted,f->id,&f->ino);
	if ((rc=commit(rc))) return rc;
	f->pos=pos+n;
	return n;
}
long file_seek(long fd,long delta,int whence)
{
	if (fd<3 || fd>=16 || !files[fd].kind) return -9;
	struct file *f=&files[fd];
	if ((f->kind==2||f->kind==5) && minixinode(&mounted,f->id,&f->ino)<0) return -5;
	long start=0,result;
	if (whence==1) start=f->pos;
	else if (whence==2) start=f->ino.size;
	else if (whence!=0) return -22;
	if (__builtin_add_overflow(start,delta,&result) || result<0) return -22;
	return f->pos=result;
}
long file_close(long fd)
{
	if (fd<3 || fd>=16 || !files[fd].kind) return -9;
	struct file *f=files+fd;
	if (--f->refs) return 0;
	uint id=f->id; int kind=f->kind;
	f->kind=0;
	if ((kind==2 || kind==3 || kind==5) && !inode_open(id)) {
		int slot=orphan_find(id);
		if (slot>=0) {
			if (!mounted.write) return -30;
			struct minixino ino;
			int rc=minixinode(&mounted,id,&ino);
			if (rc<0 || ino.links) return rc<0 ? rc : -5;
			rc=reclaim_inode(id,&ino);
			if (rc) return commit(rc);
			orphan_remove((unsigned)slot);
			rc=commit(0);
			if (rc<0) { orphan_ids[slot]=id; orphan_count++; }
			return rc;
		}
	}
	return 0;
}

void file_retain(int fd) { files[fd].refs++; }

int file_executable(int fd) { return files[fd].kind==2 && inode_access(&files[fd].ino,1); }

static uint64_t ram_base,ram_size;
void ramdisk(uint64_t base,uint64_t bytes) { ram_base=base; ram_size=bytes; }
static int ram_sector(uint64_t lba,void *dst)
{
	if (lba>=ram_size/512) return -1;
	uint64_t addr=ram_base+lba*512;
	for (unsigned i=0;i<512;) {
		const uint8_t *p=physical_window(addr+i,0);
		if (!p) return -1;
		unsigned n=4096-((addr+i)&4095);
		if (n>512-i) n=512-i;
		for (unsigned j=0;j<n;j++) ((uint8_t *)dst)[i+j]=p[j];
		i+=n;
	}
	return 0;
}
static int ram_write(uint64_t lba,const void *src)
{
	if (lba>=ram_size/512) return -1;
	uint64_t addr=ram_base+lba*512;
	for (unsigned i=0;i<512;) {
		uint8_t *p=physical_window(addr+i,0);
		if (!p) return -1;
		unsigned n=4096-((addr+i)&4095);
		if (n>512-i) n=512-i;
		for (unsigned j=0;j<n;j++) p[j]=((const uint8_t *)src)[i+j];
		i+=n;
	}
	return 0;
}
int mount_boot_root(void)
{
	long fd=file_open("/bin/init",0);
	if (fd>=0) { file_close(fd); enable_writes(); if(!mounted.write)recover_dirty_volume(); return 1; }
	if (!ram_size) return 0;
	offset=0; reader=ram_sector;
	struct minixfs fs;
	if (minixopen(&fs,ram_size/512,fsread)) return 0;
	mounted=fs; mounted_reader=ram_sector; mounted_writer=ram_write; mounted_offset=0; mounted.sector=mounted_sector;
	enable_writes();
	return 2;
}


/* Resolve an absolute path to its parent directory and final inode. */
static int resolve_as(const char *path,uint *pino,struct minixino *parent,char leaf[61],uint *ino,
		      uint32_t uid,uint32_t gid)
{
	if (!mounted_reader || *path!='/') return -2;
	uint cur=1;
	if (minixinode(&mounted,1,parent)<0) return -5;
	const char *p=path;
	for (;;) {
		while (*p=='/') p++;
		if (!*p) { *pino=cur; leaf[0]=0; *ino=cur; return 0; }
		if (!inode_access_as(parent,1,uid,gid)) return -13;
		const char *n=p;
		while (*p && *p!='/') p++;
		size_t len=p-n;
		if (len>60) return -36;
		uint next=0;
		for (uint off=0; parent->size-off>=64; off+=64) {
			struct { uint id; char name[60]; } ent;
			if (minixread(&mounted,parent,off,&ent,sizeof(ent))!=sizeof(ent)) return -5;
			if (ent.id && equal(n,ent.name,len) && (len==60 || !ent.name[len])) { next=ent.id; break; }
		}
		while (*p=='/') p++;
		if (!*p) {
			*pino=cur; __builtin_memset(leaf,0,61);
			__builtin_memcpy(leaf,n,len);
			*ino=next;
			return 0;
		}
		if (!next) return -2;
		struct minixino d;
		if (minixinode(&mounted,next,&d)<0) return -5;
		if ((d.mode&0170000)!=0040000) return -20;
		cur=next; *parent=d;
	}
}
static int resolve(const char *path,uint *pino,struct minixino *parent,char leaf[61],uint *ino)
{
	return resolve_as(path,pino,parent,leaf,ino,task_uid(),task_gid());
}
static int path_dir(const char *path,uint *pino,struct minixino *parent,char leaf[61])
{
	uint ino;
	int rc=resolve(path,pino,parent,leaf,&ino);
	if (rc) return rc;
	if (!leaf[0] || !__builtin_strcmp(leaf,".") || !__builtin_strcmp(leaf,"..")) return -22;
	if (parent->size>mounted.maxsize) return -5;
	if (!inode_access(parent,3)) return -13;
	return 0;
}
static int exists(uint dir,const char *name)
{
	struct minixino d;
	if (minixinode(&mounted,dir,&d)<0) return 0;
	for (uint off=0; d.size-off>=64; off+=64) {
		struct { uint id; char name[60]; } ent;
		if (minixread(&mounted,&d,off,&ent,sizeof(ent))!=sizeof(ent)) return 0;
		if (ent.id && equal(name,ent.name,__builtin_strlen(name)) && (__builtin_strlen(name)==60 || !ent.name[__builtin_strlen(name)])) return 1;
	}
	return 0;
}
int file_mkdir(const char *path,unsigned mode)
{
	if (!mounted.write) return -30;
	uint pino,id; struct minixino parent,dir={0}; char leaf[61];
	int rc=path_dir(path,&pino,&parent,leaf);
	if (rc) return rc;
	if (exists(pino,leaf)) return -17;
	if (parent.links==65535) return -28;
	mode&=07777; if (!mode) mode=0777;
	dir.mode=0040000|mode; dir.links=2; dir.uid=task_uid(); dir.gid=task_gid();
	inode_stamp(&dir,7);
	rc=minixallocino(&mounted,&dir,&id);
	if (!rc) rc=minixdiradd(&mounted,&dir,".",id);
	if (!rc) rc=minixdiradd(&mounted,&dir,"..",pino);
	if (!rc) rc=minixsave(&mounted,id,&dir);
	if (!rc) rc=minixdiradd(&mounted,&parent,leaf,id);
	if (!rc) { parent.links++; inode_stamp(&parent,6); rc=minixsave(&mounted,pino,&parent); }
	return commit(rc);
}
int file_unlink(const char *path)
{
	if (!mounted.write) return -30;
	uint pino,ino; struct minixino parent,obj; char leaf[61];
	int rc=path_dir(path,&pino,&parent,leaf);
	if (rc) return rc;
	rc=resolve(path,&pino,&parent,leaf,&ino);
	if (rc || !ino) return rc ? rc : -2;
	if (minixinode(&mounted,ino,&obj)<0) return -5;
	unsigned type=obj.mode&0170000;
	if (type==0040000) return -21;
	if (!sticky_delete(&parent,&obj)) return -1;
	if (!obj.links) return -5;
	int open=inode_open(ino);
	if (obj.links==1 && open && orphan_count>=ORPHAN_LIMIT) return -28;
	rc=minixdirdel(&mounted,&parent,leaf,ino);
	int orphaned=0;
	if (!rc) {
		--obj.links;
		if (obj.links) { inode_stamp(&obj,4); rc=minixsave(&mounted,ino,&obj); }
		else if (open) { orphaned=1; inode_stamp(&obj,4); rc=minixsave(&mounted,ino,&obj); }
		else {
			inode_stamp(&obj,4);rc=minixsave(&mounted,ino,&obj);
			if(!rc)rc=reclaim_inode(ino,&obj);
		}
	}
	if (!rc) { inode_stamp(&parent,6); rc=minixsave(&mounted,pino,&parent); }
	if (!rc && orphaned) rc=orphan_add(ino);
	return commit(rc);
}
int file_rmdir(const char *path)
{
	if (!mounted.write) return -30;
	uint pino,ino; struct minixino parent,obj; char leaf[61];
	int rc=path_dir(path,&pino,&parent,leaf);
	if (rc) return rc;
	rc=resolve(path,&pino,&parent,leaf,&ino);
	if (rc || !ino) return rc ? rc : -2;
	if (minixinode(&mounted,ino,&obj)<0) return -5;
	if ((obj.mode&0170000)!=0040000) return -20;
	if (!sticky_delete(&parent,&obj)) return -1;
	if (obj.links!=2) return -39;
	int orphaned=inode_open(ino);
	if (orphaned && orphan_count>=ORPHAN_LIMIT) return -28;
	rc=minixdirdel(&mounted,&parent,leaf,ino);
	if (!rc) { obj.links=0; inode_stamp(&obj,4); rc=minixsave(&mounted,ino,&obj); }
	if (!rc) { parent.links--; inode_stamp(&parent,6); rc=minixsave(&mounted,pino,&parent); }
	if (!rc && !orphaned) rc=reclaim_inode(ino,&obj);
	if (!rc && orphaned) rc=orphan_add(ino);
	return commit(rc);
}
static int directory_parent(uint id,uint *parent_id)
{
	struct minixino dir,parent;
	if (minixinode(&mounted,id,&dir)<0 || (dir.mode&0170000)!=0040000 || dir.size%64) return -5;
	uint dot=0,dotdot=0;
	for (uint off=0;off<dir.size;off+=64) {
		struct { uint id; char name[60]; } ent;
		if (minixread(&mounted,&dir,off,&ent,sizeof(ent))!=sizeof(ent)) return -5;
		if (!ent.id) continue;
		if (ent.name[0]=='.' && !ent.name[1]) {
			if (dot) return -5;
			dot=ent.id;
		} else if (ent.name[0]=='.' && ent.name[1]=='.' && !ent.name[2]) {
			if (dotdot) return -5;
			dotdot=ent.id;
		}
	}
	if (dot!=id || !dotdot) return -5;
	if (id==1) {
		if (dotdot!=1) return -5;
	} else {
		if (dotdot==id || minixinode(&mounted,dotdot,&parent)<0 ||
		    (parent.mode&0170000)!=0040000) return -5;
	}
	*parent_id=dotdot;
	return 0;
}
static int directory_empty(uint id,uint expected_parent)
{
	uint parent_id;
	if (directory_parent(id,&parent_id)<0 || parent_id!=expected_parent) return -5;
	struct minixino dir;
	if (minixinode(&mounted,id,&dir)<0) return -5;
	for (uint off=0;off<dir.size;off+=64) {
		struct { uint id; char name[60]; } ent;
		if (minixread(&mounted,&dir,off,&ent,sizeof(ent))!=sizeof(ent)) return -5;
		if (!ent.id) continue;
		if (ent.name[0]=='.' && !ent.name[1] && ent.id==id) continue;
		if (ent.name[0]=='.' && ent.name[1]=='.' && !ent.name[2] && ent.id==expected_parent) continue;
		return -39;
	}
	return dir.links==2 ? 0 : -5;
}
static int directory_move_cycle(uint id,uint destination_parent)
{
	for (uint depth=0;depth<=mounted.inodes;depth++) {
		if (destination_parent==id) return -22;
		if (destination_parent==1) {
			uint root_parent;
			int rc=directory_parent(1,&root_parent);
			return rc ? rc : root_parent==1 ? 0 : -5;
		}
		uint parent_id;
		int rc=directory_parent(destination_parent,&parent_id);
		if (rc) return rc;
		destination_parent=parent_id;
	}
	return -5;
}
int file_rename(const char *oldpath,const char *newpath)
{
	if (!mounted.write) return -30;
	uint op,oi,np; struct minixino oparent,obj,nparent; char oleaf[61],nleaf[61];
	int rc=resolve(oldpath,&op,&oparent,oleaf,&oi);
	if (rc) return rc;
	if (oi==1 || !__builtin_strcmp(oleaf,".") || !__builtin_strcmp(oleaf,"..")) return -22;
	if (!oi || !oleaf[0]) return -2;
	if (!inode_access(&oparent,3)) return -13;
	if (minixinode(&mounted,oi,&obj)<0) return -5;
	if (!obj.links) return -5;
	rc=path_dir(newpath,&np,&nparent,nleaf);
	if (rc) return rc;
	if (op==np && !__builtin_strcmp(oleaf,nleaf)) return 0;
	uint replaced=0;
	rc=resolve(newpath,&np,&nparent,nleaf,&replaced);
	if (rc) return rc;
	if (replaced==oi) return 0;
	if (!sticky_delete(&oparent,&obj)) return -1;
	struct minixino victim={0};
	if (replaced) {
		if (minixinode(&mounted,replaced,&victim)<0) return -5;
		if (!victim.links) return -5;
		if (victim.links==1 && inode_open(replaced) && orphan_count>=ORPHAN_LIMIT) return -28;
		if (!sticky_delete(&nparent,&victim)) return -1;
		int source_dir=(obj.mode&0170000)==0040000;
		int target_dir=(victim.mode&0170000)==0040000;
		if (source_dir && !target_dir) return -20;
		if (!source_dir && target_dir) return -21;
	}
	int source_dir=(obj.mode&0170000)==0040000;
	if (source_dir) {
		uint source_parent;
		if (obj.links<2) return -5;
		rc=directory_parent(oi,&source_parent);
		if (rc || source_parent!=op) return rc ? rc : -5;
		rc=directory_move_cycle(oi,np);
		if (rc) return rc;
	}
	if (replaced && (victim.mode&0170000)==0040000) {
		rc=directory_empty(replaced,np);
		if (rc) return rc;
		if (nparent.links<3) return -5;
	}
	if (source_dir && oparent.links<3) return -5;
	if (source_dir && np!=op && nparent.links==65535 && !replaced) return -28;
	if (!replaced && np!=op) {
		uint need=0;
		rc=minixdirneed(&mounted,&nparent,&need,mounted.maxsize);
		if (rc) return rc;
		rc=minixspace(&mounted,0,need);
		if (rc) return rc;
	}
	struct minixino *newparent=np==op?&oparent:&nparent;
	int orphaned=0,drop_victim=0;
	if (replaced) {
		rc=minixdirdel(&mounted,newparent,nleaf,replaced);
		if (!rc) {
			if ((victim.mode&0170000)==0040000) { newparent->links--; victim.links=0; }
			else --victim.links;
			if (victim.links) {
				inode_stamp(&victim,4); rc=minixsave(&mounted,replaced,&victim);
			} else {
				orphaned=inode_open(replaced);drop_victim=!orphaned;
				inode_stamp(&victim,4);rc=minixsave(&mounted,replaced,&victim);
			}
		}
	}
	if (!rc) rc=minixdirdel(&mounted,&oparent,oleaf,oi);
	if (!rc) rc=minixdiradd(&mounted,newparent,nleaf,oi);
	if (!rc && source_dir && op!=np) {
		rc=minixdirdel(&mounted,&obj,"..",op);
		if (!rc) rc=minixdiradd(&mounted,&obj,"..",np);
		if (!rc) { oparent.links--; newparent->links++; }
	}
	if (!rc) { inode_stamp(&obj,4); rc=minixsave(&mounted,oi,&obj); }
	if (!rc) { inode_stamp(&oparent,6); rc=minixsave(&mounted,op,&oparent); }
	if (!rc && np!=op) { inode_stamp(newparent,6); rc=minixsave(&mounted,np,newparent); }
	if (!rc && drop_victim) rc=reclaim_inode(replaced,&victim);
	if (!rc && orphaned) rc=orphan_add(replaced);
	return commit(rc);
}
int file_link(const char *oldpath,const char *newpath)
{
	if (!mounted.write) return -30;
	uint op,oi,np; struct minixino oparent,obj,nparent; char oleaf[61],nleaf[61];
	if (resolve(oldpath,&op,&oparent,oleaf,&oi)) return -2;
	if (!oi) return -2;
	if (minixinode(&mounted,oi,&obj)<0) return -5;
	if ((obj.mode&0170000)==0040000) return -21;
	int rc=path_dir(newpath,&np,&nparent,nleaf);
	if (rc) return rc;
	if (exists(np,nleaf)) return -17;
	if (obj.links==65535) return -28;
	rc=minixdiradd(&mounted,&nparent,nleaf,oi);
	if (!rc) { inode_stamp(&nparent,6); rc=minixsave(&mounted,np,&nparent); }
	if (!rc) { obj.links++; inode_stamp(&obj,4); rc=minixsave(&mounted,oi,&obj); }
	return commit(rc);
}
int file_link_follow(const char *oldpath,const char *newpath)
{
	if (!mounted.write) return -30;
	long fd=open_depth(oldpath,0,0,0,0,1);
	if (fd<0) return (int)fd;
	struct file *f=files+fd; int rc=0;
	if (f->kind!=2) { rc=f->kind==3 ? -21 : -38; goto out; }
	uint oi=f->id,np; struct minixino obj,nparent; char nleaf[61];
	if (minixinode(&mounted,oi,&obj)<0) { rc=-5; goto out; }
	if ((obj.mode&0170000)==0040000) { rc=-21; goto out; }
	rc=path_dir(newpath,&np,&nparent,nleaf);
	if (rc) goto out;
	if (exists(np,nleaf)) { rc=-17; goto out; }
	if (obj.links==65535) { rc=-28; goto out; }
	rc=minixdiradd(&mounted,&nparent,nleaf,oi);
	if (!rc) { inode_stamp(&nparent,6); rc=minixsave(&mounted,np,&nparent); }
	if (!rc) { obj.links++; inode_stamp(&obj,4); rc=minixsave(&mounted,oi,&obj); }
	rc=commit(rc);
out:
	file_close(fd); return rc;
}
int file_symlink(const char *target,const char *path)
{
	if (!mounted.write) return -30;
	uint pino,id; struct minixino parent,obj={0}; char leaf[61];
	int rc=path_dir(path,&pino,&parent,leaf);
	if (rc) return rc;
	if (exists(pino,leaf)) return -17;
	obj.mode=0120777; obj.links=1; obj.uid=task_uid(); obj.gid=task_gid();
	inode_stamp(&obj,7);
	rc=minixallocino(&mounted,&obj,&id);
	if (!rc) rc=minixwrite(&mounted,&obj,0,target,__builtin_strlen(target));
	if (!rc) rc=minixsave(&mounted,id,&obj);
	if (!rc) rc=minixdiradd(&mounted,&parent,leaf,id);
	if (!rc) { inode_stamp(&parent,6); rc=minixsave(&mounted,pino,&parent); }
	return commit(rc);
}
int file_readlink(const char *path,char *out,unsigned cap)
{
	uint pino,ino; struct minixino parent,obj; char leaf[61];
	int rc=resolve(path,&pino,&parent,leaf,&ino);
	if (rc || !ino) return rc ? rc : -2;
	if (minixinode(&mounted,ino,&obj)<0) return -5;
	if ((obj.mode&0170000)!=0120000) return -22;
	if (cap>obj.size) cap=obj.size;
	rc=minixread(&mounted,&obj,0,out,cap);
	return rc;
}
int file_truncate(long fd,uint64_t length)
{
	if (fd<3 || fd>=16 || !files[fd].kind || !(files[fd].flags&3)) return -9;
	if (!mounted.write) return -30;
	struct file *f=files+fd;
	if (f->kind!=2) return -22;
	if (length>mounted.maxsize) return -27;
	if (minixinode(&mounted,f->id,&f->ino)<0) return -5;
	int rc=minixresize(&mounted,&f->ino,length);
	inode_stamp(&f->ino,6);
	if (!rc) rc=minixsave(&mounted,f->id,&f->ino);
	return commit(rc);
}
int file_readdir_rewind(long fd)
{
	if (fd<3 || fd>=16 || files[fd].kind!=3) return -20;
	files[fd].pos=0;
	return 0;
}

int file_stat(long fd,void *out)
{
	if (fd<3 || fd>=16 || !files[fd].kind) return -9;
	struct file *f=files+fd;
	if ((f->kind==2||f->kind==3||f->kind==5) && minixinode(&mounted,f->id,&f->ino)<0) return -5;
	int type=(f->kind==3||f->kind==4||f->kind==6) ? DIR : f->kind==5 ? LNK : REG;
	unsigned mode=(f->kind==4||f->kind==6) ? 0555 : f->kind<2 ? 0444 : f->ino.mode&07777;
	struct stat st={.type=type,.mode=mode,
		.size=f->ino.size,.links=f->kind<2 ? 1 : f->ino.links,.ino=f->id};
	__builtin_memcpy(out,&st,sizeof(st));
	return 0;
}
static void stat_times(const struct minixino *ino,struct mxtime *times)
{
	times[0]=(struct mxtime){ino->atime,0,0};
	times[1]=(struct mxtime){ino->mtime,0,0};
	times[2]=(struct mxtime){ino->ctime,0,0};
}
int file_statx(long fd,void *out,struct mxtime *times)
{
	int rc=file_stat(fd,out);
	if (rc) return rc;
	struct file *f=files+fd; struct mxstatx *x=out;
	x->uid=f->ino.uid; x->gid=f->ino.gid;
	if (times) stat_times(&f->ino,times);
	return 0;
}
static int stat_type(unsigned mode)
{
	switch (mode&0170000) {
	case 0040000: return DIR;
	case 0020000: case 0060000: return DEV;
	case 0010000: return FIFO;
	case 0120000: return LNK;
	default: return REG;
	}
}
static int file_lstat_path_as(const char *path,void *out,uint32_t uid,uint32_t gid)
{
	if (!__builtin_strcmp(path,"/proc") || !__builtin_strcmp(path,"/dev/pts") ||
	    !__builtin_strncmp(path,"/proc/",6) || !__builtin_strncmp(path,"/kern/",6)) {
		long fd=open_depth_as(path,0,0,0,0,1,uid,gid);
		if (fd<0) return (int)fd;
		int rc=file_stat(fd,out); file_close(fd); return rc;
	}
	size_t plen=__builtin_strlen(path);
	while (plen>1 && path[plen-1]=='/') plen--;
	if (plen==1 && path[0]=='/') {
		uint pino,ino; struct minixino parent,obj; char leaf[61];
		int rc=resolve_as("/",&pino,&parent,leaf,&ino,uid,gid);
		if (rc) return rc;
		if (minixinode(&mounted,ino,&obj)<0) return -5;
		struct stat st={.type=stat_type(obj.mode),.mode=obj.mode&07777,
			.size=obj.size,.links=obj.links,.ino=ino};
		__builtin_memcpy(out,&st,sizeof(st)); return 0;
	}
	size_t split=plen;
	while (split && path[split-1]!='/') split--;
	size_t leaflen=plen-split;
	if (!leaflen || leaflen>60) return -36;
	char parentpath[192],canonical[192],leaf[61];
	__builtin_memcpy(leaf,path+split,leaflen); leaf[leaflen]=0;
	if (split<=1) __builtin_strcpy(parentpath,"/");
	else { __builtin_memcpy(parentpath,path,split-1); parentpath[split-1]=0; }
	long dir=open_depth_as(parentpath,0,0,0,0,1,uid,gid);
	if (dir<0) return (int)dir;
	int pathrc=file_fdpath(dir,canonical,sizeof(canonical)); file_close(dir);
	if (pathrc) return pathrc;
	size_t n=__builtin_strlen(canonical),tail=__builtin_strlen(leaf);
	if (n+tail+(n>1?2:1)>sizeof(canonical)) return -36;
	if (n>1) canonical[n++]='/';
	__builtin_memcpy(canonical+n,leaf,tail+1);
	path=canonical;
	uint parentino,ino; struct minixino parent,obj; char resolvedleaf[61];
	int rc=resolve_as(path,&parentino,&parent,resolvedleaf,&ino,uid,gid);
	if (rc || !ino) return rc ? rc : -2;
	if (minixinode(&mounted,ino,&obj)<0) return -5;
	struct stat st={.type=stat_type(obj.mode),.mode=obj.mode&07777,
		.size=obj.size,.links=obj.links,.ino=ino};
	__builtin_memcpy(out,&st,sizeof(st));
	return 0;
}
int file_lstat_path(const char *path,void *out)
{
	return file_lstat_path_as(path,out,task_uid(),task_gid());
}
int file_stat_path(const char *path,void *out,int nofollow)
{
	if (nofollow) return file_lstat_path(path,out);
	long fd=open_depth(path,0,0,0,0,1);
	if (fd<0) return (int)fd;
	int rc=file_stat(fd,out); file_close(fd); return rc;
}
int file_statx_path(const char *path,void *out,struct mxtime *times,int nofollow)
{
	if (!nofollow) {
		long fd=open_depth(path,0,0,0,0,1);
		if (fd<0) return (int)fd;
		int rc=file_statx(fd,out,times); file_close(fd); return rc;
	}
	int rc=file_lstat_path(path,out);
	if (rc) return rc;
	struct stat *st=out; struct mxstatx *x=out;
	struct minixino ino;
	if (st->ino<=0 || (uint)st->ino>mounted.inodes || minixinode(&mounted,(uint)st->ino,&ino)<0) {
		x->uid=x->gid=0;
		if (times) __builtin_memset(times,0,3*sizeof(*times));
		return 0;
	}
	x->uid=ino.uid; x->gid=ino.gid;
	if (times) stat_times(&ino,times);
	return 0;
}
static int set_inode_times(uint id,const struct mxtime *times)
{
	struct mxtime current[2]={{0,0,MX_UTIME_NOW},{0,0,MX_UTIME_NOW}};
	if (!times) times=current;
	int omit[2],now_needed=0;
	for (int i=0;i<2;i++) {
		omit[i]=times[i].ns==MX_UTIME_OMIT;
		if (times[i].ns==MX_UTIME_NOW) now_needed=1;
		else if (!omit[i] && times[i].ns>=1000000000u) return -22;
		if (times[i].hi) return -75;
	}
	if (omit[0]&&omit[1]) return 0;
	uint32_t now=0; int clockrc=task_walltime(&now);
	if (now_needed && clockrc) return clockrc;
	if (!mounted.write) return -30;
	struct minixino ino;
	if (minixinode(&mounted,id,&ino)<0) return -5;
	unsigned type=ino.mode&0170000;
	if (type!=0100000&&type!=0040000&&type!=0120000&&type!=0010000) return -13;
	if (task_uid()!=0 && task_uid()!=ino.uid) {
		int explicit_time=(!omit[0] && times[0].ns!=MX_UTIME_NOW) ||
			(!omit[1] && times[1].ns!=MX_UTIME_NOW);
		if (explicit_time) return -1;
		if (!inode_access(&ino,2)) return -13;
	}
	if (!omit[0]) ino.atime=times[0].ns==MX_UTIME_NOW?now:times[0].lo;
	if (!omit[1]) ino.mtime=times[1].ns==MX_UTIME_NOW?now:times[1].lo;
	if (!clockrc) ino.ctime=now;
	return commit(minixsave(&mounted,id,&ino));
}
int file_utimens(long fd,const struct mxtime *times)
{
	if (fd<3 || fd>=16 || !files[fd].kind) return -9;
	struct file *f=files+fd;
	if (f->kind!=2 && f->kind!=3 && f->kind!=5) return -22;
	return set_inode_times(f->id,times);
}
int file_utimens_path(const char *path,const struct mxtime *times,int nofollow)
{
	uint id;
	if (nofollow) {
		struct stat st; int rc=file_lstat_path(path,&st);
		if (rc) return rc;
		id=st.ino;
	} else {
		long fd=open_depth(path,0,0,0,0,1);
		if (fd<0) return (int)fd;
		if (files[fd].kind!=2 && files[fd].kind!=3 && files[fd].kind!=5) {
			file_close(fd); return -22;
		}
		id=files[fd].id; file_close(fd);
	}
	return id ? set_inode_times(id,times) : -2;
}
static int set_inode_owner(uint id,uint32_t uid,uint32_t gid)
{
	if ((uid!=UINT32_MAX && uid>65535) || (gid!=UINT32_MAX && gid>65535)) return -22;
	if (!mounted.write) return -30;
	struct minixino ino;
	if (minixinode(&mounted,id,&ino)<0) return -5;
	unsigned type=ino.mode&0170000;
	if (type!=0100000&&type!=0040000&&type!=0120000&&type!=0010000) return -13;
	if (uid!=UINT32_MAX) ino.uid=uid;
	if (gid!=UINT32_MAX) ino.gid=gid;
	inode_stamp(&ino,4);
	return commit(minixsave(&mounted,id,&ino));
}
int file_chown_fd(int fd,uint32_t uid,uint32_t gid)
{
	if (fd<3 || fd>=16 || !files[fd].kind) return -9;
	struct file *f=files+fd;
	if (f->kind!=2 && f->kind!=3 && f->kind!=5) return -13;
	return set_inode_owner(f->id,uid,gid);
}
int file_chown_path(const char *path,uint32_t uid,uint32_t gid,int nofollow)
{
	uint id;
	if (nofollow) {
		struct stat st; int rc=file_lstat_path(path,&st);
		if (rc) return rc;
		if (st.ino<=0) return -13;
		id=(uint)st.ino;
	} else {
		long fd=open_depth(path,0,0,0,0,1);
		if (fd<0) return (int)fd;
		if (files[fd].kind!=2 && files[fd].kind!=3 && files[fd].kind!=5) {
			file_close(fd); return -13;
		}
		id=files[fd].id; file_close(fd);
	}
	return set_inode_owner(id,uid,gid);
}
int file_fdpath(int fd,char *out,size_t cap)
{
	if (fd<3 || fd>=16 || !files[fd].kind) return -9;
	struct file *f=files+fd;
	if (f->kind==4 || f->kind==6) {
		const char *path=f->kind==4?"/proc":"/dev/pts";
		size_t n=__builtin_strlen(path)+1;
		if (n>cap) return -36;
		__builtin_memcpy(out,path,n); return 0;
	}
	if (f->kind!=3) return -20;
	uint child=f->id,count=0;
	unsigned offsets[96],lengths[96]; char names[192]; size_t used=0;
	while (child!=1) {
		if (count==96) return -36;
		struct minixino dir,parent;
		if (minixinode(&mounted,child,&dir)<0 || (dir.mode&0170000)!=0040000) return -20;
		uint parentino=0;
		for (uint off=0;dir.size-off>=64;off+=64) {
			struct { uint id; char name[60]; } ent;
			if (minixread(&mounted,&dir,off,&ent,sizeof(ent))!=sizeof(ent)) return -5;
			if (ent.id && ent.name[0]=='.' && ent.name[1]=='.' && !ent.name[2]) { parentino=ent.id; break; }
		}
		if (!parentino || parentino==child || minixinode(&mounted,parentino,&parent)<0) return -5;
		unsigned n=0,found=0;
		for (uint off=0;parent.size-off>=64;off+=64) {
			struct { uint id; char name[60]; } ent;
			if (minixread(&mounted,&parent,off,&ent,sizeof(ent))!=sizeof(ent)) return -5;
			if (!ent.id || ent.id!=child ||
			    (ent.name[0]=='.' && (!ent.name[1] || (ent.name[1]=='.' && !ent.name[2])))) continue;
			while (n<60 && ent.name[n]) n++;
			if (!n || used+n>sizeof(names)) return -36;
			offsets[count]=used; lengths[count]=n;
			__builtin_memcpy(names+used,ent.name,n); used+=n; count++; found=1; break;
		}
		if (!found) return -5;
		child=parentino;
	}
	size_t need=1+used+(count?count-1:0)+1;
	if (need>cap) return -36;
	size_t at=0; out[at++]='/';
	while (count) {
		--count; size_t n=lengths[count];
		__builtin_memcpy(out+at,names+offsets[count],n); at+=n;
		if (count) out[at++]='/';
	}
	out[at]=0;
	return 0;
}
static unsigned access_type(int type)
{
	switch (type) {
	case DIR: return 0040000;
	case LNK: return 0120000;
	case FIFO: return 0010000;
	default: return 0100000;
	}
}
int file_access_path(const char *path,unsigned mode,int nofollow,uint32_t uid,uint32_t gid)
{
	struct stat st;
	struct minixino ino;
	int rc;
	if (mode>7) return -22;
	if (nofollow) {
		rc=file_lstat_path_as(path,&st,uid,gid);
		if (rc) return rc;
		if (st.ino>0 && (uint)st.ino<=mounted.inodes &&
		    minixinode(&mounted,(uint)st.ino,&ino)==0) { }
		else ino=(struct minixino){.mode=access_type(st.type)|st.mode,.uid=0,.gid=0};
	} else {
		long fd=open_depth_as(path,0,0,0,0,1,uid,gid);
		if (fd<0) return (int)fd;
		rc=file_stat(fd,&st);
		if (rc) { file_close(fd); return rc; }
		if (files[fd].kind==2 || files[fd].kind==3 || files[fd].kind==5) ino=files[fd].ino;
		else ino=(struct minixino){.mode=access_type(st.type)|st.mode,.uid=0,.gid=0};
		file_close(fd);
	}
	return inode_access_as(&ino,mode,uid,gid) ? 0 : -13;
}
int file_access(const char *path,unsigned mode)
{
	return file_access_path(path,mode,0,task_ruid(),task_rgid());
}
int file_chmod(long fd,unsigned mode)
{
	if (fd<3 || fd>=16 || !files[fd].kind) return -9;
	struct file *f=files+fd;
	if (!mounted.write || f->kind==1) return -30;
	if (minixinode(&mounted,f->id,&f->ino)<0) return -5;
	if (task_uid()!=0 && task_uid()!=f->ino.uid) return -1;
	f->ino.mode=(f->ino.mode&0170000)|(mode&07777);
	inode_stamp(&f->ino,4);
	return commit(minixsave(&mounted,f->id,&f->ino));
}
int file_readdir(long fd,char *out,unsigned cap)
{
	if (fd<3 || fd>=16 || !files[fd].kind) return -9;
	struct file *f=files+fd;
	if (f->kind==6) {
		while (f->pos<8) {
			unsigned i=f->pos++;
			if (!pty_index_used(i)) continue;
			if (cap<2) return -36;
			out[0]='0'+i; out[1]=0;
			return 1;
		}
		return 0;
	}
	if (f->kind==4) {
		while (f->pos<16) {
			int pid=task_pid_at(f->pos++);
			if (!pid) continue;
			char tmp[12]; int n=0;
			do { tmp[n++]='0'+pid%10; pid/=10; } while (pid);
			if ((unsigned)n>=cap) return -36;
			for (int i=0;i<n;i++) out[i]=tmp[n-1-i];
			out[n]=0;
			return 1;
		}
		return 0;
	}
	if (f->kind!=3) return -20;
	if (minixinode(&mounted,f->id,&f->ino)<0) return -5;
	while (f->pos+64<=f->ino.size) {
		struct { uint id; char name[60]; } ent;
		if (minixread(&mounted,&f->ino,f->pos,&ent,64)!=64) return -5;
		f->pos+=64;
		if (!ent.id || (ent.name[0]=='.' && (!ent.name[1] || (ent.name[1]=='.' && !ent.name[2])))) continue;
		unsigned n=0;
		while (n<60 && ent.name[n]) n++;
		if (n>=cap) return -36;
		__builtin_memcpy(out,ent.name,n); out[n]=0;
		return 1;
	}
	return 0;
}

int file_lock(int fd,unsigned flags)
{
	if (fd<3 || fd>=16 || !files[fd].kind) return -9;
	struct file *f=files+fd;
	unsigned mode=flags&~4u;
	if (f->kind!=2 || (mode!=1 && mode!=2 && mode!=8)) return -22;
	if (mode==8) { f->lock=0; return 0; }
	if ((unsigned)f->lock==mode) return 0;
	f->lock=0;
	for (unsigned i=3;i<16;i++)
		if (files+i!=f && files[i].kind==2 && files[i].id==f->id &&
		    files[i].lock && (mode==2 || files[i].lock==2))
			return (flags&4) ? -11 : -4096;
	f->lock=mode;
	return 0;
}

long file_open_mode(const char *path,unsigned flags,unsigned mode)
{
	return open_depth(path,flags,mode,0,0,0);
}
long file_open_options(const char *path,unsigned flags,unsigned mode,unsigned options)
{
	if (options&~(MX_AT_NOFOLLOW|MX_AT_DIRECTORY)) return -22;
	return open_depth(path,flags,mode,options,0,0);
}
int file_flags(int fd,unsigned flags,int set)
{
	if (fd<3 || fd>=16 || !files[fd].kind) return -9;
	if (set) files[fd].flags=(files[fd].flags&~(APPEND|NONBLOCK))|(flags&(APPEND|NONBLOCK));
	return files[fd].flags&(3|APPEND|NONBLOCK);
}
