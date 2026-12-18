#include "platform.h"
#include <cpuid.h>

#define PAGE 4096ULL
#define WINDOW (1ULL << 32)
#define CAPACITY 512
struct span { uint64_t lo, hi; };
struct pool { struct span ranges[CAPACITY]; size_t count; };
static struct pool available, reserved;
static uint64_t phys_limit;
extern char kernel_end[];
extern volatile uint64_t window_pt[];

void serial_byte(char c)
{
	framebuffer_put(c);
	if (c == '\n') serial_byte('\r');
	for (unsigned i = 0; i < 65536; i++) {
		unsigned char status;
		asm volatile("inb %w1,%0" : "=a"(status) : "Nd"(0x3fd));
		if (status & 0x20) {
			asm volatile("outb %0,%w1" :: "a"(c), "Nd"(0x3f8));
			return;
		}
	}
}
void put(const char *s)
{
	while (*s) serial_byte(*s++);
}

void hex(uint64_t value)
{
	char buf[17];
	buf[16] = 0;
	for (int i = 15; i >= 0; i--, value >>= 4)
		buf[i] = "0123456789abcdef"[value & 15];
	put(buf);
}

_Noreturn void fail(const char *why)
{
	put("MINIXEL amd64 FAIL ");
	put(why);
	put("\n");
	for (;;) asm volatile("cli; hlt");
}

/* Sorted disjoint spans, proportional to fragmentation rather than RAM size. */
static void include(struct pool *p, uint64_t lo, uint64_t hi)
{
	if (hi <= lo) return;
	size_t i = 0, end;
	while (i < p->count && p->ranges[i].hi < lo) i++;
	for (end = i; end < p->count && p->ranges[end].lo <= hi; end++) {
		if (p->ranges[end].lo < lo) lo = p->ranges[end].lo;
		if (p->ranges[end].hi > hi) hi = p->ranges[end].hi;
	}
	if (end == i) {
		if (p->count == CAPACITY) fail("range capacity");
		for (size_t j = p->count++; j > i; j--) p->ranges[j] = p->ranges[j-1];
	} else {
		size_t dst = i+1;
		for (size_t j = end; j < p->count; j++) p->ranges[dst++] = p->ranges[j];
		p->count = dst;
	}
	p->ranges[i] = (struct span){lo, hi};
}

static void region(uint64_t base, uint64_t size, int usable)
{
	if (!size || base >= phys_limit) return;
	uint64_t end = size > phys_limit-base ? phys_limit : base+size;
	if (usable) include(&available, (base+PAGE-1)&-PAGE, end&-PAGE);
	else include(&reserved, base&-PAGE, (end+PAGE-1)&-PAGE);
}

struct tag { uint32_t type, size; };
struct entry { uint64_t base, length; uint32_t type, reserved; };
struct mmap_tag { struct tag tag; uint32_t stride, version; };

static void boot_map(uintptr_t addr)
{
	if ((addr & 7) || addr > WINDOW-8) fail("boot pointer");
	size_t size = *(uint32_t *)addr;
	if (size < 16 || size > WINDOW-addr || (size & 7)) fail("boot size");
	region(0, (uintptr_t)kernel_end, 0);
	region(addr, size, 0);
	for (size_t off = 8; off <= size-8;) {
		const struct tag *t = (void *)(addr+off);
		if (t->size < 8 || t->size > size-off) fail("tag size");
		if (!t->type) {
			if (t->size != 8 || off+8 != size) fail("end tag");
			return;
		}
		if (t->type == 8) {
			uint64_t bytes, base = framebuffer_init(t,t->size,phys_limit,&bytes);
			if (base) region(base,bytes,0);
		}
		if (t->type == 14 || t->type == 15) firmware_root(t+1,t->size-8);
		if (t->type == 3) {
			const uint32_t *m = (void *)(t+1);
			if (t->size < 16 || m[1] < m[0]) fail("module");
			region(m[0], m[1]-m[0], 0);
			if (t->size==21 && m[1]>m[0] && __builtin_memcmp(m+2,"root",5)==0) ramdisk(m[0],m[1]-m[0]);
		}
		if (t->type == 6) {
			const struct mmap_tag *m = (void *)t;
			if (t->size < sizeof(*m) || m->stride < sizeof(struct entry)
			    || (m->stride & 7) || (t->size-sizeof(*m)) % m->stride) fail("memory map");
			for (size_t j = sizeof(*m); j < t->size; j += m->stride) {
				const struct entry *e = (void *)((uintptr_t)t+j);
				region(e->base, e->length, e->type == 1);
			}
		}
		off += ((size_t)t->size+7)&~7ULL;
	}
	fail("missing end tag");
}

