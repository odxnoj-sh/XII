#include "k.h"
#include "minixfs.h"
#include "kernel/pci.h"
#define MAX_BANK 65537u
static uint banksectors=2049u;
#define BANK banksectors
#define SECTORS (1u+2u*BANK)
#define CAPACITY ((BANK-1)*512)
struct header {
	uint magic, gen, bytes, hash, check;
};
static union {
	uint w[128];
	uchar b[512];
} sector __attribute__((aligned(512)));
static int active = -1, writing, failed;
static uint length, offset, hash, base, generation, capacity;
static const char *state = "absent";
int mounted;
static uint checksum(uint h, const uchar *b, uint n)
{
	while (n--)
		h = (h ^ *b++) * 16777619;
	return h;
}

static void delay(void)
{
	for (int i = 0; i < 4; i++)
		in(0x3f6);
}

#define DISK_SECONDS 30
static int ready(int data)
{
	uint last = 256, seconds = 0;
	delay();
	for (int i = 0; i < 100000000 && seconds <= DISK_SECONDS; i++) {
		if (i % 1024 == 1023) {
			out(0x70, 0);
			uint now = in(0x71);
			seconds += now != last;
			last = now;
		}
		uint s = in(0x1f7);
		if (s == 0xff || !s)
			return -1;
		if (s & 128)
			continue;
		if (s & 33)
			return -1;
		if (!data || (s & 8))
			return 0;
	}
	return -1;
}

static void words(void *mem, int wr)
{
	uint n = 256;
	if (wr)
		asm volatile ("cld;rep outsw":"+S" (mem), "+c"(n):"d"((ushort)0x1f0):"memory");
	else
		asm volatile ("cld;rep insw":"+D" (mem), "+c"(n):"d"((ushort)0x1f0):"memory");
}

static uint dma;
static void dmainit(void)
{
	const struct pcidev *d = pcidevs, *end = pcidevs + pcicount;
	while (d < end && (d->class & 0xffff81) != 0x010180)
		d++;
	if (d == end || !(sector.b[99] & 1) || !(sector.b[127] | sector.b[177]))
		return;
	uint bar = pciread(d, 32);
	if (!(bar & 1) || !(bar & 0xfffc))
		return;
	pcicommand(d, 5);
	dma = bar & 0xfffc;
}

static int transfer(void *mem, uint count, int wr)
{
	static uint table[2] __attribute__((aligned(8)));
	table[0] = (uint)mem;
	table[1] = 0x80000000u | count * 512;
	asm volatile ("outl %0,%w1"::"a"(table), "d"(dma + 4):"memory");
	out(dma, wr ? 0 : 8);
	out(dma + 2, in(dma + 2) | 6);
	out(0x1f7, wr ? 0xca : 0xc8);
	out(dma, wr ? 1 : 9);
	int r = ready(0);
	for (int i = 0; !r && (in(dma + 2) & 3) == 1 && i < 1000000; i++)
		in(0x80);
	int left = in(dma + 2) & 3;
	out(dma, 0);
	asm volatile ("":::"memory");
	return r < 0 || left || ready(0) < 0 ? -1 : 0;
}

static int diskio(uint lba, void *mem, uint count, int wr)
{
	if (lba >= 0x10000000u || lba >= capacity || count > capacity - lba)
		return -1;
	out(0x1f6, 0xe0 | ((lba>>24)&15));
	delay();
	out(0x1f2, count);
	out(0x1f3, lba);
	out(0x1f4, lba >> 8);
	out(0x1f5, lba >> 16);
	if (dma) {
		if (transfer(mem, count, wr) == 0)
			return 0;
		dma = 0;
		return diskio(lba, mem, count, wr);
	}
	out(0x1f7, wr ? 0x30 : 0x20);
	for (uint i = 0; i < count; i++) {
		if (ready(1) < 0)
			return -1;
		words((uchar *)mem + i * 512, wr);
	}
	return ready(0);
}

static int rawblock(uint lba, int wr)
{
	return diskio(lba, sector.b, 1, wr);
}

