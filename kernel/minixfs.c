#include "k.h"
#include "kernel/minixfs.h"

#define BS 1024u
#define PTRS (BS/4)
static uint le16(const uchar *p){return (uint)p[0]|(uint)p[1]<<8;}
static uint le32(const uchar *p){return le16(p)|le16(p+2)<<16;}

/* Read one portion of a filesystem block. Never issue an out-of-range LBA. */
static int bytes(struct minixfs *fs,uint block,uint off,void *dst,uint n)
{
    uchar buf[512]; uchar *d=dst;
    if(block>=fs->sectors/2 || off>BS || n>BS-off)return -5;
    while(n){
        uint k=off%512,m=512-k;if(m>n)m=n;
        if(fs->sector(block*2+off/512,buf)<0)return -5;
        memcpy(d,buf+k,m);d+=m;off+=m;n-=m;
    }
    return 0;
}
static int allocated(struct minixfs *fs,uint start,uint count,uint bit)
{
    uint byte=bit/8;uchar b;
    if(byte/BS>=count || bytes(fs,start+byte/BS,byte%BS,&b,1)<0)return 0;
    return !!(b&(1u<<(bit%8)));
}
int minixopen(struct minixfs *fs,uint sectors,int (*readsector)(uint,void *))
{
    uchar b[32];
    memset(fs,0,sizeof(*fs));fs->sectors=sectors;fs->sector=readsector;
    if(!readsector||sectors<12||bytes(fs,1,0,b,sizeof(b))<0)return -5;
    if(le16(b+24)!=0x4d5a)return -22;
    if(le16(b+28)!=BS||le16(b+12)!=0)return -38;
    fs->inodes=le32(b);fs->imap=le16(b+6);fs->zmap=le16(b+8);
    fs->first=le16(b+10);fs->maxsize=le32(b+16);fs->zones=le32(b+20);
    fs->itable=2+fs->imap+fs->zmap;
    if(!fs->inodes||!fs->imap||!fs->zmap||!fs->maxsize||
       fs->zones>sectors/2||fs->first>=fs->zones||fs->itable>fs->first||
       fs->inodes>(fs->first-fs->itable)*(BS/64)||
       fs->inodes>=fs->imap*BS*8||fs->zones-fs->first>=fs->zmap*BS*8)
        return -22;
    struct minixino root;
    if(minixinode(fs,1,&root)<0||(root.mode&0170000)!=0040000)return -22;
    return 0;
}
int minixinode(struct minixfs *fs,uint id,struct minixino *ino)
{
    uchar b[64];
    if(!id||id>fs->inodes||!allocated(fs,2,fs->imap,id))return -5;
    if(bytes(fs,fs->itable+(id-1)/16,((id-1)%16)*64,b,sizeof(b))<0)return -5;
    ino->mode=le16(b);ino->links=le16(b+2);ino->uid=le16(b+4);ino->gid=le16(b+6);
    ino->size=le32(b+8);ino->atime=le32(b+12);ino->mtime=le32(b+16);ino->ctime=le32(b+20);
    for(uint i=0;i<10;i++)ino->zone[i]=le32(b+24+i*4);
    if(ino->size>fs->maxsize)return -5;
    return 0;
}
static int validzone(struct minixfs *fs,uint z)
{
    return z>=fs->first&&z<fs->zones&&allocated(fs,2+fs->imap,fs->zmap,z-fs->first+1);
}
/* 7 direct, single, double and triple indirect. A zero pointer is a hole. */
static int zone(struct minixfs *fs,const struct minixino *ino,uint index,uint *out)
{
    uint z,depth=0,span=1;
    if(index<7)z=ino->zone[index];
    else {
        index-=7;
        for(depth=1;depth<=3;depth++){
            span*=PTRS;if(index<span)break;index-=span;
        }
        if(depth>3)return -5;
        z=ino->zone[6+depth];
    }
    while(depth&&z){
        depth--;
        uchar b[4];span/=PTRS;
        if(!validzone(fs,z)||bytes(fs,z,(index/span)*4,b,4)<0)return -5;
        z=le32(b);index%=span;
    }
    if(z&&!validzone(fs,z))return -5;
    *out=z;return 0;
}
int minixread(struct minixfs *fs,const struct minixino *ino,uint off,void *dst,uint n)
{
    uchar *d=dst;
    if(off>=ino->size)return 0;
    if(n>ino->size-off)n=ino->size-off;
    if(n>0x7fffffffu)return -22;
    uint total=n;
    while(n){
        uint z,k=off%BS,m=BS-k;if(m>n)m=n;
        if(zone(fs,ino,off/BS,&z)<0)return -5;
        if(z){if(bytes(fs,z,k,d,m)<0)return -5;}else memset(d,0,m);
        d+=m;off+=m;n-=m;
    }
    return total;
}

