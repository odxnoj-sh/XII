#include "k.h"
#include "kernel/minixfs.h"

static uchar buffer[1024];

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
		if(n>sizeof(buffer))n=sizeof(buffer);
		if(contents(node,off,buffer,n)!=(int)n)return -5;
		int r=minixwrite(fs,ino,off,buffer,n);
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
		r=makedir(fs,dir,id,"xii",&self,1,&subdirs);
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
			if(isbin&&eq(name,"setup-xii"))continue;
			if(isroot&&(eq(name,"xii")||eq(name,".xii-root")))continue;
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
			} else if(m.type==REG||m.type==LNK||m.type==FIFO){
				struct minixino file;
				uint fid;
				setinode(&file,(m.type==REG?0100000u:m.type==LNK?0120000u:0010000u)|(m.mode&07777),1,&m);
				r=minixallocino(fs,&file,&fid);
				if(r<0)return r;
				r=addentry(fs,dir,fid,name);
				if(r<0)return r;
				if(m.type!=FIFO)r=writefile(fs,fid,&file,child,m.size);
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
		r=addentry(fs,dir,mid,".xii-root");
		if(r<0)return r;
		r=writebytes(fs,mid,&ino,"XII root v1\n",12);
		if(r<0)return r;
	}
	dir->links=2+subdirs;
	return minixsave(fs,id,dir);
}

static int formatmap(int (*write)(uint,const void *),uint block,uint count,uint bits)
{
	for(uint lba=block*2,bit=0;lba<(block+count)*2;lba++){
		memset(buffer,0,512);
		for(uint i=0;i<4096;i++,bit++)
			if(!bit||bit>bits)buffer[i>>3]|=1u<<(i&7);
		if(write(lba,buffer)<0)return -5;
	}
	return 0;
}

int formatroot(uint blocks,int (*read)(uint,void *),int (*write)(uint,const void *))
{
	struct minixfs fs;
	memset(&fs,0,sizeof(fs));
	fs.sectors=blocks*2;
	fs.inodes=blocks/32<1024?1024:blocks/32>524288?524288:blocks/32&~15u;
	fs.imap=(fs.inodes+8192)/8192;
	fs.zmap=(blocks+8191)/8192;
	fs.itable=2+fs.imap+fs.zmap;
	fs.first=fs.itable+fs.inodes/16;
	fs.maxsize=0x7fffffffu;
	fs.zones=blocks;
	fs.sector=read;
	fs.write=write;
	uchar super[512];
	memset(super,0,sizeof(super));
	put32(super,fs.inodes);
	put16(super+6,fs.imap);
	put16(super+8,fs.zmap);
	put16(super+10,fs.first);
	put16(super+12,0);
	put32(super+16,fs.maxsize);
	put32(super+20,blocks);
	put16(super+24,0x4d5a);
	put16(super+28,1024);
	if(write(2,super)<0)return -5;
	if(write(3,super)<0)return -5;
	if(formatmap(write,2,fs.imap,fs.inodes)<0||formatmap(write,2+fs.imap,fs.zmap,blocks-fs.first)<0)return -5;
	memset(buffer,0,512);
	for(uint lba=fs.itable*2;lba<fs.first*2;lba++)if(write(lba,buffer)<0)return -5;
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