static struct pool free_pages;
static uint64_t total_page_bytes;
static uint64_t count_pages(void)
{
	uint64_t pages = 0;
	for (size_t i = 0; i < free_pages.count; i++)
		pages += (free_pages.ranges[i].hi-free_pages.ranges[i].lo)/PAGE;
	return pages;
}

static void init_pages(void)
{
	for (size_t i = 0; i < available.count; i++) {
		struct span a = available.ranges[i];
		for (size_t j = 0; j < reserved.count && a.lo < a.hi; j++) {
			struct span r = reserved.ranges[j];
			if (r.lo >= a.hi) break;
			if (r.hi <= a.lo) continue;
			include(&free_pages, a.lo, r.lo);
			a.lo = r.hi;
		}
		include(&free_pages, a.lo, a.hi);
	}
	total_page_bytes = count_pages() * PAGE;
}
uint64_t free_bytes(void) { return count_pages() * PAGE; }
uint64_t total_bytes(void) { return total_page_bytes; }

uint64_t alloc_table(void)
{
	if (!free_pages.count || free_pages.ranges[0].lo>=(1ULL<<30)) return 0;
	uint64_t addr=free_pages.ranges[0].lo;
	if ((free_pages.ranges[0].lo+=PAGE)==free_pages.ranges[0].hi) {
		for (size_t i=1;i<free_pages.count;i++) free_pages.ranges[i-1]=free_pages.ranges[i];
		free_pages.count--;
	}
	for (size_t i=0;i<512;i++) ((uint64_t *)addr)[i]=0;
	return addr;
}

uint64_t alloc_page(void)
{
	if (!free_pages.count) return 0;
	struct span *s = &free_pages.ranges[free_pages.count-1];
	s->hi -= PAGE;
	if (s->hi == s->lo) free_pages.count--;
	return s->hi;
}

/* A single BSP mapping, valid until the next window operation. */
void *physical_window(uint64_t physical, int device)
{
	if (physical >= phys_limit) return NULL;
	window_pt[0] = (physical&-PAGE) | 3 | (device ? 0x18 : 0);
	asm volatile("invlpg (%0)" :: "r"(WINDOW) : "memory");
	return (void *)(WINDOW+(physical & (PAGE-1)));
}

void free_page(uint64_t frame)
{
	include(&free_pages, frame, frame+PAGE);
}

void amd64_boot(uintptr_t info)
{
	unsigned a,b,c,d;
	unsigned bits = 36;
	if (__get_cpuid(0x80000008,&a,&b,&c,&d)) bits = a & 255;
	if (bits < 32 || bits > 52) fail("physical address width");
	phys_limit = 1ULL << bits;
	boot_map(info);
	init_pages();
	uint64_t pages = count_pages(), frame = alloc_page();
	if (!frame || count_pages()+1 != pages) fail("allocation");
	volatile uint64_t *p = (void *)WINDOW;
	window_pt[0] = frame | 3;
	asm volatile("invlpg (%0)" :: "r"(p) : "memory");
	for (size_t i = 0; i < PAGE/8; i++) p[i] = frame+i;
	for (size_t i = 0; i < PAGE/8; i++) if (p[i] != frame+i) fail("frame access");
	window_pt[0] = 0;
	asm volatile("invlpg (%0)" :: "r"(p) : "memory");
	include(&free_pages, frame, frame+PAGE);
	if (count_pages() != pages) fail("free count");
	put("MINIXEL amd64 PASS frame="); hex(frame); put(" pages="); hex(pages); put("\n");
	discover_firmware();
	run_userspace();
}