static int block(uint lba,int wr)
{
    return lba>=SECTORS?-1:rawblock(lba,wr);
}
static uint minixbase,minixsectors;
static int minixinstalled, rootdisk;
#define CACHED 16
static struct line {uchar *data;uint group;uchar valid,dirty;} cache[CACHED];
static uchar marker[512] __attribute__((aligned(512)));
static union {
    struct {uint magic,count,check;struct {uint group,dirty;} line[CACHED];};
    uchar b[512];
} record __attribute__((aligned(512)));
static uint journal;
static int lost,spilled;
static int flush(void)
{
	out(0x1f7, 0xe7);
	return ready(0);
}
static int writeall(void)
{
    for(struct line *l=cache;l<cache+CACHED;l++){
        for(uint i=0,n;i<8;i+=n+1){
            for(n=0;i+n<8&&(l->dirty>>(i+n)&1);n++);
            if(n&&diskio(minixbase+l->group*8+i,l->data+i*512,n,1)<0){l->valid=l->dirty=0;lost=1;return -1;}
        }
        l->dirty=0;
    }
    return 0;
}
static int setmark(int mark)
{
    if(marker[439]==mark)return 0;
    marker[439]=mark;return diskio(0,marker,1,1)<0||flush()<0?-1:0;
}
static uint journalsum(void)
{
    uint sum=checksum(2166136261u,(uchar *)record.line,sizeof(record.line));
    for(uint i=0;i<record.count;i++)
        for(int j=0;j<CACHED;j++)if(cache[j].valid&&cache[j].group==record.line[i].group)sum=checksum(sum,cache[j].data,4096);
    return sum;
}
static int writelog(void)
{
    memset(record.b,0,512);
    for(struct line *l=cache;l<cache+CACHED;l++)if(l->dirty){
        if(diskio(journal+8+record.count*8,l->data,8,1)<0)return -1;
        record.line[record.count].group=l->group;record.line[record.count++].dirty=l->dirty;
    }
    if(!record.count)return 0;
    record.check=journalsum();record.magic=JOURNAL_MAGIC;
    return diskio(journal,record.b,1,1)<0||flush()<0||writeall()<0||flush()<0?-1:0;
}
static int replay(void)
{
    if(diskio(journal,record.b,1,0)<0)return -1;
    if(record.magic!=JOURNAL_MAGIC||record.count>CACHED)return 0;
    for(uint i=0;i<record.count;i++){
        if(record.line[i].group>=(minixsectors+7)/8)return 0;
        if(diskio(journal+8+i*8,cache[i].data,8,0)<0)return -1;
        cache[i].group=record.line[i].group;cache[i].valid=255;
    }
    int complete=journalsum()==record.check;
    for(uint i=0;i<record.count;i++){cache[i].valid=0;if(complete)cache[i].dirty=record.line[i].dirty;}
    return writeall()<0||flush()<0?-1:0;
}
static int spill(void)
{
    if(journal&&!spilled){
        memset(record.b,0,512);
        if(diskio(journal,record.b,1,1)<0||flush()<0||setmark(MARK_DIRTY)<0)return -1;
        spilled=1;
    }
    return writeall();
}
static struct line *cacheline(uint lba)
{
    static uint next;
    struct line *l;
    for(l=cache;l<cache+CACHED;l++)if(l->valid&&l->group==lba/8)return l;
    for(int i=0;i<CACHED;i++){l=cache+next++%CACHED;if(!l->dirty)break;}
    if(l->dirty&&spill()<0)return 0;
    l->valid=0;l->group=lba/8;return l;
}
static int minixsector(uint lba,void *dst)
{
    if(lba>=minixsectors)return -1;
    struct line *l=cacheline(lba);
    if(!l)return -1;
    if(!(l->valid>>lba%8&1)){
        uint at=l->dirty?lba%8:0,n=l->dirty?1:minixsectors-l->group*8;if(n>8)n=8;
        if(diskio(minixbase+l->group*8+at,l->data+at*512,n,0)<0)return -1;
        l->valid|=((1u<<n)-1)<<at;
    }
    memcpy(dst,l->data+lba%8*512,512);return 0;
}
static int minixputsector(uint lba,const void *src)
{
    if(!minixinstalled||lba>=minixsectors)return -1;
    struct line *l=cacheline(lba);
    if(!l)return -1;
    memcpy(l->data+lba%8*512,src,512);
    l->valid|=1u<<lba%8;l->dirty|=1u<<lba%8;return 0;
}
uint storagecapacity(void)
{
	return capacity;
}

