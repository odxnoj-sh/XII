#ifndef XII_UNICODE_FONT_H
#define XII_UNICODE_FONT_H












struct mxuglyph {
	unsigned cp;
	unsigned char cells;
	unsigned char reserved[3];
	unsigned char bits[32];
} __attribute__((packed));

static inline unsigned mxu_count(const unsigned char *atlas)
{
	return (unsigned)atlas[0] | ((unsigned)atlas[1] << 8) |
	       ((unsigned)atlas[2] << 16) | ((unsigned)atlas[3] << 24);
}
static inline const struct mxuglyph *mxu_entry(const unsigned char *atlas, unsigned i)
{
	return (const struct mxuglyph *)(atlas + 4 + i * sizeof(struct mxuglyph));
}
static inline const struct mxuglyph *mx_unicode_find(const unsigned char *atlas, unsigned cp)
{
	unsigned lo = 0, hi = mxu_count(atlas);
	while (lo < hi) {
		unsigned i = (lo + hi) / 2;
		const struct mxuglyph *g = mxu_entry(atlas, i);
		if (g->cp == cp)
			return g;
		if (g->cp < cp)
			lo = i + 1;
		else
			hi = i;
	}
	return 0;
}


static inline const unsigned char *mx_cell(const unsigned char *more, unsigned cp)
{
	unsigned n = more[0] | more[1] << 8, lo = 0, hi = n;
	while (lo < hi) {
		unsigned i = (lo + hi) / 2, at = more[4 + i * 2] | more[5 + i * 2] << 8;
		if (at == cp)
			return more + 4 + n * 2 + i * 44;
		if (at < cp)
			lo = i + 1;
		else
			hi = i;
	}
	return 0;
}
static inline unsigned mxu_total_cells(const unsigned char *atlas)
{
	unsigned n = mxu_count(atlas), total = 0;
	for (unsigned i = 0; i < n; i++)
		total += mxu_entry(atlas, i)->cells;
	return total;
}
static inline int mxu_slot(const unsigned char *atlas, unsigned cp, int *cells)
{
	unsigned n = mxu_count(atlas), slot = 128;
	for (unsigned i = 0; i < n; i++) {
		const struct mxuglyph *g = mxu_entry(atlas, i);
		if (g->cp == cp) {
			*cells = g->cells;
			return (int)slot;
		}
		slot += g->cells;
	}
	return -1;
}


static inline int mx_cpwidth(unsigned cp)
{
	if ((cp >= 0x300 && cp <= 0x36f) || (cp >= 0x20d0 && cp <= 0x20ff) ||
	    (cp >= 0xfe20 && cp <= 0xfe2f))
		return 0;
	if ((cp >= 0x1100 && cp <= 0x115f) || cp == 0x2329 || cp == 0x232a ||
	    (cp >= 0x2e80 && cp <= 0x303e && !(cp >= 0x302a && cp <= 0x302f)) ||
	    (cp >= 0x3041 && cp <= 0x33ff) || (cp >= 0x3400 && cp <= 0x4dbf) ||
	    (cp >= 0x4e00 && cp <= 0x9fff) || (cp >= 0xa000 && cp <= 0xa4cf) ||
	    (cp >= 0xac00 && cp <= 0xd7a3) || (cp >= 0xf900 && cp <= 0xfaff) ||
	    (cp >= 0xfe10 && cp <= 0xfe19) || (cp >= 0xfe30 && cp <= 0xfe6f) ||
	    (cp >= 0xff00 && cp <= 0xff60) || (cp >= 0xffe0 && cp <= 0xffe6) ||
	    (cp >= 0x1f300 && cp <= 0x1f64f) || (cp >= 0x1f900 && cp <= 0x1f9ff) ||
	    (cp >= 0x20000 && cp <= 0x3fffd))
		return 2;
	return 1;
}








typedef struct {
	unsigned cp, min;
	int left;
} mxutf8;
#define MXU_PENDING 0
#define MXU_DONE 1
#define MXU_INVALID 2
#define MXU_REPROCESS 3
static inline void mxutf8_init(mxutf8 *u)
{
	u->cp = 0;
	u->min = 0;
	u->left = 0;
}
static inline int mxutf8_feed(mxutf8 *u, unsigned char c, unsigned *cp)
{
	if (!u->left) {
		if (c < 0x80) {
			*cp = c;
			return MXU_DONE;
		}
		if (c < 0xc2)
			return MXU_INVALID;
		u->left = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : 1;
		u->cp = c & (u->left == 3 ? 7 : u->left == 2 ? 0xf : 0x1f);
		u->min = u->left == 3 ? 0x10000 : u->left == 2 ? 0x800 : 0x80;
		return MXU_PENDING;
	}
	if ((c & 0xc0) != 0x80) {
		u->left = 0;
		return MXU_REPROCESS;
	}
	u->cp = (u->cp << 6) | (c & 0x3f);
	if (--u->left > 0)
		return MXU_PENDING;
	if (u->cp < u->min || u->cp > 0x10ffff || (u->cp >= 0xd800 && u->cp <= 0xdfff))
		return MXU_INVALID;
	*cp = u->cp;
	return MXU_DONE;
}
#endif
