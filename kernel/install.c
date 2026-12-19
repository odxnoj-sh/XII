#include "k.h"
#include "kernel/minixfs.h"

#define KERNEL_START 0x100000u
#define KERNEL_LBA 5u
#define ROOT_SECTORS 16384u
#define ROOT_BLOCKS (ROOT_SECTORS/2u)
#define ROOT_INODES 1024u
#define ROOT_IMAP 1u
#define ROOT_ZMAP 1u
#define ROOT_TABLE 4u
#define ROOT_FIRST (ROOT_TABLE+(ROOT_INODES*64u+1023u)/1024u)
#define BOOT_MAGIC "KINIXBP1"

extern uchar image_end[];
extern uchar bend[];
extern uchar _binary_build_mbr_bin_start[];
extern uchar _binary_build_mbr_bin_end[];
extern uchar _binary_build_installboot_bin_start[];
extern uchar _binary_build_installboot_bin_end[];

static uint installbase;
static uchar installbuf[1024];
static uchar installmap[1024];
static uchar installbootbuf[2048];

static void put32(uchar *p,uint v)
{
	p[0]=v;p[1]=v>>8;p[2]=v>>16;p[3]=v>>24;
}

static void put16(uchar *p,uint v)
{
	p[0]=v;p[1]=v>>8;
}

static int installsector(uint lba,void *dst)
{
	return rawread(installbase+lba,dst);
}

static int installwrite(uint lba,const void *src)
{
	return rawwrite(installbase+lba,src);
}

static int writesectors(uint lba,const void *src,uint n)
{
	const uchar *p=src;
	uchar buf[512];
	while(n){
		uint m=n>512?512:n;
		memset(buf,0,sizeof(buf));
		memcpy(buf,p,m);
		if(rawwrite(lba,buf)<0)return -5;
		lba++;p+=m;n-=m;
	}
	return 0;
}

static int writezeros(uint lba,uint n)
{
	uchar buf[512];
	memset(buf,0,sizeof(buf));
	while(n--)
		if(rawwrite(lba++,buf)<0)return -5;
	return 0;
}

static int addentry(struct minixfs *fs,struct minixino *dir,uint id,const char *name)
{
	uchar ent[64];
	uint n=len(name);
	if(!n||n>60)return -22;
	memset(ent,0,sizeof(ent));
	put32(ent,id);
	memcpy(ent+4,name,n);
	return minixwrite(fs,dir,dir->size,ent,64);
}

static void setinode(struct minixino *ino,uint mode,uint links,const struct vfsmeta *m)
{
	memset(ino,0,sizeof(*ino));
	ino->mode=mode;
	ino->links=links;
	if(m){
		ino->uid=m->uid;ino->gid=m->gid;
		ino->atime=m->atime;ino->mtime=m->mtime;ino->ctime=m->ctime;
	}
}

static int writefile(struct minixfs *fs,uint id,struct minixino *ino,int node,uint size)
{
	uint off=0;
	while(off<size){
		uint n=size-off;
		if(n>sizeof(installbuf))n=sizeof(installbuf);
		if(contents(node,off,installbuf,n)!=(int)n)return -5;
		int r=minixwrite(fs,ino,off,installbuf,n);
		if(r<0)return r;
		off+=n;
	}
	return minixsave(fs,id,ino);
}

static int writebytes(struct minixfs *fs,uint id,struct minixino *ino,const char *data,uint size)
{
	int r=minixwrite(fs,ino,0,data,size);
	if(r<0)return r;
	return minixsave(fs,id,ino);
}

static int makedir(struct minixfs *fs,struct minixino *parent,uint parentid,const char *name,const struct vfsmeta *m,int empty,int *subdirs)
{
	uint id;
	struct minixino ino;
	setinode(&ino,0040000u|(m->mode&07777),2,m);
	int r=minixallocino(fs,&ino,&id);
	if(r<0)return r;
	r=addentry(fs,parent,id,name);
	if(r<0)return r;
	r=addentry(fs,&ino,id,".");
	if(r<0)return r;
	r=addentry(fs,&ino,parentid,"..");
	if(r<0)return r;
	if(!empty)return -22;
	ino.links=2;
	r=minixsave(fs,id,&ino);
	if(r<0)return r;
	if(subdirs)(*subdirs)++;
	return 0;
}