int rawread(uint lba,void *dst)
{
	if(!capacity)return -1;
	if(rawblock(lba,0)<0)return -1;
	memcpy(dst,sector.b,512);
	return 0;
}

int rawwrite(uint lba,const void *src)
{
	if(!capacity)return -1;
	for(int i=0;i<CACHED;i++)cache[i].valid=cache[i].dirty=0;
	memcpy(sector.b,src,512);
	return rawblock(lba,1);
}

int storageflush(void)
{
	return flush();
}



static int minixmark(int mark)
{
    if(!minixinstalled||lost)return -1;
    if(mark==MARK_DIRTY)return journal?0:setmark(MARK_DIRTY);
    if(!journal&&mark==MARK_KEEP)mark=MARK_DIRTY;
    if(!journal||spilled){
        if(writeall()<0||flush()<0)return -1;
        spilled=0;
    }else{
        if(mark&&setmark(mark)<0)return -1;
        if(writelog()<0)return -1;
    }
    return setmark(mark);
}
static uint disk32(const uchar *p)
{return (uint)p[0]|(uint)p[1]<<8|(uint)p[2]<<16|(uint)p[3]<<24;}
static int mountminix(int installed,int mark)
{
    for(int i=0;i<CACHED;i++)if(!(cache[i].data=(uchar*)page()))return 0;
    if(journal&&mark!=MARK_DIRTY&&replay()<0)return 0;
    int r=minixmount(minixsectors,minixsector);
    state=r==0?"minix-v3-readonly":r==-38?"minix-unsupported":r==-36?"minix-name-too-long":r==-28?"minix-vfs-full":"minix-invalid";
    if(!r&&installed){
        minixinstalled=1;
        if(mark==MARK_DIRTY)state="minix-v3-dirty";
        else {
            int root=minixroot();
            if(root<0){state="minix-root-invalid";return 0;}
            rootdisk=root;
            if(!minixenable(minixputsector,minixmark)&&(mark==MARK_CLEAN||!minixreclaim()))state="minix-v3-readwrite";
        }
    }
    return 0;
}
static void begin(int w, int bank, uint bytes)
{
	writing = w;
	base = 2 + bank * BANK;
	offset = 0;
	length = bytes;
	hash = 2166136261u;
	failed = 0;
}

int storageio(void *mem, uint n)
{
	if (failed || offset > length || n > length - offset)
		return -1;
	uchar *p = mem;
	while (n) {
		uint k = offset % 512, m = 512 - k;
		if (m > n)
			m = n;
		if (!k && !writing && block(base + offset / 512, 0) < 0) {
			failed = 1;
			return -1;
		}
		if (writing)
			memcpy(sector.b + k, p, m);
		else
			memcpy(p, sector.b + k, m);
		hash = checksum(hash, p, m);
		offset += m;
		p += m;
		n -= m;
		if (writing && offset % 512 == 0 && block(base + offset / 512 - 1, 1) < 0) {
			failed = 1;
			return -1;
		}
	}
	return 0;
}

static int inspect(int bank, struct header *h)
{
	uint lba = 1 + bank * BANK;
	if (block(lba, 0) < 0)
		return -1;
	int blank = 1;
	for (int i = 0; i < 128; i++)
		if (sector.w[i])
			blank = 0;
	if (blank)
		return 0;
	memcpy(h, sector.b, sizeof(*h));
	if (h->magic != 0x3142584d || !h->gen || h->bytes > CAPACITY
	    || h->check != checksum(2166136261u, sector.b, 16))
		return -1;
	begin(0, bank, h->bytes);
	uchar buf[128];
	while (offset < length) {
		uint n = length - offset;
		if (n > sizeof(buf))
			n = sizeof(buf);
		if (storageio(buf, n) < 0)
			return -1;
	}
	return hash == h->hash ? 1 : -1;
}

