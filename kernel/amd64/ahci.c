#include "platform.h"
#include "../../abi.h"
#include "../pci.h"


struct command {
	uint16_t flags, prdtl;
	volatile uint32_t transferred;
	uint64_t table;
	uint32_t reserved[4];
};
struct table {
	uint8_t fis[64], atapi[16], reserved[48];
	uint64_t address;
	uint32_t zero, count;
};
_Static_assert(sizeof(struct command)==32 && sizeof(struct table)==144,"AHCI descriptors");
static struct command slots[32] __attribute__((aligned(1024)));
static uint8_t received[256] __attribute__((aligned(256)));
static struct table table __attribute__((aligned(128)));
static uint16_t sector[256] __attribute__((aligned(512)));
static uint64_t port, capacity;
static int claimed;

static uint32_t reg(uint64_t addr)
{
	volatile uint32_t *p=physical_window(addr,1);
	return *p;
}
static void write32(uint64_t addr,uint32_t value)
{
	volatile uint32_t *p=physical_window(addr,1);
	*p=value;
}
static void microsecond(void) { uint8_t v; asm volatile("inb $0x80,%0" : "=a"(v)); }
static int wait_clear(uint64_t addr,uint32_t mask)
{
	for (unsigned i=0;i<10000000;i++) {
		if (!(reg(addr)&mask)) return 1;
		if (i<10000) asm volatile("pause");
		else microsecond();
	}
	return 0;
}
static int stop(void)
{
	write32(port+0x18,reg(port+0x18)&~1u);
	if (!wait_clear(port+0x18,1u<<15)) return 0;
	write32(port+0x18,reg(port+0x18)&~16u);
	return wait_clear(port+0x18,1u<<14);
}
static int transfer(uint8_t op,uint64_t lba)
{
	if (reg(port+0x38) || reg(port+0x34) || !wait_clear(port+0x20,0x88)) return 0;
	for (size_t i=0;i<64;i++) table.fis[i]=0;
	table.fis[0]=0x27; table.fis[1]=0x80; table.fis[2]=op;
	if (op==0x25 || op==0x35) {
		table.fis[7]=0x40;
		for (size_t i=0;i<6;i++) table.fis[(i<3?4:5)+i]=lba>>(8*i);
		table.fis[12]=1;
	}
	table.address=(uintptr_t)sector; table.count=511;
	slots[0]=(struct command){.flags=5|(op==0x35 ? 64 : 0),.prdtl=(op!=0xea),.table=(uintptr_t)&table};
	write32(port+0x10,0xffffffff);
	asm volatile("mfence" ::: "memory");
	write32(port+0x38,1);
	if (!wait_clear(port+0x38,1) || (reg(port+0x10)&(1u<<30)) || (reg(port+0x20)&1)) return 0;
	asm volatile("lfence" ::: "memory");
	return slots[0].transferred==(op==0xea ? 0u : 512u);
}
int sata_sector(uint64_t lba,void *dst)
{
	if (lba>=capacity) return -1;
	if (!transfer(0x25,lba)) { capacity=0; return -1; }
	for (unsigned i=0;i<512;i++) ((uint8_t *)dst)[i]=((uint8_t *)sector)[i];
	return 0;
}
static int sata_write(uint64_t lba,const void *src)
{
	if (lba>=capacity) return -1;
	for (unsigned i=0;i<512;i++) ((uint8_t *)sector)[i]=((const uint8_t *)src)[i];
	if (!transfer(0x35,lba) || !transfer(0xea,0)) { capacity=0; return -1; }
	return 0;
}
static int disk(void)
{
	write32(port+0x14,0);
	write32(port,(uintptr_t)slots); write32(port+4,0);
	write32(port+8,(uintptr_t)received); write32(port+12,0);
	write32(port+0x30,0xffffffff);
	write32(port+0x18,reg(port+0x18)|16);
	write32(port+0x18,reg(port+0x18)|1);
	if (!transfer(0xec,0) || (sector[83]&0xc400)!=0x4400 ||
	    ((sector[106]&0xd000)==0x5000 && (sector[117]!=256 || sector[118]))) return 0;
	uint64_t n=0;
	for (int j=3;j>=0;j--) n=(n<<16)|sector[100+j];
	if (!n || n>(1ULL<<48)) return 0;
	capacity=n;
	put("AHCI sectors="); hex(n); put("\n");
	return probe_partitions("ahci",n,sata_sector,(sector[83]&(1u<<13)) ? sata_write : NULL);
}
void ahci_probe(const struct pcidev *dev)
{
	if (claimed) return;
	uint32_t bar=pciread(dev,36);
	if (!(bar&~15u) || (bar&7)) return;
	pcicommand(dev,2);
	uint64_t base=bar&~15u;
	if (!physical_window(base+0x10ff,1)) return;
	if (reg(base+0x24)&1) {
		write32(base+0x28,reg(base+0x28)|2);
		if (!wait_clear(base+0x28,0x11)) return;
	}
	write32(base+4,(reg(base+4)|(1u<<31))&~2u);
	if (!(reg(base+4)&(1u<<31))) return;
	uint32_t ports=reg(base+12);
	for (unsigned i=0;i<32;i++) {
		if (!(ports&(1u<<i))) continue;
		port=base+0x100+i*128;
		if ((reg(port+0x28)&0xf0f)!=0x103 || reg(port+0x24)!=0x101 ||
		    reg(port+0x38) || reg(port+0x34)) continue;
		if (!stop()) return;
		pcicommand(dev,4);
		claimed=disk();
		if (claimed) return;
		capacity=0;
		if (!stop()) return;
	}
}
