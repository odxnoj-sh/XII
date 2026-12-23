#include "platform.h"
#include "../../abi.h"
#include "../pci.h"



#define DEPTH 4
struct sqe {
	uint8_t opcode,flags;
	uint16_t cid;
	uint32_t nsid;
	uint64_t reserved,metadata,prp1,prp2;
	uint32_t cdw[6];
};
struct cqe {
	uint32_t result,reserved;
	uint16_t sqhead,sqid,cid,status;
};
_Static_assert(sizeof(struct sqe)==64 && sizeof(struct cqe)==16,"NVMe queue layout");
struct queue {
	struct sqe sq[DEPTH] __attribute__((aligned(4096)));
	volatile struct cqe cq[DEPTH] __attribute__((aligned(4096)));
	unsigned tail,head,phase,id;
	uint16_t cid;
};
static struct queue admin,io;
static uint8_t buffer[4096] __attribute__((aligned(4096)));
static uint64_t base,sectors;
static uint32_t doorbell,nsid;
static int claimed;

static uint32_t rd(unsigned off) { return *(volatile uint32_t *)physical_window(base+off,1); }
static void wr(unsigned off,uint32_t v) { *(volatile uint32_t *)physical_window(base+off,1)=v; }
static void microsecond(void) { uint8_t v; asm volatile("inb $0x80,%0" : "=a"(v)); }
static int ready(int wanted,unsigned halfseconds)
{
	for (unsigned i=0;i<(halfseconds+1)*500000;i++) {
		uint32_t s=rd(0x1c);
		if ((s&1)==(unsigned)wanted) return 1;
		if (wanted && (s&2)) break;
		microsecond();
	}
	return 0;
}
static int submit(struct queue *q,struct sqe cmd)
{
	cmd.cid=++q->cid;
	q->sq[q->tail]=cmd;
	q->tail=(q->tail+1)%DEPTH;
	asm volatile("sfence" ::: "memory");
	wr(0x1000+2*q->id*doorbell,q->tail);
	volatile struct cqe *c=&q->cq[q->head];
	for (unsigned i=0;i<10000000;i++) {
		uint16_t status=c->status;
		if ((status&1)!=q->phase) {
			if (i<10000) asm volatile("pause");
			else microsecond();
			continue;
		}
		asm volatile("lfence" ::: "memory");
		int ok=!(status>>1) && c->cid==cmd.cid && c->sqid==q->id && c->sqhead<DEPTH;
		if (++q->head==DEPTH) { q->head=0; q->phase^=1; }
		wr(0x1000+(2*q->id+1)*doorbell,q->head);
		return ok;
	}
	return 0;
}
static int nvme_sector(uint64_t lba,void *dst)
{
	if (lba>=sectors || !submit(&io,(struct sqe){.opcode=2,.nsid=nsid,.prp1=(uintptr_t)buffer,
		.cdw={(uint32_t)lba,(uint32_t)(lba>>32),0}})) {
		sectors=0;
		return -1;
	}
	for (size_t i=0;i<512;i++) ((uint8_t *)dst)[i]=buffer[i];
	return 0;
}
static int nvme_write(uint64_t lba,const void *src)
{
	if (lba>=sectors) return -1;
	for (size_t i=0;i<512;i++) buffer[i]=((const uint8_t *)src)[i];
	if (!submit(&io,(struct sqe){.opcode=1,.nsid=nsid,.prp1=(uintptr_t)buffer,
	    .cdw={(uint32_t)lba,(uint32_t)(lba>>32),1u<<30}})) { sectors=0; return -1; }
	return 0;
}
void nvme_probe(const struct pcidev *dev)
{
	if (claimed) return;
	uint32_t lo=pciread(dev,16);
	if ((lo&7)!=4) return;
	base=((uint64_t)pciread(dev,20)<<32)|(lo&~15u);
	if (!base || base>UINT64_MAX-0x100000 || !physical_window(base+0xfffff,1)) return;
	pcicommand(dev,2);
	uint64_t cap=rd(0)|((uint64_t)rd(4)<<32);
	if ((cap&65535)<DEPTH-1 || !(cap&(1ULL<<37)) || ((cap>>48)&15)) return;
	doorbell=4u<<((cap>>32)&15);
	uint32_t cc=rd(0x14);
	if (cc&1) wr(0x14,cc&~1u);
	if (!ready(0,(cap>>24)&255)) return;
	pcicommand(dev,4);
	wr(0x0c,UINT32_MAX);
	__builtin_memset(&admin,0,sizeof(admin)); __builtin_memset(&io,0,sizeof(io));
	admin.phase=io.phase=1; io.id=1;
	wr(0x24,((DEPTH-1)<<16)|(DEPTH-1));
	wr(0x28,(uintptr_t)admin.sq); wr(0x2c,0);
	wr(0x30,(uintptr_t)admin.cq); wr(0x34,0);
	wr(0x14,(4u<<20)|(6u<<16)|1);
	if (!ready(1,(cap>>24)&255)) return;

	if (!submit(&admin,(struct sqe){.opcode=9,.cdw={7,0}}) ||
	    !submit(&admin,(struct sqe){.opcode=5,.prp1=(uintptr_t)io.cq,.cdw={((DEPTH-1)<<16)|1,1}}) ||
	    !submit(&admin,(struct sqe){.opcode=1,.prp1=(uintptr_t)io.sq,.cdw={((DEPTH-1)<<16)|1,0x10001}})) return;
	if (!submit(&admin,(struct sqe){.opcode=6,.prp1=(uintptr_t)buffer,.cdw={2}})) return;
	__builtin_memcpy(&nsid,buffer,4);
	if (!nsid || !submit(&admin,(struct sqe){.opcode=6,.nsid=nsid,.prp1=(uintptr_t)buffer})) return;
	unsigned format=buffer[26]&15;
	if ((buffer[26]&0x70) || format>buffer[25] || buffer[128+4*format] ||
	    buffer[129+4*format] || buffer[130+4*format]!=9 || (buffer[29]&7)) return;
	__builtin_memcpy(&sectors,buffer,8);
	if (!sectors) return;
	put("NVMe sectors="); hex(sectors); put("\n");
	claimed=probe_partitions("nvme",sectors,nvme_sector,nvme_write);
	if (claimed) return;
	sectors=0;
	wr(0x14,rd(0x14)&~1u);
	ready(0,(cap>>24)&255);
}
