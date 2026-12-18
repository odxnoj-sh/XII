#include "platform.h"

/* ACPI 6.6 sections 5.2.5 through 5.2.8 and 5.2.12.
 * PCI Firmware Specification, MCFG configuration-space base allocations. */
struct rsdp {
	char signature[8];
	uint8_t sum, oem[6], revision;
	uint32_t rsdt, length;
	uint64_t xsdt;
	uint8_t extended_sum, reserved[3];
} __attribute__((packed));
struct header {
	char signature[4];
	uint32_t length;
	uint8_t revision, sum, oem[6], table_id[8], revisions[12];
} __attribute__((packed));
_Static_assert(sizeof(struct header)==36,"ACPI header");
static uint64_t root;
static unsigned stride;
static int same(const char *a,const char *b,size_t n)
{
	for (size_t i=0;i<n;i++) if (a[i]!=b[i]) return 0;
	return 1;
}
static uint8_t sum(const uint8_t *p,size_t n)
{
	uint8_t s=0;
	while (n--) s+=*p++;
	return s;
}
void firmware_root(const void *bytes,size_t n)
{
	const struct rsdp *r=bytes;
	if (n<20 || !same(r->signature,"RSD PTR ",8) || sum(bytes,20)) return;
	if (r->revision>=2 && n>=sizeof(*r) && r->length>=sizeof(*r) &&
	    r->length<=n && !sum(bytes,r->length) && r->xsdt) {
		root=r->xsdt; stride=8;
	} else if (!root && r->rsdt) {
		root=r->rsdt; stride=4;
	}
}
static int copy_phys(uint64_t addr,void *dest,size_t n)
{
	uint8_t *d=dest;
	if (addr+n<addr) return 0;
	while (n) {
		const uint8_t *p=physical_window(addr,0);
		if (!p) return 0;
		size_t count=4096-(addr&4095);
		if (count>n) count=n;
		for (size_t i=0;i<count;i++) *d++=p[i];
		addr+=count; n-=count;
	}
	return 1;
}
static int valid_table(uint64_t addr,struct header *h)
{
	if (!addr || !copy_phys(addr,h,sizeof(*h)) || h->length<sizeof(*h) ||
	    h->length>1024*1024 || addr+h->length<addr) return 0;
	uint8_t s=0;
	size_t n=h->length;
	while (n) {
		const uint8_t *p=physical_window(addr,0);
		if (!p) return 0;
		size_t count=4096-(addr&4095);
		if (count>n) count=n;
		s+=sum(p,count);
		addr+=count; n-=count;
	}
	return !s;
}
static void madt(uint64_t addr,uint32_t length)
{
	if (length<44) return;
	unsigned cpus=0,ioapics=0;
	for (size_t off=44;off<length;) {
		uint8_t h[2];
		if (length-off<2 || !copy_phys(addr+off,h,2) || h[1]<2 || h[1]>length-off) return;
		uint32_t flags;
		if ((h[0]==0 && h[1]>=8) || (h[0]==9 && h[1]>=16)) {
			if (!copy_phys(addr+off+(h[0]?8:4),&flags,4)) return;
			if (flags&1) cpus++;
		} else if (h[0]==1 && h[1]>=12) {
			uint32_t io[2];
			if (!copy_phys(addr+off+4,io,sizeof(io))) return;
			irq_controller(io[0],io[1]); ioapics++;
		} else if (h[0]==2 && h[1]>=10) {
			struct { uint8_t bus,src; uint32_t gsi; uint16_t flags; } __attribute__((packed)) iso;
			if (!copy_phys(addr+off+2,&iso,sizeof(iso))) return;
			if (!iso.bus && !iso.src) irq_timer_override(iso.gsi,iso.flags);
		}
		off+=h[1];
	}
	put("ACPI CPUs="); hex(cpus); put(" IOAPICs="); hex(ioapics); put("\n");
}
static void mcfg(uint64_t addr,uint32_t length)
{
	struct allocation { uint64_t base; uint16_t segment; uint8_t first,last; uint32_t reserved; } a;
	if (length<44 || (length-44)%sizeof(a)) return;
	for (size_t off=44;off<length;off+=sizeof(a)) {
		if (!copy_phys(addr+off,&a,sizeof(a)) || a.last<a.first ||
		    !a.base || (a.base&0xfffff) || a.base>UINT64_MAX-(1ULL<<28)) continue;
		/* MCFG base is relative to bus zero, including for nonzero start bus. */
		for (unsigned bus=a.first;bus<=a.last;bus++) {
			for (unsigned dev=0;dev<32;dev++) {
				unsigned functions=1;
				for (unsigned fn=0;fn<functions;fn++) {
					uint64_t page=a.base+((uint64_t)bus<<20)+(dev<<15)+(fn<<12);
					volatile uint32_t *cfg=physical_window(page,1);
					if (!cfg || (uint16_t)cfg[0]==0xffff) continue;
					if (fn==0 && (cfg[3]&(1u<<23))) functions=8;
					uint32_t class=cfg[2]>>8;
					if (class==0x010802 || class==0x010601 || class==0x0c0330) {
						put("PCI class="); hex(class); put(" sbdf=");
						hex(((uint64_t)a.segment<<16)|(bus<<8)|(dev<<3)|fn); put("\n");
						if (class==0x010601) ahci_probe(page);
						if (class==0x010802) nvme_probe(page);
					}
				}
			}
		}
	}
}
void discover_firmware(void)
{
	struct header h;
	if (!root || !valid_table(root,&h) || !same(h.signature,stride==8?"XSDT":"RSDT",4) ||
	    (h.length-sizeof(h))%stride) return;
	uint32_t length=h.length;
	for (size_t off=sizeof(h);off<length;off+=stride) {
		uint64_t addr=0;
		if (!copy_phys(root+off,&addr,stride) || !valid_table(addr,&h)) continue;
		if (same(h.signature,"APIC",4)) madt(addr,h.length);
		if (same(h.signature,"MCFG",4)) mcfg(addr,h.length);
	}
}
