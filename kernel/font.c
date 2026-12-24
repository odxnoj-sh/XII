#include "k.h"
#include "../font/unicode.h"
extern uchar _binary_build_consolefont_start[];
extern uchar _binary_build_unicodefont_start[];
static void reg(ushort port, uchar i, uchar v)
{
	out(port, i);
	out(port + 1, v);
}

static volatile uchar *glyph(unsigned slot)
{
	return (volatile uchar *)0xa0000 + (slot >> 8) * 0x4000 + (slot & 255) * 32;
}

void fontload(void)
{
	reg(0x3c4, 0, 1);
	reg(0x3c4, 2, 4);
	reg(0x3c4, 3, 4);
	reg(0x3c4, 4, 7);
	reg(0x3c4, 0, 3);
	reg(0x3ce, 4, 2);
	reg(0x3ce, 5, 0);
	reg(0x3ce, 6, 4);
	for (int c = 32; c < 127; c++)
		for (int y = 0; y < 16; y++)
			glyph(c)[y] = _binary_build_consolefont_start[(c - 32) * 16 + y];
	const unsigned char *atlas = _binary_build_unicodefont_start;
	unsigned n = mxu_count(atlas), slot = 128;
	for (unsigned i = 0; i < n; i++) {
		const struct mxuglyph *g = mxu_entry(atlas, i);
		for (int cell = 0; cell < g->cells; cell++, slot++)
			for (int y = 0; y < 16; y++)
				glyph(slot)[y] = g->bits[y * 2 + cell];
	}
	for (int y = 0; y < 16; y++) {
		int edge = y == 0 || y == 15;
		glyph(slot)[y] = 0;
		glyph(slot + 1)[y] = edge ? 0xff : 0x81;
		glyph(slot + 2)[y] = edge ? 0xff : 0x80;
		glyph(slot + 3)[y] = edge ? 0xff : 0x01;
	}
	for (slot += 4; slot < 512; slot++)
		for (int y = 0; y < 16; y++)
			glyph(slot)[y] = 0;
	reg(0x3c4, 0, 1);
	reg(0x3c4, 2, 3);
	reg(0x3c4, 4, 3);
	reg(0x3c4, 0, 3);
	reg(0x3ce, 4, 0);
	reg(0x3ce, 5, 16);
	reg(0x3ce, 6, 14);
	in(0x3da);
	out(0x3c0, 15);
	out(0x3c0, 7);
	out(0x3c0, 0x20);
}