static int builddir(struct minixfs *fs,struct minixino *dir,uint id,uint parent,int vfsnode,int isroot,int isbin,int skip)
{
	struct vfsmeta self;
	if(vfsmeta(vfsnode,&self)<0)return -5;
	int r=addentry(fs,dir,id,".");
	if(r<0)return r;
	r=addentry(fs,dir,parent,"..");
	if(r<0)return r;
	int subdirs=0;
	if(isroot){
		r=makedir(fs,dir,id,"kinix",&self,1,&subdirs);
		if(r<0)return r;
	}
	if(!skip){
		for(int i=0;;i++){
			char name[61];
			int child;
			r=vfsdir(vfsnode,i,name,&child);
			if(r<0)return r;
			if(!r)break;
			struct vfsmeta m;
			if(vfsmeta(child,&m)<0)return -5;
			if(isbin&&eq(name,"setup-kinix"))continue;
			if(m.type==DIR){
				struct minixino sub;
				uint sid;
				setinode(&sub,0040000u|(m.mode&07777),2,&m);
				r=minixallocino(fs,&sub,&sid);
				if(r<0)return r;
				r=addentry(fs,dir,sid,name);
				if(r<0)return r;
				int childskip=isroot&&(eq(name,"dev")||eq(name,"kern")||eq(name,"proc"));
				int childbin=isroot&&eq(name,"bin");
				r=builddir(fs,&sub,sid,id,child,0,childbin,childskip);
				if(r<0)return r;
				subdirs++;
			} else if(m.type==REG){
				struct minixino file;
				uint fid;
				setinode(&file,0100000u|(m.mode&07777),1,&m);
				r=minixallocino(fs,&file,&fid);
				if(r<0)return r;
				r=addentry(fs,dir,fid,name);
				if(r<0)return r;
				r=writefile(fs,fid,&file,child,m.size);
				if(r<0)return r;
			}
		}
	}
	if(isroot){
		struct vfsmeta marker=self;
		struct minixino ino;
		uint mid;
		setinode(&ino,0100000u|0444,1,&marker);
		r=minixallocino(fs,&ino,&mid);
		if(r<0)return r;
		r=addentry(fs,dir,mid,".kinix-root");
		if(r<0)return r;
		r=writebytes(fs,mid,&ino,"KINIX root v1\n",14);
		if(r<0)return r;
	}
	dir->links=2+subdirs;
	return minixsave(fs,id,dir);
}

