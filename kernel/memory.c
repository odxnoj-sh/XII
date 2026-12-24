#include "k.h"
#define FRAMES (BASE / PAGE)
static uchar avail[FRAMES / 8], busy[FRAMES / 8];
#define SHARES (PAGE / sizeof(ushort))
static ushort *shares[FRAMES / SHARES];
static uint pd[1024] __attribute__((aligned(4096)));
uint memtotal, usable, used, limit;
static uint freehint;
static int promised;
extern char bend[], readonly_end[];
static int bit(uchar *b, uint i)
{
	return b[i / 8] & (1 << (i % 8));
}

static void set(uchar *b, uint i, int v)
{
	if (v)
		b[i / 8] |= 1 << (i % 8);
	else
		b[i / 8] &= ~(1 << (i % 8));
}

struct region {
	unsigned long long base, size;
	uint type;
} __attribute__((packed));
static void memscan(struct region *r, int n)
{
    limit = 0;
    memtotal = 0;
    memset(avail, 0, sizeof(avail));
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < n; i++) {
            if (!r[i].size || (r[i].type != 1) != pass)
                continue;
            unsigned long long end = r[i].base + r[i].size;
            if (end < r[i].base)
                panic("bad E820 range");
            if (r[i].base >= FRAMES * PAGE)
                continue;
            uint hi = end > FRAMES * PAGE ? FRAMES * PAGE : (uint)end;
            uint lo = (uint)r[i].base;
            uint first = pass ? lo / PAGE : (lo + PAGE - 1) / PAGE;
            uint last = pass ? (hi + PAGE - 1) / PAGE : hi / PAGE;
            if (!pass && first < last && last > limit)
                limit = last;
            for (uint j = first; j < last; j++)
                set(avail, j, !pass);
        }
    }

    memtotal = limit * PAGE;
}

void memory(void)
{
	struct region *r = (void *)0x5000;
	int n = *(volatile ushort *)0x4ffc;
	if (n < 1 || n > 64)
		panic("bad E820 entry count");
	memscan(r, n);
	usable = 0;
	for (uint i = 0; i < limit; i++) {
		if (i * PAGE < (uint)bend)
			set(avail, i, 0);
		if (bit(avail, i))
			usable++;
	}
	uint frame = limit;
	for (uint base = 0; base < limit; base += 1024) {
		while (frame && !bit(avail, frame - 1)) frame--;
		if (!frame) panic("no identity table");
		uint *table = (uint *)(--frame * PAGE);
		set(avail, frame, 0);
		usable--;
		memset(table, 0, PAGE);
		for (uint j = 0; j < 1024 && base + j < limit; j++) {
			uint addr = (base + j) * PAGE;
			if (addr) table[j] = addr | ((addr >= 0x100000 && addr < (uint)readonly_end) ? 1 : 3);
		}
		pd[base / 1024] = (uint)table | 3;
	}
	if (!usable)
		panic("no usable frames");
	asm volatile ("mov %0,%%cr3"::"r" (pd):"memory");
	uint cr;
	asm volatile ("mov %%cr0,%0":"=r" (cr));
	cr |= 0x80010000;
	asm volatile ("mov %0,%%cr0"::"r" (cr):"memory");

	while (frame && !bit(avail, frame - 1)) frame--;
	if (!frame) panic("no free frame");
	freehint = frame - 1;
	volatile uint *probe = page();
	if ((uint)probe != (frame - 1) * PAGE) panic("high frame allocation");
	probe[1023] = (uint)probe;
	if (probe[1023] != (uint)probe) panic("high frame access");
	release((void *)probe);
	if (page() != (uint *)probe || probe[1023]) panic("high frame reuse");
	release((void *)probe);
	freehint = 0;
}