int storageinit(void)
{
	out(0x3f6, 2);
	out(0x1f6, 0xa0);
	delay();
	out(0x1f2, 0);
	out(0x1f3, 0);
	out(0x1f4, 0);
	out(0x1f5, 0);
	out(0x1f7, 0xec);
	if (ready(1) < 0)
		return 0;
	words(sector.b, 0);
	capacity = sector.w[30];
	dmainit();
	state = "unrecognized";
	if (!capacity || rawblock(0,0)<0)return 0;
	if(!memcmp(sector.b+432,"MXDISK1",7)&&sector.b[510]==0x55&&sector.b[511]==0xaa){
        int mark=sector.b[439];uint start=disk32(sector.b+454),size=disk32(sector.b+458);
        journal=disk32(sector.b+440);
        if(mark>(journal?MARK_KEEP:MARK_DIRTY)||(journal&&(journal>=start||start-journal<JOURNAL_SECTORS))||sector.b[450]!=0x81||start<2048||!size||start>=capacity||size>capacity-start||start+size>0x10000000u)return 0;
        minixbase=start;minixsectors=size;memcpy(marker,sector.b,512);
        return mountminix(1,mark);
    }
    const char ident[] = "XII HOME SNAPSHOT 1";
    if(memcmp(sector.b,ident,sizeof(ident))){
            if(rawblock(2,0)<0||sector.b[24]!=0x5a||sector.b[25]!=0x4d)return 0;
            minixbase=0;minixsectors=capacity>0x10000000u?0x10000000u:capacity;
            return mountminix(0,0);
        }
    if(capacity<4099u||capacity>1u+2u*MAX_BANK)return 0;
	uint bank=sector.w[9];
	if (bank<2049u||bank>MAX_BANK||sector.w[8]!=1u+2u*bank||capacity!=sector.w[8])
		return 0;
	banksectors=bank;
	struct header h[2] = { { 0 } };
	int valid[2];
	for (int i = 0; i < 2; i++)
		valid[i] = inspect(i, h + i);
	int first = valid[1] == 1 && (valid[0] != 1 || h[1].gen > h[0].gen);
	for (int j = 0; j < 2; j++) {
		int i = first ^ j;
		if (valid[i] != 1)
			continue;
		begin(0, i, h[i].bytes);
		if (snapshot(0) == 0 && offset == length) {
			active = i;
			generation = h[i].gen;
			state = "ready";
			return mounted = 1;
		}
	}
	if (!valid[0] && !valid[1]) {
		state = "ready";
		return mounted = 1;
	}
	state = "invalid";
	return 0;
}

int commit(void)
{
	if(minixinstalled)return minixwriteable()?flush():-1;
	if (!mounted || generation == 0xffffffff)
		return -1;
	int bank = active == 0 ? 1 : 0;
	begin(1, bank, CAPACITY);
	if (snapshot(1) < 0)
		return -1;
	if (offset % 512) {
		memset(sector.b + offset % 512, 0, 512 - offset % 512);
		if (block(base + offset / 512, 1) < 0)
			return -1;
	}
	if (flush() < 0)
		return -1;
	struct header h = { 0x3142584d, generation + 1, offset, hash, 0 };
	h.check = checksum(2166136261u, (uchar *)&h, 16);
	memset(sector.b, 0, 512);
	memcpy(sector.b, &h, sizeof(h));
	if (block(base - 1, 1) < 0 || flush() < 0) {
		mounted = 0;
		state = "commit-error";
		return -1;
	}
	active = bank;
	generation = h.gen;
	return 0;
}

int storageroot(void){return rootdisk;}

void storageinfo(struct buf *b)
{
	word(b, "state ");
	word(b, eq(state,"minix-v3-readwrite")&&!minixwriteable()?"minix-v3-write-error":state);
	word(b, "\n");
	if(eq(state,"minix-v3-readonly")||eq(state,"minix-v3-dirty")||eq(state,"minix-v3-readwrite")){
        word(b,rootdisk?"subtree /\nreadonly ":"subtree /xii\nreadonly ");num(b,!minixwriteable());word(b,"\n");
    }
	if (mounted) {
		word(b, "subtree /home\n");
		field(b, "generation", generation);
		field(b, "capacity_bytes", CAPACITY);
	}
}

int storagefinished(void)
{
	return !failed && offset == length;
}
