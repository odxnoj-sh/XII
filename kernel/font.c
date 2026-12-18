#include "k.h"
#include "../font/unicode.h"
extern uchar _binary_build_consolefont_start[];
extern uchar _binary_build_unicodefont_start[];
static void reg(ushort port, uchar i, uchar v)
{
	out(port, i);
	out(port + 1, v);
}

void fontload(void)
{
	reg(0x3c4, 0, 1);
	reg(0x3c4, 2, 4);
	reg(0x3c4, 4, 7);
	reg(0x3c4, 0, 3);
	reg(0x3ce, 4, 2);
	reg(0x3ce, 5, 0);
	reg(0x3ce, 6, 4);
	volatile uchar *v = (void *)0xa0000;
	for (int c = 32; c < 127; c++)
		for (int y = 0; y < 16; y++)
			v[32 * c + y] = _binary_build_consolefont_start[(c - 32) * 16 + y];
	/* Unicode atlas glyphs in slots from 128, one 8x16 half per cell
	 * (sequential allocation shared with hw.c via mxu_slot), then a
	 * blank slot and hollow-box notdef slots (half, left, right).
	 * Remaining high slots are cleared so no stale BIOS glyph can be
	 * selected for a byte that is not a complete code point. */
	{
		const unsigned char *atlas = _binary_build_unicodefont_start;
		unsigned n = mxu_count(atlas);
		for (unsigned i = 0; i < n; i++) {
			const struct mxuglyph *g = mxu_entry(atlas, i);
			int cells;
			int slot = mxu_slot(atlas, g->cp, &cells);
			for (int cell = 0; cell < cells; cell++)
				for (int y = 0; y < 16; y++)
					v[32 * (slot + cell) + y] = g->bits[y * 2 + cell];
		}
		unsigned blank = 128 + mxu_total_cells(atlas);
		unsigned half = blank + 1, left = blank + 2, right = blank + 3;
		for (int y = 0; y < 16; y++) {
			v[32 * blank + y] = 0;
			v[32 * half + y] = y == 0 || y == 15 ? 0xff : 0x81;
			v[32 * left + y] = y == 0 || y == 15 ? 0xff : 0x80;
			v[32 * right + y] = y == 0 || y == 15 ? 0xff : 0x01;
		}
		for (unsigned slot = right + 1; slot < 256; slot++)
			for (int y = 0; y < 16; y++)
				v[32 * slot + y] = 0;
	}
	reg(0x3c4, 0, 1);
	reg(0x3c4, 2, 3);
	reg(0x3c4, 4, 3);
	reg(0x3c4, 0, 3);
	reg(0x3ce, 4, 0);
	reg(0x3ce, 5, 16);
	reg(0x3ce, 6, 14);
}