void *mapio(uint physical, uint size)
{
	static uint top = 0xe0000000u;
	uint first = physical & ~(PAGE - 1), va = top;
	uint n = (physical - first + size + PAGE - 1) / PAGE;
	if (!size || size > 0u - physical || n > (0xffc00000u - top) / PAGE)
		return 0;
	for (uint i = 0; i < n; i++, top += PAGE) {
		uint *entry = pd + (top >> 22);
		if (!(*entry & 1)) {
			uint *table = page();
			if (!table)
				return 0;
			*entry = (uint)table | 3;
		}
		((uint *)(*entry & ~4095u))[top >> 12 & 1023] = (first + i * PAGE) | 0x1bu;
	}
	activate(0);
	return (void *)(va + (physical - first));
}
static uint findfree(uint start, uint end)
{
    if (start >= end)
        return end;
    for (uint byte = start / 8; byte <= (end - 1) / 8; byte++) {
        uint bits = avail[byte] & (uchar)~busy[byte];
        if (byte == start / 8)
            bits &= 0xffu << (start % 8);
        if (bits) {
            uint i = byte * 8 + (uint)__builtin_ctz(bits);
            return i < end ? i : end;
        }
    }
    return end;
}

uint *page(void)
{
    if ((int)(usable - used) <= promised)
        return 0;
    uint i = findfree(freehint, limit);
    if (i == limit)
        return 0;
    set(busy, i, 1);
    used++;
    freehint = i + 1;
    return memset((void *)(i * PAGE), 0, PAGE);
}

static ushort *shared(uint frame, int create)
{
    ushort **table = shares + frame / SHARES;
    if (!*table && create && (*table = (ushort *)page())) {
        used--;
        usable--;
    }
    return *table ? *table + frame % SHARES : 0;
}

void release(void *p)
{
    uint i = (uint)p / PAGE;
    if (((uint)p & (PAGE - 1)) || i >= limit || !bit(avail, i) ||
        !bit(busy, i) || !used)
        panic("bad frame release");
    ushort *count = shared(i, 0);
    if (count && *count) {
        --*count;
        promised--;
        return;
    }
    set(busy, i, 0);
    used--;
    if (i < freehint)
        freehint = i;
}

void activate(struct proc *p)
{
	asm volatile ("mov %0,%%cr3"::"r" (p ? p->pd : pd):"memory");
}




static uint *userslot(struct proc *p, uint i, int create)
{
    if (!p || !p->pd || i >= USER_PAGES) return 0;
    uint *entry = &p->pd[(BASE >> 22) + i / 1024];
    if (!(*entry & 1)) {
        if (!create) return 0;
        uint *table = page();
        if (!table) return 0;
        *entry = (uint)table | 7;
    }
    return (uint *)(*entry & ~4095u) + i % 1024;
}
uint userpte(struct proc *p, uint i)
{
    uint *s = userslot(p, i, 0);
    return s ? *s : 0;
}

int space(struct proc *p)
{

    if (!p || p->pd || p->pt)
        return -1;
    uint *directory = page();
    if (!directory)
        return -1;
    uint *table = page();
    if (!table) {
        release(directory);
        return -1;
    }
    memcpy(directory, pd, PAGE);
    directory[BASE >> 22] = (uint)table | 7;
    p->pt = table;
    p->pd = directory;
    return 0;
}

void drop(struct proc *p)
{
    if (!p->pd) return;
    for (uint i = 0; i < USER_PAGES / 1024; i++) {
        uint entry = p->pd[(BASE >> 22) + i];
        if (!(entry & 1)) continue;
        uint *table = (uint *)(entry & ~4095u);
        for (uint j = 0; j < 1024; j++)
            if (table[j] & 1) release((void *)(table[j] & ~4095u));
        release(table);
    }
    release(p->pd);
    p->pt = p->pd = 0;
    promised += p->lent;
    p->lent = 0;
}

int map(struct proc *p, uint addr, int wr)
{
    if (!p || !p->pd || addr < BASE || addr >= TOP || addr & (PAGE-1)) return -1;
    uint i = (addr - BASE) / PAGE;
    if (userpte(p,i)) return -1;
    uint *v = page();
    if (!v) return -1;
    uint *slot = userslot(p,i,1);
    if (!slot) { release(v); return -1; }
    *slot = (uint)v | 5 | (wr ? 2 : 0);
    return 0;
}

