#include "k.h"
#include "kernel/nic.h"

#define RING 8192
static uchar rx[RING + 16 + 1536] __attribute__((aligned(256)));
static uchar tx[4][1536] __attribute__((aligned(16)));
static uint io, rxpos, txnext;

static uint rd32(uint p)
{
	uint v;
	asm volatile ("inl %w1,%0":"=a"(v):"d"(io + p));
	return v;
}

static void wr32(uint p, uint v)
{
	asm volatile ("outl %0,%w1"::"a"(v), "d"(io + p));
}

static ushort rd16(uint p)
{
	ushort v;
	asm volatile ("inw %w1,%0":"=a"(v):"d"(io + p));
	return v;
}

static void wr16(uint p, ushort v)
{
	asm volatile ("outw %0,%w1"::"a"(v), "d"(io + p));
}

static void receiver(void)
{
	wr32(0x30, (uint)(unsigned long)rx);
	rxpos = 0;
	out(io + 0x37, 12);
	wr32(0x44, 0x8a);
}

static int start(const struct pcidev *d, uchar *mac)
{
	uint bar = pciread(d, 16);
	if (d->vendor != 0x10ec || d->device != 0x8139 || !(bar & 1) ||
	    (bar & ~3u) < 0x100 || (bar & ~3u) > 0xff00)
		return -1;
	io = bar & ~3u;
	pcicommand(d, 5);
	out(io + 0x52, 0);
	out(io + 0x37, 16);
	int timeout = 100000;
	while ((in(io + 0x37) & 16) && --timeout);
	if (!timeout)
		return -1;
	wr16(0x3c, 0);
	for (int i = 0; i < 4; i++)
		wr32(0x20 + 4 * i, (uint)(unsigned long)tx[i]);
	receiver();
	wr32(0x40, 0x03000700);
	wr16(0x3e, 0xffff);
	for (int i = 0; i < 6; i++)
		mac[i] = in(io + i);
	wr16(0x3c, 5);
	return 0;
}

static int send(const void *p, uint n)
{
	uint slot = txnext % 4;
	if (!(rd32(0x10 + 4 * slot) & 0x2000))
		return -1;
	memcpy(tx[slot], p, n);
	asm volatile ("":::"memory");
	wr32(0x10 + 4 * slot, n);
	txnext++;
	return 0;
}

static int receive(void *p)
{
	if (in(io + 0x37) & 1)
		return 0;
	asm volatile ("":::"memory");
	ushort *h = (void *)(rx + rxpos);
	uint size = h[1];
	int good = h[0] & 1;
	if (size == 0xfff0)
		return 0;
	if (size < 4 || size > NIC_FRAME + 4) {
		out(io + 0x37, 4);
		receiver();
		return -1;
	}
	good = good && size >= 18;
	if (good)
		memcpy(p, rx + rxpos + 4, size - 4);
	rxpos = ((rxpos + size + 7) & ~3u) % RING;
	wr16(0x38, rxpos - 16);
	return good ? (int)size - 4 : -1;
}

static int linkup(void)
{
	return !(in(io + 0x58) & 4);
}

static int interrupt(void)
{
	ushort status = rd16(0x3e);
	if (status)
		wr16(0x3e, status);
	return status;
}

const struct nic rtl8139 = { .name = "rtl8139", .start = start, .send = send, .receive = receive, .link = linkup, .interrupt = interrupt };
