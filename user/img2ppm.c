#include "u.h"

static int memeq(const void *a, const void *b, int n)
{
	const char *x = a, *y = b;
	for (int i = 0; i < n; i++) if (x[i] != y[i]) return 0;
	return 1;
}
unsigned char *webp_decode(unsigned char *, int, int *, int *);
unsigned char *svg_decode(unsigned char *, int, int *, int *);
static uchar backdrop[3] = {255, 255, 255};
static void blend(uchar *o, uint r, uint g, uint b, uint a)
{
	o[0] = (r * a + backdrop[0] * (255 - a)) / 255;
	o[1] = (g * a + backdrop[1] * (255 - a)) / 255;
	o[2] = (b * a + backdrop[2] * (255 - a)) / 255;
}
static int oversize(int w, int h) { return w < 1 || h < 1 || w > (1 << 28) / h; }
struct bits { uchar *in; int len, pos; uint buf; int cnt; };
static int getbit(struct bits *b)
{
	if (!b->cnt) {
		if (b->pos >= b->len) return -1;
		b->buf = b->in[b->pos++]; b->cnt = 8;
	}
	int v = b->buf & 1; b->buf >>= 1; b->cnt--;
	return v;
}
static int getbits(struct bits *b, int n)
{
	int v = 0;
	for (int i = 0; i < n; i++) {
		int x = getbit(b);
		if (x < 0) return -1;
		v |= x << i;
	}
	return v;
}
struct huff { ushort count[16]; ushort symbol[288]; };
static int hconstruct(struct huff *h, const uchar *lengths, int n)
{
	for (int i = 0; i < 16; i++) h->count[i] = 0;
	for (int i = 0; i < n; i++) h->count[lengths[i]]++;
	h->count[0] = 0;
	ushort offs[16];
	offs[0] = 0;
	for (int i = 1; i < 16; i++) offs[i] = offs[i-1] + h->count[i-1];
	for (int i = 0; i < n; i++) if (lengths[i]) h->symbol[offs[lengths[i]]++] = i;
	return 0;
}
static int hdecode(struct bits *b, struct huff *h)
{
	int code = 0, first = 0, index = 0;
	for (int len = 1; len <= 15; len++) {
		int bit = getbit(b);
		if (bit < 0) return -1;
		code |= bit;
		int count = h->count[len];
		if (code - first < count) return h->symbol[index + (code - first)];
		index += count;
		first = (first + count) << 1;
		code <<= 1;
	}
	return -1;
}
static const ushort lbase[29] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
static const uchar lextra[29] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
static const ushort dbase[30] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
static const uchar dextra[30] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
static int inflate_codes(struct bits *b, struct huff *lc, struct huff *dc, uchar *out, int cap, int *outn)
{
	for (;;) {
		int sym = hdecode(b, lc);
		if (sym < 0) return -1;
		if (sym < 256) {
			if (*outn >= cap) return -1;
			out[(*outn)++] = (uchar)sym;
		} else if (sym == 256) return 0;
		else {
			sym -= 257;
			if (sym >= 29) return -1;
			int len = lbase[sym] + getbits(b, lextra[sym]);
			int ds = hdecode(b, dc);
			if (ds < 0 || ds >= 30) return -1;
			int dist = dbase[ds] + getbits(b, dextra[ds]);
			if (dist <= 0 || dist > *outn || *outn + len > cap) return -1;
			for (int k = 0; k < len; k++) { out[*outn] = out[*outn - dist]; (*outn)++; }
		}
	}
}
static int fixedtrees(struct huff *lc, struct huff *dc)
{
	uchar ll[288];
	for (int i = 0; i < 144; i++) ll[i] = 8;
	for (int i = 144; i < 256; i++) ll[i] = 9;
	for (int i = 256; i < 280; i++) ll[i] = 7;
	for (int i = 280; i < 288; i++) ll[i] = 8;
	hconstruct(lc, ll, 288);
	uchar dl[30];
	for (int i = 0; i < 30; i++) dl[i] = 5;
	hconstruct(dc, dl, 30);
	return 0;
}
static int dynamictrees(struct bits *b, struct huff *lc, struct huff *dc)
{
	static const uchar order[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
	int nlen = getbits(b, 5), ndist = getbits(b, 5), ncode = getbits(b, 4);
	if (nlen < 0 || ndist < 0 || ncode < 0) return -1;
	nlen += 257; ndist += 1; ncode += 4;
	if (nlen > 286 || ndist > 30) return -1;
	uchar lengths[320];
	for (int i = 0; i < 19; i++) lengths[order[i]] = 0;
	for (int i = 0; i < ncode; i++) {
		int v = getbits(b, 3);
		if (v < 0) return -1;
		lengths[order[i]] = (uchar)v;
	}
	struct huff lencode;
	hconstruct(&lencode, lengths, 19);
	int index = 0;
	while (index < nlen + ndist) {
		int sym = hdecode(b, &lencode);
		if (sym < 0) return -1;
		if (sym < 16) lengths[index++] = (uchar)sym;
		else {
			int rep = 0, val = 0;
			if (sym == 16) {
				if (index == 0) return -1;
				val = lengths[index - 1];
				rep = 3 + getbits(b, 2);
			} else if (sym == 17) rep = 3 + getbits(b, 3);
			else rep = 11 + getbits(b, 7);
			if (rep < 0 || index + rep > nlen + ndist) return -1;
			while (rep--) lengths[index++] = (uchar)val;
		}
	}
	if (lengths[256] == 0) return -1;
	hconstruct(lc, lengths, nlen);
	hconstruct(dc, lengths + nlen, ndist);
	return 0;
}
static int inflate(uchar *in, int inlen, uchar *out, int outcap, int *outn)
{
	if (inlen < 2) return -1;
	if ((in[0] & 15) != 8 || ((in[0] << 8) + in[1]) % 31) return -1;
	if (in[1] & 32) return -1;
	struct bits b = { in, inlen, 2, 0, 0 };
	int last = 0;
	while (!last) {
		last = getbit(&b);
		int type = getbits(&b, 2);
		if (last < 0 || type < 0) return -1;
		struct huff lc, dc;
		if (type == 0) {
			b.cnt = 0;
			if (b.pos + 4 > b.len) return -1;
			int n = b.in[b.pos] | (b.in[b.pos+1] << 8);
			int nn = b.in[b.pos+2] | (b.in[b.pos+3] << 8);
			b.pos += 4;
			if ((n ^ 0xffff) != nn || b.pos + n > b.len || *outn + n > outcap) return -1;
			copybytes(out + *outn, b.in + b.pos, n);
			b.pos += n; *outn += n;
		} else if (type == 1) {
			fixedtrees(&lc, &dc);
			if (inflate_codes(&b, &lc, &dc, out, outcap, outn) < 0) return -1;
		} else if (type == 2) {
			if (dynamictrees(&b, &lc, &dc) < 0) return -1;
			if (inflate_codes(&b, &lc, &dc, out, outcap, outn) < 0) return -1;
		} else return -1;
	}
	if (b.pos + 4 > b.len) return -1;
	uint want = ((uint)in[b.pos] << 24) | ((uint)in[b.pos+1] << 16) | ((uint)in[b.pos+2] << 8) | in[b.pos+3];
	uint a = 1, s = 0;
	for (int i = 0; i < *outn; i++) { a = (a + out[i]) % 65521; s = (s + a) % 65521; }
	if (((s << 16) | a) != want) return -1;
	return 0;
}

static uint be32(const uchar *p)
{
	return ((uint)p[0] << 24) | ((uint)p[1] << 16) | ((uint)p[2] << 8) | p[3];
}
static uint pngsample(const uchar *row, int idx, int depth)
{
	if (depth == 8) return row[idx];
	if (depth == 16) return ((uint)row[idx*2] << 8) | row[idx*2+1];
	int bit = idx * depth;
	int shift = 8 - depth - (bit & 7);
	return (row[bit >> 3] >> shift) & ((1u << depth) - 1u);
}
static int paeth(int a, int b, int c)
{
	int p = a + b - c;
	int pa = p > a ? p - a : a - p;
	int pb = p > b ? p - b : b - p;
	int pc = p > c ? p - c : c - p;
	if (pa <= pb && pa <= pc) return a;
	return pb <= pc ? b : c;
}
static int unfilter(uchar *raw, int rows, int stride, int bpp)
{
	for (int y = 0; y < rows; y++) {
		uchar *row = raw + y * (stride + 1);
		int filter = row[0];
		uchar *cur = row + 1;
		uchar *prev = y ? raw + (y - 1) * (stride + 1) + 1 : 0;
		for (int x = 0; x < stride; x++) {
			int a = x >= bpp ? cur[x - bpp] : 0;
			int b = prev ? prev[x] : 0;
			int c = (prev && x >= bpp) ? prev[x - bpp] : 0;
			int v = cur[x];
			if (filter == 1) v += a;
			else if (filter == 2) v += b;
			else if (filter == 3) v += (a + b) / 2;
			else if (filter == 4) v += paeth(a, b, c);
			else if (filter != 0) return -1;
			cur[x] = (uchar)v;
		}
	}
	return 0;
}
static int png_decode(uchar *d, int n, uchar **out, int *ow, int *oh)
{
	static const uchar sig[8] = {137,80,78,71,13,10,26,10};
	if (n < 8 || !memeq(d, sig, 8)) return -1;
	int pos = 8, pw = 0, ph = 0, depth = 0, ctype = 0, inter = 0;
	uchar pal[256][3], clear[256];
	int npal = 0, key[3] = {-1, -1, -1};
	for (int i = 0; i < 256; i++) clear[i] = 255;
	uchar *idat = 0;
	int idatn = 0, idatcap = 0, rc = -1;
	while (pos + 12 <= n) {
		uint clen = be32(d + pos);
		const uchar *type = d + pos + 4, *data = d + pos + 8;
		if (clen > 0x7fffffffu || pos + 12 + (int)clen > n) goto done;
		if (memeq(type, "IHDR", 4)) {
			if (clen != 13) goto done;
			pw = be32(data); ph = be32(data + 4);
			depth = data[8]; ctype = data[9];
			if (data[10] || data[11] || data[12] > 1) goto done;
			inter = data[12];
		} else if (memeq(type, "PLTE", 4)) {
			if (clen % 3 || clen / 3 > 256) goto done;
			npal = clen / 3;
			for (int i = 0; i < npal; i++) for (int j = 0; j < 3; j++) pal[i][j] = data[i*3 + j];
		} else if (memeq(type, "tRNS", 4)) {
			if (ctype == 3) copybytes(clear, data, clamp(clen, 0, 256));
			else for (int i = 0; i < 3 && i * 2 + 2 <= (int)clen; i++) key[i] = data[i*2] << 8 | data[i*2 + 1];
		} else if (memeq(type, "IDAT", 4)) {
			if (idatn + (int)clen > idatcap) {
				int cap = idatcap ? idatcap * 2 : 65536;
				while (cap < idatn + (int)clen) cap *= 2;
				uchar *q = realloc(idat, cap);
				if (!q) goto done;
				idat = q; idatcap = cap;
			}
			copybytes(idat + idatn, data, clen); idatn += clen;
		} else if (memeq(type, "IEND", 4)) break;
		pos += 12 + clen;
	}
	if (oversize(pw, ph) || !idatn) goto done;
	int channels, ok = 0;
	if (ctype == 0) channels = 1;
	else if (ctype == 2) channels = 3;
	else if (ctype == 3) channels = 1;
	else if (ctype == 4) channels = 2;
	else if (ctype == 6) channels = 4;
	else goto done;
	if (ctype == 0 && (depth == 1 || depth == 2 || depth == 4 || depth == 8 || depth == 16)) ok = 1;
	if ((ctype == 2 || ctype == 4 || ctype == 6) && (depth == 8 || depth == 16)) ok = 1;
	if (ctype == 3 && (depth == 1 || depth == 2 || depth == 4 || depth == 8) && npal) ok = 1;
	if (!ok) goto done;
	static const int pass[8][4] = {{0,0,1,1},{0,0,8,8},{4,0,8,8},{0,4,4,8},{2,0,4,4},{0,2,2,4},{1,0,2,2},{0,1,1,2}};
	int npass = inter ? 7 : 1;
	int passoff[7], passw[7], passh[7], passstride[7];
	int total = 0;
	for (int p = 0; p < npass; p++) {
		const int *pp = pass[inter ? p + 1 : 0];
		int x0 = pp[0], y0 = pp[1], dx = pp[2], dy = pp[3];
		passw[p] = (pw - x0 + dx - 1) / dx;
		passh[p] = (ph - y0 + dy - 1) / dy;
		passstride[p] = (passw[p] * channels * depth + 7) / 8;
		passoff[p] = total;
		if (passw[p] > 0 && passh[p] > 0) total += passh[p] * (passstride[p] + 1);
	}
	uchar *raw = malloc(total);
	uchar *rgb = malloc(pw * ph * 3);
	if (!raw || !rgb) { free(raw); free(rgb); goto done; }
	int rawout = 0;
	if (inflate(idat, idatn, raw, total, &rawout) < 0 || rawout != total) { free(raw); free(rgb); goto done; }
	for (int p = 0; p < npass; p++) {
		if (passw[p] <= 0 || passh[p] <= 0) continue;
		const int *pp = pass[inter ? p + 1 : 0];
		int stride = passstride[p];
		uchar *pr = raw + passoff[p];
		if (unfilter(pr, passh[p], stride, (channels * depth + 7) / 8) < 0) { free(raw); free(rgb); goto done; }
		for (int yy = 0; yy < passh[p]; yy++) {
			const uchar *row = pr + yy * (stride + 1) + 1;
			for (int xx = 0; xx < passw[p]; xx++) {
				int idx = xx * channels;
				uint r = 0, g = 0, bl = 0, a = 255;
				if (ctype == 0) {
					r = g = bl = pngsample(row, idx, depth);
					if ((int)r == key[0]) a = 0;
					if (depth < 8) { int max = (1 << depth) - 1; r = g = bl = r * 255 / max; }
					else if (depth == 16) { r = g = bl = r >> 8; }
				} else if (ctype == 2) {
					r = pngsample(row, idx, depth); g = pngsample(row, idx+1, depth); bl = pngsample(row, idx+2, depth);
					if ((int)r == key[0] && (int)g == key[1] && (int)bl == key[2]) a = 0;
					if (depth == 16) { r >>= 8; g >>= 8; bl >>= 8; }
				} else if (ctype == 3) {
					int pi = pngsample(row, idx, depth);
					if (pi >= npal) pi = 0;
					r = pal[pi][0]; g = pal[pi][1]; bl = pal[pi][2]; a = clear[pi];
				} else if (ctype == 4) {
					r = g = bl = pngsample(row, idx, depth);
					a = pngsample(row, idx+1, depth);
					if (depth == 16) { r = g = bl = r >> 8; a >>= 8; }
				} else {
					r = pngsample(row, idx, depth); g = pngsample(row, idx+1, depth); bl = pngsample(row, idx+2, depth);
					a = pngsample(row, idx+3, depth);
					if (depth == 16) { r >>= 8; g >>= 8; bl >>= 8; a >>= 8; }
				}
				int px = pp[0] + xx * pp[2], py = pp[1] + yy * pp[3];
				uchar *o = rgb + (py * pw + px) * 3;
				blend(o, r, g, bl, a);
			}
		}
	}
	free(raw);
	*out = rgb; *ow = pw; *oh = ph; rc = 0;
done:
	free(idat);
	return rc;
}

static int gif_frame(uchar *d, int n, int p, const uchar *pal, int npal, int clear, uchar *px, int w, int h)
{
	static ushort prefix[4096];
	static uchar suffix[4096], stack[4097];
	static const uchar begin[4] = {0,4,2,1}, step[4] = {8,8,4,2};
	if (p + 10 > n) return -1;
	int left = d[p] | d[p+1] << 8, top = d[p+2] | d[p+3] << 8, iw = d[p+4] | d[p+5] << 8, ih = d[p+6] | d[p+7] << 8, flags = d[p+8];
	p += 9;
	if (flags & 128) { pal = d + p; npal = 2 << (flags & 7); p += 3 * npal; }
	if (p >= n || !npal || oversize(iw, ih) || d[p] < 1 || d[p] > 8) return -1;
	int min = d[p++], m = 0, in = 0;
	uchar *s = d + p;
	while (p < n && d[p]) {
		int k = d[p++];
		if (k > n - p) k = n - p;
		copybytes(s + m, d + p, k);
		m += k; p += k;
	}
	int first = 0, size = min + 1, end = (1 << min) + 1, next = end + 1, prev = -1, pass = 0, x = 0, y = 0, done = 0;
	uint acc = 0;
	for (int bits = 0; done < iw * ih; ) {
		while (bits < size && in < m) { acc |= (uint)s[in++] << bits; bits += 8; }
		if (bits < size) return -1;
		int code = acc & ((1 << size) - 1), sp = 0;
		acc >>= size; bits -= size;
		if (code == end - 1) { size = min + 1; next = end + 1; prev = -1; continue; }
		if (code == end || code > next || (prev < 0 && code > end)) return -1;
		int c = code;
		if (code == next) { stack[sp++] = first; c = prev; }
		while (c > end) { stack[sp++] = suffix[c]; c = prefix[c]; }
		first = stack[sp++] = c;
		if (prev >= 0 && next < 4096) {
			prefix[next] = prev; suffix[next++] = first;
			if (next == 1 << size && size < 12) size++;
		}
		prev = code;
		for (; sp && done < iw * ih; done++) {
			int v = stack[--sp];
			if (v != clear && v < npal && left + x < w && top + y < h)
				copybytes(px + ((top + y) * w + left + x) * 3, pal + v * 3, 3);
			if (++x < iw) continue;
			x = 0;
			if (!(flags & 64)) { y++; continue; }
			y += step[pass];
			while (y >= ih && pass < 3) y = begin[++pass];
		}
	}
	return 0;
}
static int gif_decode(uchar *d, int n, uchar **out, int *ow, int *oh)
{
	if (n < 13) return -1;
	int w = d[6] | d[7] << 8, h = d[8] | d[9] << 8, p = 13, clear = -1, npal = 0;
	if (d[10] & 128) { npal = 2 << (d[10] & 7); p += 3 * npal; }
	if (oversize(w, h)) return -1;
	while (p < n && d[p] == 0x21) {
		if (p + 7 < n && d[p+1] == 0xf9 && (d[p+3] & 1)) clear = d[p+6];
		for (p += 2; p < n && d[p]; ) p += d[p] + 1;
		p++;
	}
	if (p >= n || d[p] != 0x2c) return -1;
	uchar *px = malloc(w * h * 3);
	if (!px) return -1;
	for (int i = 0; i < w * h; i++) copybytes(px + i * 3, backdrop, 3);
	if (gif_frame(d, n, p + 1, d + 13, npal, clear, px, w, h) < 0) { free(px); return -1; }
	*out = px; *ow = w; *oh = h;
	return 0;
}
#define JMAXC 3
struct jhuff { ushort count[17]; ushort symbol[256]; };
struct jcomp { int id,h,v,tq,td,ta,pred,across,down; short *coef; };
struct jpeg {
	int width,height,maxh,maxv,ncomp,restart,adobe,transform,nscan;
	int first,last,high,low,skip;
	ushort qt[4][64];
	struct jhuff dc[4],ac[4];
	struct jcomp comp[JMAXC];
	struct jcomp *scan[JMAXC];
};
struct jbits { uchar *d; int n,pos,cnt,error; uint buf; };
static const uchar zigzag[64] = {
	0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,
	12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,
	35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,
	58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63};
static const float idctcos[8][8] = {
	{0.70710678f,0.70710678f,0.70710678f,0.70710678f,0.70710678f,0.70710678f,0.70710678f,0.70710678f},
	{0.98078528f,0.83146961f,0.55557023f,0.19509032f,-0.19509032f,-0.55557023f,-0.83146961f,-0.98078528f},
	{0.92387953f,0.38268343f,-0.38268343f,-0.92387953f,-0.92387953f,-0.38268343f,0.38268343f,0.92387953f},
	{0.83146961f,-0.19509032f,-0.98078528f,-0.55557023f,0.55557023f,0.98078528f,0.19509032f,-0.83146961f},
	{0.70710678f,-0.70710678f,-0.70710678f,0.70710678f,0.70710678f,-0.70710678f,-0.70710678f,0.70710678f},
	{0.55557023f,-0.98078528f,0.19509032f,0.83146961f,-0.83146961f,-0.19509032f,0.98078528f,-0.55557023f},
	{0.38268343f,-0.92387953f,0.92387953f,-0.38268343f,-0.38268343f,0.92387953f,-0.92387953f,0.38268343f},
	{0.19509032f,-0.55557023f,0.83146961f,-0.98078528f,0.98078528f,-0.83146961f,0.55557023f,-0.19509032f},
};
static int jbyte(struct jbits *b)
{
	while (b->pos < b->n) {
		int c = b->d[b->pos++];
		if (c != 0xff) return c;
		if (b->pos < b->n && b->d[b->pos] == 0) { b->pos++; return 0xff; }
		b->pos--;
		return -1;
	}
	return -1;
}
static int jbit(struct jbits *b)
{
	if (b->cnt <= 0) {
		int c = jbyte(b);
		if (c < 0) { b->error = 1; return 0; }
		b->buf = c; b->cnt = 8;
	}
	int v = (b->buf >> (b->cnt - 1)) & 1;
	b->cnt--;
	return v;
}
static int jbuild(struct jhuff *h, const uchar *counts, const uchar *syms)
{
	int index = 0, offs[17];
	h->count[0] = 0;
	for (int l = 1; l <= 16; l++) h->count[l] = counts[l-1];
	offs[0] = 0;
	for (int l = 1; l <= 16; l++) offs[l] = offs[l-1] + h->count[l-1];
	for (int l = 1; l <= 16; l++) for (int i = 0; i < h->count[l]; i++) h->symbol[offs[l]++] = syms[index++];
	return 0;
}
static int jhdecode(struct jbits *b, struct jhuff *h)
{
	int code = 0, first = 0, index = 0;
	if (b->error) return -1;
	for (int l = 1; l <= 16; l++) {
		code = (code << 1) | jbit(b);
		int count = h->count[l];
		if (code - first < count) return h->symbol[index + code - first];
		index += count; first = (first + count) << 1;
	}
	return -1;
}
static int jbits(struct jbits *b, int n)
{
	int v = 0;
	while (n--) v = (v << 1) | jbit(b);
	return v;
}
static int jextend(struct jbits *b, int s)
{
	int v = jbits(b, s);
	return s && v < (1 << (s - 1)) ? v - (1 << s) + 1 : v;
}
static void idct(short *blk, const ushort *qt)
{
	int in[64];
	float tmp[8][8];
	for (int k = 0; k < 64; k++) in[zigzag[k]] = blk[zigzag[k]] * qt[k];
	for (int v = 0; v < 8; v++)
		for (int x = 0; x < 8; x++) {
			float s = 0;
			for (int u = 0; u < 8; u++) s += idctcos[u][x] * in[v*8 + u];
			tmp[v][x] = s;
		}
	for (int y = 0; y < 8; y++)
		for (int x = 0; x < 8; x++) {
			float s = 0;
			for (int v = 0; v < 8; v++) s += idctcos[v][y] * tmp[v][x];
			blk[y*8 + x] = clamp((int)(s * 0.25f + 128.5f), 0, 255);
		}
}
static void jrefine(struct jbits *b, short *p, int bit)
{
	if (jbit(b) && !(*p & bit)) *p += *p > 0 ? bit : -bit;
}
static int jblock(struct jbits *b, struct jpeg *j, struct jcomp *c, short *blk)
{
	int k = j->first, bit = 1 << j->low;
	if (!k) {
		if (j->high) { if (jbit(b)) blk[0] |= bit; }
		else {
			int t = jhdecode(b, &j->dc[c->td]);
			if (t < 0 || t > 16) return -1;
			c->pred += jextend(b, t);
			blk[0] = c->pred * bit;
		}
		k = 1;
	}
	while (!j->skip && k <= j->last) {
		int rs = jhdecode(b, &j->ac[c->ta]);
		if (rs < 0) return -1;
		int r = rs >> 4, s = rs & 15, value = 0;
		if (!s && r < 15) { j->skip = (1 << r) + jbits(b, r); break; }
		if (s) value = jextend(b, s) * bit;
		for (; k <= j->last; k++) {
			short *p = blk + zigzag[k];
			if (*p) { if (j->high) jrefine(b, p, bit); }
			else if (!r--) { *p = value; break; }
		}
		k++;
	}
	if (j->skip) {
		for (; j->high && k <= j->last; k++) if (blk[zigzag[k]]) jrefine(b, blk + zigzag[k], bit);
		j->skip--;
	}
	return b->error ? -1 : 0;
}
static int jscan(struct jpeg *j, uchar *data, int n)
{
	struct jbits b = { data, n, 0, 0, 0, 0 };
	struct jcomp *c = j->scan[0];
	int alone = j->nscan == 1, mcu = 0;
	int mx = alone ? (j->width * c->h + 8 * j->maxh - 1) / (8 * j->maxh) : c->across / c->h;
	int my = alone ? (j->height * c->v + 8 * j->maxv - 1) / (8 * j->maxv) : c->down / c->v;
	j->skip = 0;
	for (int i = 0; i < j->ncomp; i++) j->comp[i].pred = 0;
	for (int yy = 0; yy < my; yy++)
		for (int xx = 0; xx < mx; xx++, mcu++) {
			if (j->restart && mcu && mcu % j->restart == 0) {
				b.cnt = 0; b.error = 0; j->skip = 0;
				while (b.pos + 1 < b.n && b.d[b.pos] == 0xff && b.d[b.pos+1] == 0xff) b.pos++;
				if (b.pos + 1 < b.n && b.d[b.pos] == 0xff) b.pos += 2;
				for (int i = 0; i < j->ncomp; i++) j->comp[i].pred = 0;
			}
			for (int i = 0; i < j->nscan; i++) {
				c = j->scan[i];
				int h = alone ? 1 : c->h, v = alone ? 1 : c->v;
				for (int k = 0; k < h * v; k++)
					if (jblock(&b, j, c, c->coef + ((yy * v + k / h) * c->across + xx * h + k % h) * 64) < 0) return -1;
			}
		}
	return 0;
}
static int jsample(struct jpeg *j, struct jcomp *c, int x, int y)
{
	x = x * c->h / j->maxh; y = y * c->v / j->maxv;
	return c->coef[((y >> 3) * c->across + (x >> 3)) * 64 + (y & 7) * 8 + (x & 7)];
}
static uchar *jcolor(struct jpeg *j)
{
	uchar *rgb = malloc(j->width * j->height * 3), *o = rgb;
	if (!rgb) return 0;
	for (int i = 0; i < j->ncomp; i++) {
		struct jcomp *c = &j->comp[i];
		for (int k = 0; k < c->across * c->down; k++) idct(c->coef + k * 64, j->qt[c->tq]);
	}
	for (int y = 0; y < j->height; y++)
		for (int x = 0; x < j->width; x++, o += 3) {
			int v[3];
			for (int i = 0; i < 3; i++) v[i] = i < j->ncomp ? jsample(j, &j->comp[i], x, y) : v[0];
			if (j->ncomp == 3 && !(j->adobe && !j->transform)) {
				int Y = v[0], cb = v[1] - 128, cr = v[2] - 128;
				v[0] = Y + ((91881 * cr) >> 16);
				v[1] = Y - ((22554 * cb + 46802 * cr) >> 16);
				v[2] = Y + ((116130 * cb) >> 16);
			}
			for (int i = 0; i < 3; i++) o[i] = clamp(v[i], 0, 255);
		}
	return rgb;
}
static int jpeg_decode(uchar *d, int n, uchar **out, int *ow, int *oh)
{
	struct jpeg j;
	uchar *raw = (uchar *)&j;
	for (int i = 0; i < (int)sizeof(j); i++) raw[i] = 0;
	int pos = 2, rc = -1;
	while (pos + 1 < n) {
		if (d[pos] != 0xff) { pos++; continue; }
		int m = d[pos+1]; pos += 2;
		while (m == 0xff && pos < n) m = d[pos++];
		if (!m || m == 0xd8 || m == 0xd9 || (m >= 0xd0 && m <= 0xd7)) continue;
		if (pos + 2 > n) break;
		int seglen = (d[pos] << 8) | d[pos+1];
		if (seglen < 2 || pos + seglen > n) break;
		const uchar *seg = d + pos + 2;
		int slen = seglen - 2;
		if (m == 0xdb) {
			for (int at = 0; at < slen;) {
				int pq = seg[at] >> 4, tq = seg[at] & 15;
				at++;
				if (tq > 3) goto done;
				for (int k = 0; k < 64; k++) {
					if (pq) {
						if (at + 1 >= slen) goto done;
						j.qt[tq][k] = (seg[at] << 8) | seg[at+1]; at += 2;
					} else {
						if (at >= slen) goto done;
						j.qt[tq][k] = seg[at++];
					}
				}
			}
		} else if (m == 0xc4) {
			for (int at = 0; at < slen;) {
				int tc = seg[at] >> 4, th = seg[at] & 15;
				at++;
				if (tc > 1 || th > 3 || at + 16 > slen) goto done;
				uchar counts[16];
				int total = 0;
				for (int k = 0; k < 16; k++) { counts[k] = seg[at+k]; total += counts[k]; }
				at += 16;
				if (total > 256 || at + total > slen) goto done;
				if (tc == 0) jbuild(&j.dc[th], counts, seg + at);
				else jbuild(&j.ac[th], counts, seg + at);
				at += total;
			}
		} else if (m >= 0xc0 && m <= 0xc2) {
			if (slen < 6 || seg[0] != 8 || j.ncomp) goto done;
			j.height = (seg[1] << 8) | seg[2];
			j.width = (seg[3] << 8) | seg[4];
			j.ncomp = seg[5];
			if ((j.ncomp != 1 && j.ncomp != 3) || slen < 6 + 3 * j.ncomp || oversize(j.width, j.height)) goto done;
			j.maxh = j.maxv = 1;
			for (int i = 0; i < j.ncomp; i++) {
				struct jcomp *c = &j.comp[i];
				c->id = seg[6+3*i];
				c->h = seg[7+3*i] >> 4; c->v = seg[7+3*i] & 15; c->tq = seg[8+3*i];
				c->td = c->ta = c->pred = 0;
				if (c->h < 1 || c->h > 4 || c->v < 1 || c->v > 4 || c->tq > 3) goto done;
				if (c->h > j.maxh) j.maxh = c->h;
				if (c->v > j.maxv) j.maxv = c->v;
			}
			for (int i = 0; i < j.ncomp; i++) {
				struct jcomp *c = &j.comp[i];
				c->across = (j.width + 8 * j.maxh - 1) / (8 * j.maxh) * c->h;
				c->down = (j.height + 8 * j.maxv - 1) / (8 * j.maxv) * c->v;
				if (!(c->coef = calloc(c->across * c->down, 64 * sizeof(short)))) goto done;
			}
		}
		else if (m == 0xdd) { if (slen < 2) goto done; j.restart = (seg[0] << 8) | seg[1]; }
		else if (m == 0xee) { if (slen >= 12 && memeq(seg, "Adobe", 5)) { j.adobe = 1; j.transform = seg[11]; } }
		else if (m == 0xda) {
			int ns = seg[0];
			if (ns < 1 || ns > j.ncomp || slen < 4 + 2 * ns) goto done;
			j.nscan = ns;
			for (int i = 0; i < ns; i++) {
				int id = seg[1+2*i];
				struct jcomp *c = 0;
				for (int k = 0; k < j.ncomp; k++) if (j.comp[k].id == id) c = &j.comp[k];
				if (!c) goto done;
				c->td = seg[2+2*i] >> 4; c->ta = seg[2+2*i] & 15;
				if (c->td > 3 || c->ta > 3) goto done;
				j.scan[i] = c;
			}
			seg += 1 + 2 * ns;
			j.first = seg[0]; j.last = seg[1]; j.high = seg[2] >> 4; j.low = seg[2] & 15;
			if (j.first > j.last || j.last > 63 || j.low > 13 || (j.first && ns > 1)) goto done;
			if (jscan(&j, d + pos + seglen, n - (pos + seglen)) < 0) goto done;
		}
		pos += seglen;
	}
	if (j.nscan && (*out = jcolor(&j))) { *ow = j.width; *oh = j.height; rc = 0; }
	done:
	for (int i = 0; i < JMAXC; i++) free(j.comp[i].coef);
	return rc;
}

static int pnmdecode(uchar *d, int n, uchar **out, int *ow, int *oh)
{
	int pos = 0, w = 0, h = 0, maxv = 0, kind = 0;
	int isplain = 0;
	if (n < 2 || d[0] != 'P') return -1;
	kind = d[1];
	if (kind == '6' || kind == '5') isplain = 0;
	else if (kind == '3' || kind == '2') isplain = 1;
	else return -1;
	pos = 2;
	int got[3] = {0,0,0}, gi = 0;
	while (gi < 3) {
		while (pos < n && (d[pos] == ' ' || d[pos] == '\t' || d[pos] == '\n' || d[pos] == '\r')) pos++;
		if (pos < n && d[pos] == '#') { while (pos < n && d[pos] != '\n') pos++; continue; }
		if (pos >= n || d[pos] < '0' || d[pos] > '9') return -1;
		int v = 0;
		while (pos < n && d[pos] >= '0' && d[pos] <= '9') { v = v * 10 + d[pos] - '0'; if (v > 1000000) return -1; pos++; }
		got[gi++] = v;
	}
	w = got[0]; h = got[1]; maxv = got[2];
	if (oversize(w, h) || maxv < 1 || maxv > 255) return -1;
	if (!isplain && pos < n) pos++;
	int chan = (kind == '6' || kind == '3') ? 3 : 1;
	uchar *rgb = malloc(w * h * 3);
	if (!rgb) return -1;
	uchar *pix = rgb;
	for (int i = 0; i < w * h; i++) {
		int v[3];
		for (int c = 0; c < chan; c++) {
			if (isplain) {
				while (pos < n && (d[pos] == ' ' || d[pos] == '\t' || d[pos] == '\n' || d[pos] == '\r')) pos++;
				if (pos < n && d[pos] == '#') { while (pos < n && d[pos] != '\n') pos++; }
				if (pos >= n || d[pos] < '0' || d[pos] > '9') { free(rgb); return -1; }
				int x = 0;
				while (pos < n && d[pos] >= '0' && d[pos] <= '9') { x = x * 10 + d[pos] - '0'; if (x > 1000000) { free(rgb); return -1; } pos++; }
				v[c] = x;
			} else {
				if (pos >= n) { free(rgb); return -1; }
				v[c] = d[pos++];
			}
			v[c] = v[c] * 255 / maxv;
		}
		if (chan == 3) { pix[0] = v[0]; pix[1] = v[1]; pix[2] = v[2]; }
		else pix[0] = pix[1] = pix[2] = v[0];
		pix += 3;
	}
	*out = rgb; *ow = w; *oh = h;
	return 0;
}

static void fitsize(int w, int h, int maxw, int maxh, int cover, int *tw, int *th)
{
	int wide = (long long)w * maxh > (long long)h * maxw;
	if (w <= maxw && h <= maxh) return;
	if (cover && (w <= maxw || h <= maxh)) return;
	if (wide != cover) { *tw = maxw; *th = clamp((double)h * maxw / w, 1, h); }
	else { *th = maxh; *tw = clamp((double)w * maxh / h, 1, w); }
}
static uchar *enlarge(uchar *in, int iw, int ih, int ow, int oh, uchar *out)
{
	for (int y = 0; y < oh; y++) {
		int v = clamp((int)((y + .5) * ih * 256 / oh) - 128, 0, (ih - 1) * 256), y0 = v >> 8, y1 = y0 + (y0 < ih - 1), fy = v & 255;
		for (int x = 0; x < ow; x++) {
			int u = clamp((int)((x + .5) * iw * 256 / ow) - 128, 0, (iw - 1) * 256), x0 = u >> 8, x1 = x0 + (x0 < iw - 1), fx = u & 255;
			for (int k = 0; k < 3; k++) {
				int a = in[(y0 * iw + x0) * 3 + k] * (256 - fx) + in[(y0 * iw + x1) * 3 + k] * fx;
				int b = in[(y1 * iw + x0) * 3 + k] * (256 - fx) + in[(y1 * iw + x1) * 3 + k] * fx;
				out[(y * ow + x) * 3 + k] = (a * (256 - fy) + b * fy) >> 16;
			}
		}
	}
	return out;
}
static uchar *resize_rgb(uchar *in, int iw, int ih, int ow, int oh)
{
	uchar *out = malloc(ow * oh * 3);
	if (!out) return 0;
	if (ow >= iw && oh >= ih) return enlarge(in, iw, ih, ow, oh, out);
	for (int y = 0; y < oh; y++) {
		int y0 = (double)y * ih / oh, y1 = (double)(y + 1) * ih / oh;
		if (y1 <= y0) y1 = y0 + 1;
		for (int x = 0; x < ow; x++) {
			int x0 = (double)x * iw / ow, x1 = (double)(x + 1) * iw / ow;
			if (x1 <= x0) x1 = x0 + 1;
			uint r = 0, g = 0, b = 0, cnt = 0;
			for (int j = y0; j < y1 && j < ih; j++)
				for (int i = x0; i < x1 && i < iw; i++) {
					uchar *p = in + (j * iw + i) * 3;
					r += p[0]; g += p[1]; b += p[2]; cnt++;
				}
			uchar *o = out + (y * ow + x) * 3;
			o[0] = r / cnt; o[1] = g / cnt; o[2] = b / cnt;
		}
	}
	return out;
}
struct sink { int fd, n; char buf[4096]; };
static int sink_flush(struct sink *s)
{
	int rc = s->n ? send(s->fd, s->buf, s->n) : 0;
	s->n = 0;
	return rc < 0 ? -1 : 0;
}
static int sink_put(struct sink *s, const char *p, int n)
{
	for (int i = 0; i < n; i++) {
		if (s->n == (int)sizeof(s->buf) && sink_flush(s) < 0) return -1;
		s->buf[s->n++] = p[i];
	}
	return 0;
}
static int sink_str(struct sink *s, const char *t) { return sink_put(s, t, len(t)); }
static int sink_num(struct sink *s, int v) { char b[12]; int n = fmtint(b, v); return sink_put(s, b, n); }
static int writepnm(const char *path, uchar *rgb, int w, int h, int ascii)
{
	int f = eq(path, "-") ? 1 : open(path, WR | CREATE | TRUNC);
	if (f < 0) { put(2, "img2ppm: open failed\n"); return -1; }
	struct sink s;
	s.fd = f; s.n = 0;
	int rc = 0;
	if (sink_str(&s, ascii ? "P3\n" : "P6\n") < 0) rc = -1;
	if (!rc) {
		sink_num(&s, w); sink_str(&s, " "); sink_num(&s, h); sink_str(&s, "\n255\n");
	}
	if (!rc && ascii) {
		for (int y = 0; y < h; y++) {
			for (int x = 0; x < w; x++) {
				if (x) sink_str(&s, " ");
				for (int k = 0; k < 3; k++) {
					if (k) sink_str(&s, " ");
					sink_num(&s, rgb[(y * w + x) * 3 + k]);
				}
			}
			sink_str(&s, "\n");
		}
	} else if (!rc) {
		for (int y = 0; y < h && !rc; y++)
			if (sink_put(&s, (char *)rgb + y * w * 3, w * 3) < 0) rc = -1;
	}
	if (sink_flush(&s) < 0) { put(2, "img2ppm: write failed\n"); rc = -1; }
	if (f != 1 && close(f) < 0) { put(2, "img2ppm: close failed\n"); rc = -1; }
	if (rc && f != 1) S(UNLINK, path, 0, 0);
	return rc;
}
static int alpha_decode(uchar *d, int n, int maxw, int maxh, uchar **out, int *w, int *h)
{
	uchar *px;
	*w = maxw; *h = maxh;
	if (n > 16 && memeq(d, "RIFF", 4) && memeq(d + 8, "WEBP", 4)) px = webp_decode(d, n, w, h);
	else {
		int at = 0;
		while (at < n && (d[at] <= 32 || d[at] >= 128)) at++;
		if (at == n || d[at] != '<') return -1;
		px = svg_decode(d, n, w, h);
	}
	if (!px) return -1;
	for (int i = 0; i < *w * *h; i++) {
		uchar rgba[4];
		copybytes(rgba, px + i * 4, 4);
		blend(px + i * 3, rgba[0], rgba[1], rgba[2], rgba[3]);
	}
	*out = px;
	return 0;
}
static int writeterm(const char *path, uchar *rgb, int w, int h)
{
	static const uchar bayer[4][4] = {{0,8,2,10},{12,4,14,6},{3,11,1,9},{15,7,13,5}};
	struct { uint magic; ushort w, h; } head = {0x31474d49, w, h};
	if (w > 65535 || h > 65535) return -1;
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++) {
			const uchar *p = rgb + (y * w + x) * 3;
			int v[3];
			if (memeq(p, backdrop, 3)) { rgb[y * w + x] = 255; continue; }
			for (int k = 0; k < 3; k++) v[k] = (p[k] * 5 * 16 + 255 * bayer[y & 3][x & 3] + 127) / (255 * 16);
			rgb[y * w + x] = v[0] * 36 + v[1] * 6 + v[2];
		}
	int f = open(path, WR|CREATE|TRUNC), rc;
	if (f < 0) return -1;
	rc = send(f, &head, sizeof(head)) | send(f, rgb, w * h);
	return close(f) < 0 ? -1 : rc;
}