static void put16(uchar *p,uint v){p[0]=v;p[1]=v>>8;}
static void put32(uchar *p,uint v){put16(p,v);put16(p+2,v>>16);}
static int putbytes(struct minixfs *fs,uint block,uint off,const void *src,uint n)
{
    uchar buf[512];const uchar *s=src;
    if(!fs->write)return -30;
    if(block>=fs->sectors/2||off>BS||n>BS-off)return -5;
    while(n){
        uint k=off%512,m=512-k,lba=block*2+off/512;if(m>n)m=n;
        if((k||m!=512)&&fs->sector(lba,buf)<0)return -5;
        memcpy(buf+k,s,m);
        if(fs->write(lba,buf)<0)return -5;
        s+=m;off+=m;n-=m;
    }
    return 0;
}
static int bitset(struct minixfs *fs,uint start,uint count,uint bit,int set)
{
    uchar b;uint byte=bit/8,block=start+byte/BS,off=byte%BS;
    if(byte/BS>=count||bytes(fs,block,off,&b,1)<0)return -5;
    if(set)b|=1u<<(bit%8);else b&=~(1u<<(bit%8));
    return putbytes(fs,block,off,&b,1);
}
/* Search a bitmap a sector at a time; bit zero is reserved. */
static int freebit(struct minixfs *fs,uint start,uint count,uint limit,uint *out)
{
    uchar b[512];
    for(uint sec=0;sec<count*2&&sec*4096<limit;sec++){
        if(fs->sector(start*2+sec,b)<0)return -5;
        for(uint j=0;j<512;j++)if(b[j]!=255){
            for(uint k=0;k<8;k++){
                uint bit=sec*4096+j*8+k;
                if(bit&&bit<limit&&!(b[j]&(1u<<k))){*out=bit;return 0;}
            }
        }
    }
    return -28;
}
/* Space checks are read-only and precede the dirty transaction. Count
 * exactly the data and indirect blocks that a requested write would add. */
