#include "k.h"



static uchar initial[512] __attribute__((aligned(16)));
static int fx;

void fpinit(uint features)
{
	uint cr0, cr4;
	asm volatile ("mov %%cr0,%0":"=r"(cr0));
	cr0 = (cr0 & ~12u) | 0x22u;
	asm volatile ("mov %0,%%cr0"::"r"(cr0):"memory");
	fx = !!(features & (1u << 24));
	if (fx) {
		asm volatile ("mov %%cr4,%0":"=r"(cr4));
		cr4 = (cr4 & ~(1u << 18)) | (1u << 9);
		if (features & (1u << 25))
			cr4 |= 1u << 10;
		asm volatile ("mov %0,%%cr4"::"r"(cr4):"memory");

		initial[0] = 0x7f;
		initial[1] = 0x03;
		initial[24] = 0x80;
		initial[25] = 0x1f;
		asm volatile ("fxrstor %0"::"m"(initial):"memory");
	} else {
		asm volatile ("fninit; fldz; fldz; fldz; fldz; fldz; fldz; fldz; fldz; fninit; fnsave %0"
		    :"=m"(initial)::"memory");
	}
}

void fpsave(struct proc *p)
{
	if (fx)
		asm volatile ("fxsave %0":"=m"(p->fp)::"memory");
	else
		asm volatile ("fnsave %0; frstor %0":"=m"(p->fp)::"memory");
}

void fprestore(struct proc *p)
{
	if (fx)
		asm volatile ("fxrstor %0"::"m"(p->fp):"memory");
	else
		asm volatile ("fnclex; frstor %0"::"m"(p->fp):"memory");
}

void fpreset(struct proc *p)
{
	memcpy(p->fp, initial, sizeof(initial));
	fprestore(p);
}
