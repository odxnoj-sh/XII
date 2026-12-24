#include "k.h"
#include "kernel/nic.h"

#define RXN 32
#define TXN 16
#define BUFFER 2048
enum {
	CTRL = 0, STATUS = 8, EERD = 0x14, ICR = 0xc0, IMS = 0xd0, IMC = 0xd8,
	RCTL = 0x100, TCTL = 0x400, TIPG = 0x410,
	RDBAL = 0x2800, RDBAH = 0x2804, RDLEN = 0x2808, RDH = 0x2810, RDT = 0x2818,
	TDBAL = 0x3800, TDBAH = 0x3804, TDLEN = 0x3808, TDH = 0x3810, TDT = 0x3818,
	MTA = 0x5200, RAL = 0x5400, RAH = 0x5404
};
struct rxdesc {
	uint lo, hi;
	ushort length, checksum;
	uchar status, errors;
	ushort special;
};
struct txdesc {
	uint lo, hi;
	ushort length;
	uchar cso, command, status, css;
	ushort special;
};
static volatile struct rxdesc rxd[RXN] __attribute__((aligned(128)));
static volatile struct txdesc txd[TXN] __attribute__((aligned(128)));
static uchar *buffers[(RXN + TXN) / 2];
static volatile uchar *regs;
static uint rxnext, txnext;

static const ushort devices[] = {
	0x1004, 0x100e, 0x100f, 0x1010, 0x1019, 0x1075, 0x1076, 0x1078, 0x1079, 0x107c,
	0x10d3, 0x10ea, 0x10eb, 0x10f5, 0x1502, 0x1503, 0x150c, 0x153a, 0x153b, 0x1559,
	0x155a, 0x156f, 0x1570, 0x15a0, 0x15a1, 0x15a2, 0x15a3, 0x15b7, 0x15b8, 0x15bb,
	0x15bc, 0x15bd, 0x15be, 0x15d7, 0x15d8, 0x15e3
};

static uint rd(uint r)
{
	return *(volatile uint *)(regs + r);
}

static void wr(uint r, uint v)
{
	*(volatile uint *)(regs + r) = v;
}

static uchar *buffer(uint i)
{
	return buffers[i / 2] + i % 2 * BUFFER;
}

static int supported(const struct pcidev *d)
{
	if (d->vendor != 0x8086)
		return 0;
	for (uint i = 0; i < sizeof(devices) / sizeof(devices[0]); i++)
		if (devices[i] == d->device)
			return 1;
	return 0;
}

static int start(const struct pcidev *d, uchar *mac)
{
	uint bar = pciread(d, 16);
	if (!supported(d) || (bar & 1) || !(bar & ~15u) || ((bar & 6) == 4 && pciread(d, 20)))
		return -1;
	regs = mapio(bar & ~15u, 0x20000);
	if (!regs)
		return -1;
	pcicommand(d, 6);
	uint lo = rd(RAL), hi = rd(RAH);
	wr(IMC, ~0u);
	wr(RCTL, 0);
	wr(TCTL, 8);
	rd(STATUS);
	wr(CTRL, rd(CTRL) | 1u << 26);
	int timeout = 1000000;
	do
		in(0x80);
	while ((rd(CTRL) & 1u << 26) && --timeout);
	if (!timeout)
		return -1;
	wr(IMC, ~0u);
	rd(ICR);
	if (!lo && !(hi & 0xffff)) {
		lo = rd(RAL);
		hi = rd(RAH);
	}
	if ((!lo && !(hi & 0xffff)) || (lo & 1))
		return -1;
	wr(RAL, lo);
	wr(RAH, (hi & 0xffff) | 1u << 31);
	for (int i = 0; i < 6; i++)
		mac[i] = i < 4 ? lo >> 8 * i : hi >> 8 * (i - 4);
	for (uint i = 0; i < 128; i++)
		wr(MTA + 4 * i, 0);
	wr(CTRL, (rd(CTRL) | 0x40) & ~(1u << 3 | 1u << 31 | 1u << 7));
	for (uint i = 0; i < (RXN + TXN) / 2; i++)
		if (!(buffers[i] = (uchar *)page()))
			return -1;
	for (uint i = 0; i < RXN; i++)
		rxd[i].lo = (uint)(unsigned long)buffer(i);
	for (uint i = 0; i < TXN; i++) {
		txd[i].lo = (uint)(unsigned long)buffer(RXN + i);
		txd[i].status = 1;
	}
	wr(RDBAL, (uint)(unsigned long)rxd);
	wr(RDBAH, 0);
	wr(RDLEN, sizeof(rxd));
	wr(RDH, 0);
	wr(TDBAL, (uint)(unsigned long)txd);
	wr(TDBAH, 0);
	wr(TDLEN, sizeof(txd));
	wr(TDH, 0);
	wr(TDT, 0);
	wr(TIPG, 10 | 8 << 10 | 6 << 20);
	wr(TCTL, 1u << 1 | 1u << 3 | 15u << 4 | 64u << 12);
	wr(RCTL, 1u << 1 | 1u << 15 | 1u << 26);
	wr(RDT, RXN - 1);
	wr(IMS, 1u << 2 | 1u << 4 | 1u << 6 | 1u << 7);
	return 0;
}

static int send(const void *p, uint n)
{
	volatile struct txdesc *t = txd + txnext;
	if (!(t->status & 1))
		return -1;
	memcpy(buffer(RXN + txnext), p, n);
	t->length = n;
	t->status = 0;
	t->command = 1 | 2 | 8;
	asm volatile ("":::"memory");
	txnext = (txnext + 1) % TXN;
	wr(TDT, txnext);
	return 0;
}

static int receive(void *p)
{
	volatile struct rxdesc *r = rxd + rxnext;
	if (!(r->status & 1))
		return 0;
	asm volatile ("":::"memory");
	int n = (r->status & 2) && !r->errors && r->length <= NIC_FRAME ? r->length : -1;
	if (n > 0)
		memcpy(p, buffer(rxnext), n);
	r->status = 0;
	asm volatile ("":::"memory");
	wr(RDT, rxnext);
	rxnext = (rxnext + 1) % RXN;
	return n;
}

static int linkup(void)
{
	return !!(rd(STATUS) & 2);
}

static int interrupt(void)
{
	return rd(ICR);
}

const struct nic e1000 = { .name = "e1000", .start = start, .send = send, .receive = receive, .link = linkup, .interrupt = interrupt };
