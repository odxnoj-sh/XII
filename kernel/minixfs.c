#include "k.h"
#include "kernel/minixfs.h"

#define BS 1024u
#define PTRS (BS/4)

static const uchar *view(struct minixfs *fs,uint sector,uchar buf[512])
{
    const uchar *at=fs->peek?fs->peek(sector):0;
    return at?at:fs->sector(sector,buf)<0?0:buf;
}
static int bytes(struct minixfs *fs,uint block,uint off,void *dst,uint n)
{
    uchar buf[512]; uchar *d=dst;
    if(block>=fs->sectors/2 || off>BS || n>BS-off)return -5;
    while(n){
        uint k=off%512,m=512-k;if(m>n)m=n;
        const uchar *from=view(fs,block*2+off/512,buf);
        if(!from)return -5;
        memcpy(d,from+k,m);d+=m;off+=m;n-=m;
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
    uchar b;uint byte=bit/8,block=start+byte/BS,off=byte%BS,*hint=fs->hint+(start>2);
    if(byte/BS>=count||bytes(fs,block,off,&b,1)<0)return -5;
    if(!set&&bit/4096<*hint)*hint=bit/4096;
    if(set)b|=1u<<(bit%8);else b&=~(1u<<(bit%8));
    return putbytes(fs,block,off,&b,1);
}

static int freebit(struct minixfs *fs,uint start,uint count,uint limit,uint *out)
{
    uchar b[512];
    uint *hint=fs->hint+(start>2),n=(limit+4095)/4096;
    if(n>count*2)n=count*2;
    for(uint i=0;i<n;i++){
        uint sec=(*hint+i)%n;
        if(fs->sector(start*2+sec,b)<0)return -5;
        for(uint j=0;j<512;j++)if(b[j]!=255){
            for(uint k=0;k<8;k++){
                uint bit=sec*4096+j*8+k;
                if(bit&&bit<limit&&!(b[j]&(1u<<k))){*hint=sec;*out=bit;return 0;}
            }
        }
    }
    return -28;
}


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
    uint hint=fs->hint[start>2],n=(limit+4095)/4096;
    if(n>count*2)n=count*2;
    for(uint i=0;need&&i<n;i++){
        uint sec=(hint+i)%n;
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
static int countfree(struct minixfs *fs,uint start,uint count,uint limit,uint *out)
{
    uchar b[512];
    *out=0;
    for(uint sec=0;sec<count*2&&sec*4096<limit;sec++){
        if(fs->sector(start*2+sec,b)<0)return -5;
        for(uint bit=0;bit<4096&&sec*4096+bit<limit;bit++){
            if(bit%8==0&&!b[bit/8]&&sec*4096+bit+8<=limit){*out+=8;bit+=7;}
            else *out+=!(b[bit/8]&(1u<<(bit%8)));
        }
    }
    return 0;
}
int minixusage(struct minixfs *fs,uint *inodes,uint *zones)
{
    int r=countfree(fs,2,fs->imap,fs->inodes+1,inodes);
    return r?r:countfree(fs,2+fs->imap,fs->zmap,fs->zones-fs->first+1,zones);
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
        if(keep&&child!=old&&ptrwrite(fs,*z,j,child)<0)return -5;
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
uint minixorphan(struct minixfs *fs,uint id,struct minixino *ino)
{
    for(;id<=fs->inodes;id++)
        if(allocated(fs,2,fs->imap,id)&&!minixinode(fs,id,ino)&&!ino->links)return id;
    return 0;
}
int minixallocino(struct minixfs *fs,const struct minixino *ino,uint *id)
{
    int r=freebit(fs,2,fs->imap,fs->inodes+1,id);if(r<0)return r;
    if(bitset(fs,2,fs->imap,*id,1)<0)return -5;
    return minixsave(fs,*id,ino);
}
int minixdropino(struct minixfs *fs,uint id,struct minixino *ino)
{
    if(id<=1||!allocated(fs,2,fs->imap,id))return -5;
    int r=minixresize(fs,ino,0);if(r<0)return r;
    memset(ino,0,sizeof(*ino));if(minixsave(fs,id,ino)<0)return -5;
    return bitset(fs,2,fs->imap,id,0);
}
static uint namelen(const char *name)
{
    uint n=0;
    while(n<=60 && name[n]) n++;
    return n;
}
int minixfind(struct minixfs *fs,const struct minixino *dir,const char *name,uint n,uint *id,uint *off,uint *spare)
{
    uchar buf[512];uint z=0;
    *id=0;*spare=dir->size;
    for(uint at=0;at<dir->size;at+=512){
        if(at%BS==0&&zone(fs,dir,at/BS,&z)<0)return -5;
        const uchar *ent=z?view(fs,z*2+at%BS/512,buf):memset(buf,0,sizeof(buf));
        if(!ent)return -5;
        for(uint i=0;i<512&&dir->size-at-i>=64;i+=64,ent+=64){
            if(!le32(ent)){if(*spare==dir->size)*spare=at+i;continue;}
            if(ent[4]!=(uchar)*name||memcmp(ent+4,name,n)||(n<60&&ent[4+n]))continue;
            *id=le32(ent);*off=at+i;return 0;
        }
    }
    return 0;
}
int minixdiradd(struct minixfs *fs,struct minixino *dir,const char *name,uint id)
{
    uchar ent[64];uint n=namelen(name),found,off,spare;
    if(!n||n>60||!id||dir->size%64)return -22;
    if(minixfind(fs,dir,name,n,&found,&off,&spare)<0)return -5;
    if(found)return -17;
    memset(ent,0,sizeof(ent));put32(ent,id);memcpy(ent+4,name,n);
    return minixwrite(fs,dir,spare,ent,64);
}
int minixdirdel(struct minixfs *fs,struct minixino *dir,const char *name,uint id)
{
    uchar ent[64];uint n=namelen(name),found,off,spare;
    if(!n||n>60||dir->size%64)return -22;
    if(minixfind(fs,dir,name,n,&found,&off,&spare)<0)return -5;
    if(!found||found!=id)return -2;
    memset(ent,0,sizeof(ent));return minixwrite(fs,dir,off,ent,64);
}