static int needtree(struct minixfs *fs,uint z,uint depth,uint lo,uint hi,uint *need)
{
    if(lo>=hi)return 0;
    if(!z){uint span=1;for(uint j=0;j<=depth;j++,span*=PTRS)*need+=(hi-1)/span-lo/span+1;return 0;}
    if(!validzone(fs,z))return -5;
    if(!depth)return 0;
    uint span=1;for(uint j=1;j<depth;j++)span*=PTRS;
    for(uint j=lo/span;j<=(hi-1)/span;j++){
        uchar b[4];uint a=lo>j*span?lo-j*span:0,e=hi-j*span;if(e>span)e=span;
        if(bytes(fs,z,j*4,b,4)<0)return -5;
        int r=needtree(fs,le32(b),depth-1,a,e,need);if(r<0)return r;
    }
    return 0;
}
int minixneed(struct minixfs *fs,const struct minixino *ino,uint off,uint n,uint *need)
{
    if(off>fs->maxsize||n>fs->maxsize-off)return -27;
    if(!n)return 0;
    uint lo=off/BS,hi=(off+n-1)/BS+1,base=0,span=1;
    for(uint j=0;j<10&&base<hi;j++){
        uint depth=j<7?0:j-6;if(depth)span*=PTRS;
        uint a=lo>base?lo-base:0,b=hi-base;if(b>span)b=span;
        if(a<b){int r=needtree(fs,ino->zone[j],depth,a,b,need);if(r<0)return r;}
        base+=span;
    }
    return hi>base?-27:0;
}
static int hasfree(struct minixfs *fs,uint start,uint count,uint limit,uint need)
{
    uchar b[512];
    for(uint sec=0;need&&sec<count*2&&sec*4096<limit;sec++){
        if(fs->sector(start*2+sec,b)<0)return -5;
        for(uint j=0;j<512&&need;j++)if(b[j]!=255){
            for(uint k=0;k<8&&need;k++){
                uint bit=sec*4096+j*8+k;
                if(bit&&bit<limit&&!(b[j]&(1u<<k)))need--;
            }
        }
    }
    return need?-28:0;
}
int minixspace(struct minixfs *fs,uint inodes,uint zones)
{
    int r=hasfree(fs,2,fs->imap,fs->inodes+1,inodes);
    return r<0?r:hasfree(fs,2+fs->imap,fs->zmap,fs->zones-fs->first+1,zones);
}
int minixdirneed(struct minixfs *fs,const struct minixino *dir,uint *need,uint limit)
{
    uchar ent[64];uint off=0;
    for(;off<dir->size;off+=64){
        if(minixread(fs,dir,off,ent,64)!=64)return -5;
        if(!le32(ent))break;
    }
    if(off>=limit)return -28;
    return minixneed(fs,dir,off,64,need);
}
static int zerozone(struct minixfs *fs,uint z)
{
    uchar b[512];memset(b,0,sizeof(b));
    if(putbytes(fs,z,0,b,512)<0||putbytes(fs,z,512,b,512)<0)return -5;
    return 0;
}
static int alloczone(struct minixfs *fs,uint *out)
{
    uint bit;int r=freebit(fs,2+fs->imap,fs->zmap,fs->zones-fs->first+1,&bit);
    if(r<0)return r;
    if(bitset(fs,2+fs->imap,fs->zmap,bit,1)<0)return -5;
    *out=fs->first+bit-1;
    return zerozone(fs,*out);
}
static int freezone(struct minixfs *fs,uint z)
{
    if(!validzone(fs,z))return -5;
    return bitset(fs,2+fs->imap,fs->zmap,z-fs->first+1,0);
}
int minixsave(struct minixfs *fs,uint id,const struct minixino *ino)
{
    uchar b[64];
    if(!id||id>fs->inodes||ino->uid>65535||ino->gid>65535||ino->links>65535||ino->size>fs->maxsize)return -22;
    put16(b,ino->mode);put16(b+2,ino->links);put16(b+4,ino->uid);put16(b+6,ino->gid);
    put32(b+8,ino->size);put32(b+12,ino->atime);put32(b+16,ino->mtime);put32(b+20,ino->ctime);
    for(uint i=0;i<10;i++)put32(b+24+i*4,ino->zone[i]);
    return putbytes(fs,fs->itable+(id-1)/16,((id-1)%16)*64,b,sizeof(b));
}
static int ptrwrite(struct minixfs *fs,uint z,uint index,uint value)
{
    uchar b[4];put32(b,value);return putbytes(fs,z,index*4,b,4);
}
static int ensurezone(struct minixfs *fs,struct minixino *ino,uint index,uint *out)
{
    uint slot=index,depth=0,span=1,z;
    if(index>=7){
        index-=7;
        for(depth=1;depth<=3;depth++){span*=PTRS;if(index<span)break;index-=span;}
        if(depth>3)return -27;
        slot=6+depth;
    }
    if(!ino->zone[slot]){int r=alloczone(fs,&ino->zone[slot]);if(r<0)return r;}
    z=ino->zone[slot];
    while(depth){
        uchar b[4];uint child,j;
        depth--;span/=PTRS;j=index/span;index%=span;
        if(!validzone(fs,z)||bytes(fs,z,j*4,b,4)<0)return -5;
        child=le32(b);
        if(!child){int r=alloczone(fs,&child);if(r<0)return r;if(ptrwrite(fs,z,j,child)<0)return -5;}
        z=child;
    }
    if(!validzone(fs,z))return -5;
    *out=z;return 0;
}
/* All mutations are enclosed in a caller-owned dirty/flush transaction.
 * A failed mutation must leave the volume dirty and disable further writes. */
int minixwrite(struct minixfs *fs,struct minixino *ino,uint off,const void *src,uint n)
{
    const uchar *s=src;
    if(off>fs->maxsize||n>fs->maxsize-off)return -27;
    if(n&&off>ino->size&&ino->size%BS){
        uint z,k=ino->size%BS,m=BS-k;uchar zeros[BS];
        if(m>off-ino->size)m=off-ino->size;
        if(zone(fs,ino,ino->size/BS,&z)<0)return -5;
        if(z){memset(zeros,0,sizeof(zeros));if(putbytes(fs,z,k,zeros,m)<0)return -5;}
    }
    while(n){
        uint z,k=off%BS,m=BS-k;if(m>n)m=n;
        int r=ensurezone(fs,ino,off/BS,&z);if(r<0)return r;
        if(putbytes(fs,z,k,s,m)<0)return -5;
        off+=m;s+=m;n-=m;if(off>ino->size)ino->size=off;
    }
    return 0;
}
/* Drop a subtree beyond the retained logical block count. Recursion is
 * bounded by the three indirect levels. Caller keeps the disk dirty until all pointers and bitmaps are durable. */