static void usage(void)
{
	put(2, "usage: img2ppm [-a | -t] [-b RRGGBB] [-s WxH | -m WxH | -c WxH] input [output]\n");
}
int main(int ac, char **av)
{
	int reqw = 0, reqh = 0, ascii = 0, term = 0, fit = 0;
	const char *in = 0, *out = 0;
	for (int i = 1; i < ac; i++) {
		if (eq(av[i], "-a")) ascii = 1;
		else if (eq(av[i], "-t")) term = 1;
		else if (eq(av[i], "-b") && i + 1 < ac) {
			const char *s = av[++i];
			for (int k = 0; k < 6; k++) {
				int c = s[k], v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
				if (v < 0) { usage(); return 2; }
				backdrop[k / 2] = backdrop[k / 2] << 4 | v;
			}
			if (s[6]) { usage(); return 2; }
		}
		else if ((eq(av[i], "-s") || eq(av[i], "-m") || eq(av[i], "-c")) && i + 1 < ac) {
			fit = av[i][1];
			char *s = av[++i];
			int w = 0, h = 0;
			while (*s >= '0' && *s <= '9' && w < 100000) w = w * 10 + *s++ - '0';
			if (*s == 'x' || *s == 'X') s++;
			while (*s >= '0' && *s <= '9' && h < 100000) h = h * 10 + *s++ - '0';
			if (*s || oversize(w, h)) { usage(); return 2; }
			reqw = w; reqh = h;
		} else if (!in) in = av[i];
		else if (!out) out = av[i];
		else { usage(); return 2; }
	}
	if (!in) { usage(); return 2; }
	char namebuf[192];
	if (!out) {
		int n = len(in), dot = -1;
		for (int i = 0; i < n; i++) if (in[i] == '/') dot = -1;
		for (int i = 0; i < n; i++) if (in[i] == '.') dot = i;
		int cut = dot > 0 ? dot : n;
		if (cut + 5 >= (int)sizeof(namebuf) || cut >= n) { usage(); return 2; }
		for (int i = 0; i < cut; i++) namebuf[i] = in[i];
		namebuf[cut] = '.'; namebuf[cut+1] = 'p'; namebuf[cut+2] = 'p'; namebuf[cut+3] = 'm'; namebuf[cut+4] = 0;
		out = namebuf;
	}
	if (eq(in, out)) { put(2, "img2ppm: input and output are the same file\n"); return 2; }
	int n = 0;
	uchar *data = (uchar *)readfile(in, &n);
	if (!data) { put(2, "img2ppm: cannot read "); put(2, in); put(2, "\n"); return 1; }
	uchar *rgb = 0;
	int w = 0, h = 0, rc;
	if (n >= 4 && data[0] == 0x89 && data[1] == 'P' && data[2] == 'N' && data[3] == 'G') rc = png_decode(data, n, &rgb, &w, &h);
	else if (n >= 2 && data[0] == 0xff && data[1] == 0xd8) rc = jpeg_decode(data, n, &rgb, &w, &h);
	else if (n >= 6 && (memeq(data, "GIF87a", 6) || memeq(data, "GIF89a", 6))) rc = gif_decode(data, n, &rgb, &w, &h);
	else if (n >= 2 && data[0] == 'P') rc = pnmdecode(data, n, &rgb, &w, &h);
	else rc = alpha_decode(data, n, reqw, reqh, &rgb, &w, &h);
	free(data);
	if (rc < 0) { put(2, "img2ppm: unsupported or corrupt image\n"); return 1; }
	int tw = w, th = h;
	if (fit == 's') { tw = reqw; th = reqh; }
	else if (fit) fitsize(w, h, reqw, reqh, fit == 'c', &tw, &th);
	uchar *scaled = rgb;
	if (tw != w || th != h) {
		scaled = resize_rgb(rgb, w, h, tw, th);
		if (!scaled) { free(rgb); put(2, "img2ppm: out of memory\n"); return 1; }
		free(rgb);
	}
	rc = term ? writeterm(out, scaled, tw, th) : writepnm(out, scaled, tw, th, ascii);
	free(scaled);
	if (rc < 0) { put(2, "img2ppm: cannot write "); put(2, out); put(2, "\n"); return 1; }
	return 0;
}
