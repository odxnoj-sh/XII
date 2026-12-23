#include "k.h"
#include "kernel/pci.h"

struct pcidev pcidevs[PCI_MAX];
uint pcicount, pciomitted;

static uint config(const struct pcidev *d, uint off)
{
	return 0x80000000u | d->bus << 16 | d->slot << 11 | d->fn << 8 | (off & 252);
}

uint pciread(const struct pcidev *d, uint off)
{
	uint v;
	asm volatile ("outl %0,%w1"::"a"(config(d, off)), "d"(0xcf8));
	asm volatile ("inl %w1,%0":"=a"(v):"d"(0xcfc));
	return v;
}

void pciwrite(const struct pcidev *d, uint off, uint v)
{
	asm volatile ("outl %0,%w1"::"a"(config(d, off)), "d"(0xcf8));
	asm volatile ("outl %0,%w1"::"a"(v), "d"(0xcfc));
}

void pcicommand(const struct pcidev *d, uint bits)
{
	pciwrite(d, 4, (pciread(d, 4) & 0xffff) | bits);
}

const struct pcidev *pcifind(uint class, const struct pcidev *after)
{
	for (const struct pcidev *d = after ? after + 1 : pcidevs; d < pcidevs + pcicount; d++)
		if (d->class == class)
			return d;
	return 0;
}

void pciscan(void)
{
	uint last = 0;
	pcicount = pciomitted = 0;
	for (uint bus = 0; bus <= last; bus++)
		for (uint slot = 0; slot < 32; slot++)
			for (uint fn = 0, functions = 1; fn < functions; fn++) {
				struct pcidev d = { bus, slot, fn, 0, 0, 0 };
				uint id = pciread(&d, 0);
				if ((id & 0xffff) == 0xffff || !id)
					continue;
				uint header = pciread(&d, 12) >> 16;
				if (!fn && (header & 0x80))
					functions = 8;
				d.vendor = id & 0xffff;
				d.device = id >> 16;
				d.class = pciread(&d, 8) >> 8;
				if ((header & 0x7f) == 1) {
					uint sub = pciread(&d, 24) >> 16 & 255;
					if (sub > last)
						last = sub;
				}
				if (pcicount < PCI_MAX)
					pcidevs[pcicount++] = d;
				else
					pciomitted++;
			}
}

static char *digits(char *s, uint v, int n)
{
	for (int i = n - 1; i >= 0; i--, v >>= 4)
		s[i] = "0123456789abcdef"[v & 15];
	return s + n;
}

void pciline(const struct pcidev *d, char *s)
{
	s = digits(s, d->bus, 2); *s++ = ':';
	s = digits(s, d->slot, 2); *s++ = '.';
	s = digits(s, d->fn, 1); *s++ = ' ';
	s = digits(s, d->vendor, 4); *s++ = ':';
	s = digits(s, d->device, 4); *s++ = ' ';
	s = digits(s, d->class, 6); *s++ = '\n';
	*s = 0;
}