static void invalidate(uint va)
{
	asm volatile ("invlpg (%0)"::"r"(va):"memory");
}

int share(struct proc *to, struct proc *from, int lend)
{
    for (uint i = 0; i < USER_PAGES; i++) {
        uint *src = userslot(from, i, 0);
        if (!src) { i |= 1023; continue; }
        if (!*src) continue;
        ushort *count = shared(*src / PAGE, 1);
        uint *dst = count && *count < 65535 ? userslot(to, i, 1) : 0;
        if (!dst || (!lend && (int)(usable - used) <= promised)) return -1;
        if (*src & 2) *src = (*src & ~2u) | SHARED;
        *dst = *src;
        ++*count;
        if (lend) to->lent++;
        else promised++;
    }
    return 0;
}

int ownpage(uint va)
{
    uint *slot = va < BASE || va >= TOP ? 0 : userslot(cur, (va - BASE) / PAGE, 0);
    if (!slot || !(*slot & SHARED)) return 0;
    uint old = *slot & ~4095u;
    void *frame = (void *)old;
    if (*shared(old / PAGE, 0)) {
        promised--;
        frame = page();
        promised++;
        if (!frame) return 0;
        memcpy(frame, (void *)old, PAGE);
        release((void *)old);
    }
    *slot = (uint)frame | (*slot & 4095u & ~SHARED) | 2;
    invalidate(va);
    return 1;
}

int valid(unsigned long a, unsigned long n, int wr)
{
    if (!n) return 1;
    if (!cur || !cur->pd || a < BASE || a >= TOP || n > TOP - a) return 0;
    for (uint i = (a-BASE)/PAGE; i <= (a+n-1-BASE)/PAGE; i++) {
        uint v = userpte(cur,i);
        if ((v & 5) != 5 || (wr && !(v & 2) && !ownpage(BASE + i * PAGE))) return 0;
    }
    return 1;
}


int ustr(unsigned long a, char *d, int cap)
{
	for (int i = 0; i < cap; i++) {
		if (!valid(a + i, 1, 0))
			return -1;
		d[i] = *(char *)(a + i);
		if (!d[i])
			return 0;
	}
	return -1;
}

static void unmap(struct proc *p, uint va)
{
    uint i = (va - BASE) / PAGE;
    uint *slot = userslot(p,i,0);
    if (!slot || !(*slot & 1)) panic("unmap missing page");
    uint old = *slot;
    *slot = 0;
    invalidate(va);
    release((void *)(old & ~4095u));

    if (i >= 1024) {
        uint *entry = &p->pd[(BASE >> 22) + i/1024];
        uint *table = (uint *)(*entry & ~4095u);
        for (uint j = 0; j < 1024; j++) if (table[j]) return;
        *entry = 0;
        invalidate(va);
        release(table);
    }
}


int grow(int delta)
{
	uint old = cur->brkend, top = TOP - 17 * PAGE;
	if (old < cur->brkbase || old > top)
		panic("invalid process break");
	if (delta < 0 ? 0u - (uint)delta > old - cur->brkbase : (uint)delta > top - old)
		return -1;
	uint end = old + (uint)delta;
	uint lo = (old + PAGE - 1) & ~(PAGE - 1);
	uint hi = (end + PAGE - 1) & ~(PAGE - 1);
	if (end > old) {
		uint va = lo;
		if (old < lo && !valid(old, 1, 1))
			return -1;
		for (; va < hi; va += PAGE) {
			if (map(cur, va, 1) < 0) {
				while (va > lo) {
					va -= PAGE;
					unmap(cur, va);
				}
				return -1;
			}
			invalidate(va);
		}

		if (old < lo)
			memset((void *)old, 0, (end < lo ? end : lo) - old);
	} else if (end < old) {
		for (uint va = hi; va < lo; va += PAGE)
			unmap(cur, va);
	}
	cur->brkend = end;
	return old;
}