static int prune(struct minixfs *fs,uint *z,uint depth,uint keep)
{
    if(!*z)return 0;
    if(!validzone(fs,*z))return -5;
    if(!depth){if(!keep){int r=freezone(fs,*z);if(r<0)return r;*z=0;}return 0;}
    uint span=1;for(uint i=1;i<depth;i++)span*=PTRS;
    if(keep>=span*PTRS)return 0;
    int any=0;
    for(uint j=0;j<PTRS;j++){
        uchar b[4];uint child,old,k=keep>j*span?keep-j*span:0;if(k>span)k=span;
        if(bytes(fs,*z,j*4,b,4)<0)return -5;
        child=old=le32(b);if(!child)continue;
        int r=prune(fs,&child,depth-1,k);if(r<0)return r;
        if(child!=old&&ptrwrite(fs,*z,j,child)<0)return -5;
        if(child)any=1;
    }
    if(!any){int r=freezone(fs,*z);if(r<0)return r;*z=0;}
    return 0;
}
int minixresize(struct minixfs *fs,struct minixino *ino,uint n)
{
    if(n>fs->maxsize)return -27;
    if(n>ino->size&&ino->size%BS){
        uint z,k=ino->size%BS,m=BS-k;uchar zero[BS];
        if(m>n-ino->size)m=n-ino->size;
        if(zone(fs,ino,ino->size/BS,&z)<0)return -5;
        if(z){memset(zero,0,sizeof(zero));if(putbytes(fs,z,k,zero,m)<0)return -5;}
    }
    if(n<ino->size){
        uint keep=(n+BS-1)/BS,span=1,base=0;
        for(uint j=0;j<10;j++){
            uint depth=j<7?0:j-6;if(depth)span*=PTRS;
            uint k=keep>base?keep-base:0;if(k>span)k=span;
            int r=prune(fs,&ino->zone[j],depth,k);if(r<0)return r;base+=span;
        }
        if(n%BS){
            uint z;uchar zero[BS];memset(zero,0,sizeof(zero));
            if(zone(fs,ino,n/BS,&z)<0)return -5;
            if(z&&putbytes(fs,z,n%BS,zero,BS-n%BS)<0)return -5;
        }
    }
    ino->size=n;return 0;
}
int minixallocino(struct minixfs *fs,const struct minixino *ino,uint *id)
{
    int r=freebit(fs,2,fs->imap,fs->inodes+1,id);if(r<0)return r;
    if(bitset(fs,2,fs->imap,*id,1)<0)return -5;
    return minixsave(fs,*id,ino);
}
#if defined(__x86_64__)
#define MXJ_MAGIC 0x314a584du /* MXJ1, in the reserved MINIX V3 superblock tail. */
#define MXJ_OFF 32u
#define MX_CHECK_INODES 131072u
#define MX_CHECK_ZONES 16777216u
#define MX_CHECK_NAMES 4096u
static uchar zone_seen[MX_CHECK_ZONES/8];
static uchar inode_bitmap[(MX_CHECK_INODES+8)/8];
static uint inode_refs[MX_CHECK_INODES+1];
static uint dir_parent[MX_CHECK_INODES+1],dir_children[MX_CHECK_INODES+1],dir_entries[MX_CHECK_INODES+1];
static uint inode_type[MX_CHECK_INODES+1];
static uint orphan_list[4096];
static char dir_names[MX_CHECK_NAMES][60];
static uint dir_name_lens[MX_CHECK_NAMES];
struct mxjournal { uint magic,ino,zone,check; };
static uint jcheck(struct mxjournal *j)
{
    return 0x4d584a31u ^ j->magic ^ j->ino ^ j->zone;
}
static int journal_read(struct minixfs *fs,struct mxjournal *j)
{
    uchar b[16];
    if(bytes(fs,1,MXJ_OFF,b,sizeof(b))<0)return -5;
    j->magic=le32(b);j->ino=le32(b+4);j->zone=le32(b+8);j->check=le32(b+12);
    if(!j->magic&&!j->ino&&!j->zone&&!j->check)return 0;
    if(j->magic!=MXJ_MAGIC||!j->ino||j->check!=jcheck(j))return -5;
    return 1;
}
static int journal_write(struct minixfs *fs,uint ino,uint zone)
{
    struct mxjournal j={.magic=MXJ_MAGIC,.ino=ino,.zone=zone};j.check=jcheck(&j);
    uchar b[16];put32(b,j.magic);put32(b+4,j.ino);put32(b+8,j.zone);put32(b+12,j.check);
    int r=putbytes(fs,1,MXJ_OFF,b,sizeof(b));
    return r<0?r:fs->flush?fs->flush():0;
}
static int journal_clear(struct minixfs *fs)
{
    uchar b[16]={0};int r=putbytes(fs,1,MXJ_OFF,b,sizeof(b));
    return r<0?r:fs->flush?fs->flush():0;
}
static int zseen(uint z)
{
    uint i=z;return !!(zone_seen[i>>3]&(1u<<(i&7)));
}
static void zmark(uint z){zone_seen[z>>3]|=1u<<(z&7);}
static int mark_tree(struct minixfs *fs,uint z,uint depth)
{
    if(!z)return 0;
    if(!validzone(fs,z)||z>=MX_CHECK_ZONES||zseen(z))return -5;
    zmark(z);
    if(!depth)return 0;
    for(uint i=0;i<PTRS;i++){
        uchar b[4];if(bytes(fs,z,i*4,b,4)<0)return -5;
        int r=mark_tree(fs,le32(b),depth-1);if(r<0)return r;
    }
    return 0;
}
static int mark_inode_tree(struct minixfs *fs,const struct minixino *ino)
{
    for(uint i=0;i<7;i++){int r=mark_tree(fs,ino->zone[i],0);if(r<0)return r;}
    for(uint i=1;i<=3;i++){int r=mark_tree(fs,ino->zone[6+i],i);if(r<0)return r;}
    return 0;
}
/* Return a deepest owned zone and the pointer that names it. */
struct mxleaf { uint zone,parent,index,slot,depth; };
static int leaf_tree(struct minixfs *fs,uint z,uint depth,uint slot,uint parent,uint index,struct mxleaf *out)
{
    if(!z)return 0;
    if(!depth){*out=(struct mxleaf){z,parent,index,slot,0};return 1;}
    int found=0;
    for(uint i=0;i<PTRS;i++){
        uchar b[4];if(bytes(fs,z,i*4,b,4)<0)return -5;
        uint child=le32(b);if(!child)continue;
        int r=leaf_tree(fs,child,depth-1,10,z,i,out);if(r<0)return r;
        if(r)found=1;
    }
    if(!found)*out=(struct mxleaf){z,parent,index,slot,depth};
    return 1;
}
static int inode_leaf(struct minixfs *fs,const struct minixino *ino,struct mxleaf *out)
{
    int found=0;
    for(uint i=0;i<7;i++)if(ino->zone[i]){*out=(struct mxleaf){ino->zone[i],0,0,i,0};found=1;}
    for(uint i=1;i<=3;i++)if(ino->zone[6+i]){
        int r=leaf_tree(fs,ino->zone[6+i],i,6+i,0,0,out);if(r<0)return r;if(r)found=1;
    }
    return found;
}
static uint mode_type(uint mode){return mode&0170000;}
static int inodebit(uint id){return !!(inode_bitmap[id>>3]&(1u<<(id&7)));}
static int check_tree(struct minixfs *fs,const struct mxjournal *journal,int allow_unowned,uint *orphans)
{
    if(fs->inodes>MX_CHECK_INODES||fs->zones>MX_CHECK_ZONES)return -38;
    memset(zone_seen,0,sizeof(zone_seen));memset(inode_bitmap,0,sizeof(inode_bitmap));
    memset(inode_refs,0,sizeof(inode_refs));memset(dir_parent,0,sizeof(dir_parent));
    memset(dir_children,0,sizeof(dir_children));memset(dir_entries,0,sizeof(dir_entries));
    memset(inode_type,0,sizeof(inode_type));*orphans=0;
    uchar bm[512];uint mapbytes=(fs->inodes+8)/8;
    for(uint sec=0;sec<(mapbytes+511)/512;sec++){
        if(fs->sector(4+sec,bm)<0)return -5;
        uint n=mapbytes-sec*512;if(n>512)n=512;memcpy(inode_bitmap+sec*512,bm,n);
    }
    if(!inodebit(0)||!allocated(fs,2+fs->imap,fs->zmap,0))return -5;
    uint markers=0;
    for(uint id=1;id<=fs->inodes;id++){
        if(!inodebit(id))continue;
        struct minixino ino;if(minixinode(fs,id,&ino)<0)return -5;
        uint type=mode_type(ino.mode);
        if(type!=0100000&&type!=0040000&&type!=0120000&&type!=0010000&&type!=0140000)return -5;
        if(type==0140000){if(ino.links||!journal||journal->ino!=id)return -5;markers++;}
        else if(!ino.links){if(*orphans>=4096)return -28;orphan_list[(*orphans)++]=id;}
        if(type==0040000&&(ino.size%64||ino.size>fs->maxsize))return -5;
        if(type==0120000){
            if(!ino.size||ino.size>=192)return -5;
            uchar target[192];if(minixread(fs,&ino,0,target,ino.size)!=(int)ino.size)return -5;
            for(uint j=0;j<ino.size;j++)if(!target[j])return -5;
        }
        if(type==0010000&&ino.size)return -5;
        inode_type[id]=type;
        if(mark_inode_tree(fs,&ino)<0)return -5;
    }
    uint dirs=0;
    for(uint id=1;id<=fs->inodes;id++)if(inode_type[id]==0040000){
        struct minixino ino;if(minixinode(fs,id,&ino)<0)return -5;
        int dot=0,dotdot=0;uint names=0;
        for(uint off=0;off<ino.size;off+=64){
            uchar ent[64];if(minixread(fs,&ino,off,ent,64)!=64)return -5;
            uint child=le32(ent);if(!child)continue;
            if(child>fs->inodes||!inodebit(child)||!inode_type[child])return -5;
            uint n=0;while(n<60&&ent[4+n])n++;
            if(!n)return -5;
            for(uint j=0;j<n;j++)if(ent[4+j]=='/')return -5;
            if(n==1&&ent[4]=='.') {if(dot++||child!=id)return -5;continue;}
            if(n==2&&ent[4]=='.'&&ent[5]=='.') {if(dotdot++)return -5;dir_parent[id]=child;continue;}
            if(inode_type[child]==0140000)return -5;
            if(names==MX_CHECK_NAMES)return -38;
            for(uint j=0;j<names;j++)if(dir_name_lens[j]==n&&!memcmp(dir_names[j],ent+4,n))return -5;
            memcpy(dir_names[names],ent+4,n);dir_name_lens[names++]=n;dir_entries[id]++;
            if(inode_refs[child]==0xffffffffu)return -5;
            inode_refs[child]++;
            if(inode_type[child]==0040000){dir_children[id]++;if(dir_parent[child]&&dir_parent[child]!=id)return -5;dir_parent[child]=id;}
        }
        if(dot!=1||dotdot!=1||!dir_parent[id])return -5;
        dirs++;
    }
    if(!inode_type[1]||inode_type[1]!=0040000||dir_parent[1]!=1||inode_refs[1])return -5;
    for(uint id=1;id<=fs->inodes;id++)if(inode_type[id]){
        struct minixino ino;if(minixinode(fs,id,&ino)<0)return -5;
        uint type=inode_type[id];
        if(type==0140000){if(inode_refs[id])return -5;continue;}
        if(type==0040000){
            if(id==1){if(ino.links!=2+dir_children[id])return -5;}
            else if(inode_refs[id]==1){if(dir_parent[id]==id||ino.links!=2+dir_children[id])return -5;}
            else if(!inode_refs[id]&&!ino.links&&!dir_children[id]&&!dir_entries[id]){ /* Empty, unlinked directory. */ }
            else return -5;
        }else if(ino.links){if(inode_refs[id]!=ino.links)return -5;}
        else if(inode_refs[id])return -5;
    }
    for(uint id=2;id<=fs->inodes;id++)if(inode_type[id]==0040000){
        uint p=id;for(uint depth=0;depth<=fs->inodes;depth++){
            if(p==1)break;
            p=dir_parent[p];if(!p||p>fs->inodes||inode_type[p]!=0040000)return -5;
            if(depth==fs->inodes)return -5;
        }
    }
    /* Every allocated zone must have one owner. During a journaled detach,
     * the journal's one zone may temporarily be allocated but unreachable. */
    uint validbits=fs->zones-fs->first;
    for(uint sec=0;sec<fs->zmap*2;sec++){
        if(fs->sector((2+fs->imap)*2+sec,bm)<0)return -5;
        for(uint k=0;k<4096;k++){
            uint bit=sec*4096+k;if(!bit||bit>validbits)continue;
            int a=!!(bm[k>>3]&(1u<<(k&7))),s=zseen(fs->first+bit-1);
            if(a!=s&&!(allow_unowned&&journal&&journal->zone==fs->first+bit-1&&a&&!s))return -5;
        }
    }
    (void)markers;(void)dirs;
    return 0;
}
static int detach_leaf(struct minixfs *fs,uint id,struct minixino *ino,const struct mxleaf *leaf)
{
    if(leaf->slot<10){ino->zone[leaf->slot]=0;return minixsave(fs,id,ino);}
    uchar b[4];put32(b,0);return putbytes(fs,leaf->parent,leaf->index*4,b,4);
}
static int find_zone_ptr(struct minixfs *fs,uint z,uint depth,uint target,uint parent,uint index,uint slot,struct mxleaf *out)
{
    if(z==target){*out=(struct mxleaf){z,parent,index,slot,depth};return 1;}
    if(!z||!depth)return 0;
    if(!validzone(fs,z))return -5;
    for(uint i=0;i<PTRS;i++){
        uchar b[4];if(bytes(fs,z,i*4,b,4)<0)return -5;
        uint child=le32(b);if(!child)continue;
        if(child==target){*out=(struct mxleaf){target,z,i,10,depth-1};return 1;}
        int r=find_zone_ptr(fs,child,depth-1,target,z,i,10,out);if(r)return r;
    }
    return 0;
}
static int find_inode_zone(struct minixfs *fs,const struct minixino *ino,uint target,struct mxleaf *out)
{
    int found=0;
    for(uint i=0;i<7;i++)if(ino->zone[i]==target){*out=(struct mxleaf){target,0,0,i,0};found++;}
    for(uint i=1;i<=3;i++)if(ino->zone[6+i]){
        int r=find_zone_ptr(fs,ino->zone[6+i],i,target,0,0,6+i,out);
        if(r<0)return r;
        if(r)found++;
    }
    return found;
}
static int journal_resume(struct minixfs *fs,struct mxjournal *j)
{
    if(j->ino>fs->inodes||j->ino<=1)return -5;
    if(!allocated(fs,2,fs->imap,j->ino)){
        if(j->zone)return -5;
        return journal_clear(fs);
    }
    struct minixino ino;if(minixinode(fs,j->ino,&ino)<0||ino.links)return -5;
    if(!j->zone){
        for(uint i=0;i<10;i++)if(ino.zone[i])return -5;
        int r=0;
        if(mode_type(ino.mode)!=0140000||ino.size){
            ino.mode=0140000|(ino.mode&07777);ino.size=0;
            r=minixsave(fs,j->ino,&ino);if(r<0)return r;
            if(fs->flush&&(r=fs->flush())<0)return r;
        }
        r=bitset(fs,2,fs->imap,j->ino,0);if(r<0)return r;
        if(fs->flush&&(r=fs->flush())<0)return r;
        struct minixino zero={0};if(minixsave(fs,j->ino,&zero)<0)return -5;
        if(fs->flush&&(r=fs->flush())<0)return r;
        return journal_clear(fs);
    }
    uint z=j->zone;
    if(z<fs->first||z>=fs->zones)return -5;
    int isalloc=allocated(fs,2+fs->imap,fs->zmap,z-fs->first+1);
    struct mxleaf leaf={0};int present=find_inode_zone(fs,&ino,z,&leaf);
    if(present<0||present>1)return -5;
    if(!isalloc){if(present||zseen(z)||mode_type(ino.mode)!=0140000)return -5;return 0;}
    if(present){
        if(leaf.depth){
            for(uint i=0;i<PTRS;i++){uchar b[4];if(bytes(fs,z,i*4,b,4)<0||le32(b))return -5;}
        }
        if(mode_type(ino.mode)!=0140000){
            ino.mode=0140000|(ino.mode&07777);
            int r=minixsave(fs,j->ino,&ino);if(r<0)return r;
            if(fs->flush&&(r=fs->flush())<0)return r;
        }
        int r=detach_leaf(fs,j->ino,&ino,&leaf);if(r<0)return r;
        if(fs->flush&&(r=fs->flush())<0)return r;
    }else if(zseen(z)||mode_type(ino.mode)!=0140000)return -5;
    int r=0;
    if(isalloc){r=freezone(fs,z);if(r<0)return r;if(fs->flush&&(r=fs->flush())<0)return r;}
    return 0;
}
static int reclaim_id(struct minixfs *fs,uint id)
{
    struct minixino ino;
    for(;;){
        if(!allocated(fs,2,fs->imap,id)){
            struct mxjournal pending;int jr=journal_read(fs,&pending);
            if(jr==1&&pending.ino==id&&!pending.zone)return journal_resume(fs,&pending);
            return 0;
        }
        if(minixinode(fs,id,&ino)<0||ino.links)return -5;
        struct mxleaf leaf;int have=inode_leaf(fs,&ino,&leaf);if(have<0)return have;
        int r=journal_write(fs,id,have?leaf.zone:0);if(r<0)return r;
        struct mxjournal j={.magic=MXJ_MAGIC,.ino=id,.zone=have?leaf.zone:0};j.check=jcheck(&j);
        r=journal_resume(fs,&j);if(r<0)return r;
        if(!have)return 0;
    }
}
int minixrecover(struct minixfs *fs)
{
    if(!fs->write)return -30;
    struct mxjournal j;int jr=journal_read(fs,&j);if(jr<0)return jr;
    uint orphans=0;int r=check_tree(fs,jr==1?&j:0,jr==1,&orphans);if(r<0)return r;
    int changed=0;
    if(jr==1){
        uint id=j.ino;r=journal_resume(fs,&j);if(r<0)return r;changed=1;
        jr=journal_read(fs,&j);if(jr<0)return jr;
        r=check_tree(fs,jr==1?&j:0,jr==1,&orphans);if(r<0)return r;
        if(allocated(fs,2,fs->imap,id)){r=reclaim_id(fs,id);if(r<0)return r;}
        r=check_tree(fs,0,0,&orphans);if(r<0)return r;
    }
    for(uint i=0;i<orphans;i++){
        uint id=orphan_list[i];
        if(!allocated(fs,2,fs->imap,id))continue;
        r=reclaim_id(fs,id);if(r<0)return r;changed=1;
    }
    jr=journal_read(fs,&j);if(jr<0)return jr;
    if(jr)return -5;
    r=check_tree(fs,0,0,&orphans);if(r<0||orphans)return r<0?r:-5;
    return changed?1:0;
}
int minixdropino(struct minixfs *fs,uint id,struct minixino *ino)
{
    if(id<=1||id>fs->inodes||!allocated(fs,2,fs->imap,id)||ino->links)return -5;
    /* Build a temporary ownership set before writing the intent record. */
    memset(zone_seen,0,sizeof(zone_seen));
    if(mark_inode_tree(fs,ino)<0)return -5;
    struct mxjournal j;int jr=journal_read(fs,&j);if(jr<0)return jr;
    for(;;){
        struct mxleaf leaf;int have=inode_leaf(fs,ino,&leaf);if(have<0)return have;
        if(!have)break;
        int r=journal_write(fs,id,leaf.zone);if(r<0)return r;
        j=(struct mxjournal){.magic=MXJ_MAGIC,.ino=id,.zone=leaf.zone};j.check=jcheck(&j);
        r=journal_resume(fs,&j);if(r<0)return r;
        if(minixinode(fs,id,ino)<0)return -5;
    }
    int r=journal_write(fs,id,0);if(r<0)return r;
    j=(struct mxjournal){.magic=MXJ_MAGIC,.ino=id,.zone=0};j.check=jcheck(&j);
    r=journal_resume(fs,&j);return r;
}
#else
int minixrecover(struct minixfs *fs){(void)fs;return -38;}
int minixdropino(struct minixfs *fs,uint id,struct minixino *ino)
{
    if(id<=1||!allocated(fs,2,fs->imap,id))return -5;
    int r=minixresize(fs,ino,0);if(r<0)return r;
    memset(ino,0,sizeof(*ino));if(minixsave(fs,id,ino)<0)return -5;
    return bitset(fs,2,fs->imap,id,0);
}
#endif
static uint namelen(const char *name)
{
    uint n=0;
    while(n<=60 && name[n]) n++;
    return n;
}
int minixdiradd(struct minixfs *fs,struct minixino *dir,const char *name,uint id)
{
    uchar ent[64];uint n=namelen(name),off=0,freeoff=dir->size;
    if(!n||n>60||!id||dir->size%64)return -22;
    for(;off<dir->size;off+=64){
        if(minixread(fs,dir,off,ent,64)!=64)return -5;
        if(!le32(ent)){if(freeoff==dir->size)freeoff=off;continue;}
        if(!memcmp(ent+4,name,n)&&(n==60||!ent[4+n]))return -17;
    }
    memset(ent,0,sizeof(ent));put32(ent,id);memcpy(ent+4,name,n);
    return minixwrite(fs,dir,freeoff,ent,64);
}
int minixdirdel(struct minixfs *fs,struct minixino *dir,const char *name,uint id)
{
    uchar ent[64];uint n=namelen(name);
    if(!n||n>60||dir->size%64)return -22;
    for(uint off=0;off<dir->size;off+=64){
        if(minixread(fs,dir,off,ent,64)!=64)return -5;
        if(le32(ent)==id&&!memcmp(ent+4,name,n)&&(n==60||!ent[4+n])){
            memset(ent,0,sizeof(ent));return minixwrite(fs,dir,off,ent,64);
        }
    }
    return -2;
}