static int formatroot(void)
{
	struct minixfs fs;
	memset(&fs,0,sizeof(fs));
	fs.sectors=ROOT_SECTORS;
	fs.inodes=ROOT_INODES;
	fs.imap=ROOT_IMAP;
	fs.zmap=ROOT_ZMAP;
	fs.first=ROOT_FIRST;
	fs.itable=ROOT_TABLE;
	fs.maxsize=0x7fffffffu;
	fs.zones=ROOT_BLOCKS;
	fs.sector=installsector;
	fs.write=installwrite;
	uchar super[512];
	memset(super,0,sizeof(super));
	put32(super,ROOT_INODES);
	put16(super+6,ROOT_IMAP);
	put16(super+8,ROOT_ZMAP);
	put16(super+10,ROOT_FIRST);
	put16(super+12,0);
	put32(super+16,0x7fffffffu);
	put32(super+20,ROOT_BLOCKS);
	put16(super+24,0x4d5a);
	put16(super+28,1024);
	if(installwrite(2,super)<0)return -5;
	if(installwrite(3,super)<0)return -5;
	memset(installmap,0xff,sizeof(installmap));
	for(uint bit=1;bit<=ROOT_INODES;bit++)installmap[bit>>3]&=~(1u<<(bit&7));
	if(installwrite(4,installmap)<0||installwrite(5,installmap+512)<0)return -5;
	memset(installmap,0xff,sizeof(installmap));
	for(uint bit=1;bit<=ROOT_BLOCKS-ROOT_FIRST;bit++)installmap[bit>>3]&=~(1u<<(bit&7));
	if(installwrite(6,installmap)<0||installwrite(7,installmap+512)<0)return -5;
	memset(installbuf,0,sizeof(installbuf));
	for(uint lba=ROOT_TABLE*2;lba<ROOT_FIRST*2;lba++)
		if(installwrite(lba,installbuf)<0)return -5;
	struct vfsmeta rootmeta;
	if(vfsmeta(1,&rootmeta)<0)return -5;
	uint id;
	struct minixino root;
	setinode(&root,0040000u|(rootmeta.mode&07777),2,&rootmeta);
	int r=minixallocino(&fs,&root,&id);
	if(r<0)return r;
	if(id!=1)return -5;
	r=builddir(&fs,&root,id,id,1,1,0,0);
	if(r<0)return r;
	r=minixsave(&fs,id,&root);
	if(r<0)return r;
	return 0;
}

static int patchboot(uint kblocks,uint required)
{
	uint n=(uint)(_binary_build_installboot_bin_end-_binary_build_installboot_bin_start);
	if(!n||n>sizeof(installbootbuf))return -28;
	memset(installbootbuf,0,sizeof(installbootbuf));
	memcpy(installbootbuf,_binary_build_installboot_bin_start,n);
	uint at=sizeof(installbootbuf);
	for(uint i=0;i+16<=n;i++)
		if(!memcmp(installbootbuf+i,BOOT_MAGIC,8)){at=i;break;}
	if(at==sizeof(installbootbuf))return -38;
	put16(installbootbuf+at+8,kblocks);
	put32(installbootbuf+at+12,required);
	return writesectors(1,installbootbuf,sizeof(installbootbuf));
}

int installrun(void)
{
	uint capacity=storagecapacity();
	uint klen=(uint)(image_end-(uchar *)KERNEL_START);
	uint ksecs=(klen+511)/512;
	uint kblocks=(klen+2047)/2048;
	uint rootlba=(KERNEL_LBA+ksecs+2047)&~2047u;
	if(!capacity||kblocks>8192||rootlba<2048)return -5;
	if(capacity<rootlba+ROOT_SECTORS||rootlba+ROOT_SECTORS>0x10000000u)return -28;
	uint required=(uint)bend;
	if(required<0x100000u||required>0x10000000u)return -5;
	installbase=rootlba;
	int r=formatroot();
	if(r<0)return r;
	r=writesectors(KERNEL_LBA,(const void *)KERNEL_START,klen);
	if(r<0)return r;
	uint kend=KERNEL_LBA+kblocks*4;
	uint ksec=KERNEL_LBA+ksecs;
	r=writezeros(ksec,kend-ksec);
	if(r<0)return r;
	r=patchboot(kblocks,required);
	if(r<0)return r;
	uchar mbr[512];
	uint mlen=(uint)(_binary_build_mbr_bin_end-_binary_build_mbr_bin_start);
	if(mlen!=512)return -28;
	memcpy(mbr,_binary_build_mbr_bin_start,512);
	memset(mbr+446,0,64);
	mbr[446]=0x80;
	mbr[447]=0xfe;mbr[448]=0xff;mbr[449]=0xff;
	mbr[450]=0x81;
	mbr[451]=0xfe;mbr[452]=0xff;mbr[453]=0xff;
	put32(mbr+454,rootlba);
	put32(mbr+458,ROOT_SECTORS);
	if(writesectors(0,mbr,sizeof(mbr))<0)return -5;
	return storageflush();
}
