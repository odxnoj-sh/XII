#include "k.h"
#include "kernel/pci.h"
static uint identity[128] __attribute__((aligned(512)));
static uint patience;
static struct drive {
	uint capacity, dma;
	char model[41];
} drives[4], *drive = drives;
static uint unit;
static ushort base, status;

static void delay(void)
{
	for (int i = 0; i < 4; i++)
		in(status);
}

#define DISK_SECONDS 30
#define PROBE_SECONDS 5
static int ready(int data)
{
	uint last = 256, seconds = 0;
	delay();
	for (int i = 0; i < 100000000 && seconds <= patience; i++) {
		if (i % 1024 == 1023) {
			out(0x70, 0);
			uint now = in(0x71);
			seconds += now != last;
			last = now;
		}
		uint s = in(base + 7);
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
	unsigned long n = 256;
	if (wr)
		asm volatile ("cld;rep outsw":"+S" (mem), "+c"(n):"d"(base):"memory");
	else
		asm volatile ("cld;rep insw":"+D" (mem), "+c"(n):"d"(base):"memory");
}

static void dmainit(void)
{
	const uchar *id = (const uchar *)identity;
	const struct pcidev *d = pcidevs, *end = pcidevs + pcicount;
	while (d < end && (d->class & 0xffff81) != 0x010180)
		d++;
	if (d == end || !(id[99] & 1) || !(id[127] | id[177]))
		return;
	uint bar = pciread(d, 32);
	if (!(bar & 1) || !(bar & 0xfffc))
		return;
	pcicommand(d, 5);
	drive->dma = (bar & 0xfffc) + (base == 0x170 ? 8 : 0);
}

static int transfer(void *mem, uint count, int wr)
{
	static uint table[2] __attribute__((aligned(8)));
	uint dma = drive->dma;
	table[0] = (unsigned long)mem;
	table[1] = 0x80000000u | count * 512;
	asm volatile ("outl %0,%w1"::"a"((uint)(unsigned long)table), "d"(dma + 4):"memory");
	out(dma, wr ? 0 : 8);
	out(dma + 2, in(dma + 2) | 6);
	out(base + 7, wr ? 0xca : 0xc8);
	out(dma, wr ? 1 : 9);
	int r = ready(0);
	for (int i = 0; !r && (in(dma + 2) & 3) == 1 && i < 1000000; i++)
		in(0x80);
	int left = in(dma + 2) & 3;
	out(dma, 0);
	asm volatile ("":::"memory");
	return r < 0 || left || ready(0) < 0 ? -1 : 0;
}

int ataio(uint lba, void *mem, uint count, int wr)
{
	if (lba >= 0x10000000u || lba >= drive->capacity || count > drive->capacity - lba)
		return -1;
	out(base + 6, 0xe0 | unit << 4 | ((lba>>24)&15));
	delay();
	out(base + 2, count);
	out(base + 3, lba);
	out(base + 4, lba >> 8);
	out(base + 5, lba >> 16);
	if (drive->dma) {
		if (transfer(mem, count, wr) == 0)
			return 0;
		drive->dma = 0;
		return ataio(lba, mem, count, wr);
	}
	out(base + 7, wr ? 0x30 : 0x20);
	for (uint i = 0; i < count; i++) {
		if (ready(1) < 0)
			return -1;
		words((uchar *)mem + i * 512, wr);
	}
	return ready(0);
}

int ataflush(void)
{
	out(base + 7, 0xe7);
	return ready(0);
}

uint ataselect(uint i)
{
	drive = drives + i;
	base = i < 2 ? 0x1f0 : 0x170;
	status = base + 0x206;
	unit = i & 1;
	return drive->capacity;
}

const char *atamodel(uint i)
{
	return drives[i].model;
}

void atastring(const void *id, char *model)
{
	for (uint i = 0; i < 40; i++)
		model[i] = ((const char *)id)[54 + (i ^ 1)];
}

uint ataprobe(uint i)
{
	ataselect(i);
	patience = PROBE_SECONDS;
	out(status, 2);
	out(base + 6, 0xa0 | unit << 4);
	delay();
	out(base + 2, 0);
	out(base + 3, 0);
	out(base + 4, 0);
	out(base + 5, 0);
	out(base + 7, 0xec);
	if (ready(1) < 0)
		return 0;
	words(identity, 0);
	patience = DISK_SECONDS;
	if (!identity[30])
		return 0;
	drive->capacity = identity[30];
	atastring(identity, drive->model);
	dmainit();
	return drive->capacity;
}
