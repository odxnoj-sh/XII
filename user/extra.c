#include "u.h"
static int strncmp(const char*a,const char*b,uint n){while(n--){int d=(uchar)*a-(uchar)*b;if(d||!*a)return d;a++;b++;}return 0;}
static const char*strchr(const char*s,int c){while(*s&&*s!=c)s++;return *s==c?s:0;}
#define H static __attribute__((unused))
#define CMD(n) static int __attribute__((unused)) u_##n(int ac,char**av)

struct rd { int f, at, n; char b[512]; };
struct line { char *s; int n; };
struct lines { struct line *v; int n, cap; };

H int rdopen(struct rd *r, const char *p)
{
	r->f = p ? open(p, RD) : 0;
	r->at = r->n = 0;
	return r->f < 0 ? -1 : 0;
}

H int rdget(struct rd *r, char **sp, int *cp)
{
	int n = 0;
	for (;;) {
		if (r->at == r->n) {
			int m = read(r->f, r->b, sizeof(r->b));
			if (m < 0)
				return -1;
			if (!m) {
				if (!n)
					return 0;
				break;
			}
			r->at = 0;
			r->n = m;
		}
		char c = r->b[r->at++];
		if (n + 2 > *cp) {
			int nc = *cp ? *cp * 2 : 128;
			if (nc <= n + 1)
				nc = n + 2;
			char *p = realloc(*sp, nc);
			if (!p)
				return -1;
			*sp = p;
			*cp = nc;
		}
		(*sp)[n++] = c;
		if (c == '\n')
			break;
	}
	if (n + 2 > *cp) {
		char *p = realloc(*sp, n + 2);
		if (!p)
			return -1;
		*sp = p;
		*cp = n + 2;
	}
	(*sp)[n] = 0;
	return n;
}

H int lines_add(struct lines *l, char *s, int n)
{
	if (l->n == l->cap) {
		int c = l->cap ? l->cap * 2 : 64;
		struct line *v = realloc(l->v, c * sizeof(*v));
		if (!v)
			return -1;
		l->v = v;
		l->cap = c;
	}
	l->v[l->n++] = (struct line) { s, n };
	return 0;
}

H void lines_free(struct lines *l)
{
	for (int i = 0; i < l->n; i++)
		free(l->v[i].s);
	free(l->v);
	l->v = 0;
	l->n = l->cap = 0;
}

H int read_all(const char *p, struct lines *l)
{
	struct rd r;
	if (p) {
		if (rdopen(&r, p) < 0)
			return -1;
	} else
		r = (struct rd) { .f = 0 };
	char *b = 0;
	int c = 0, k;
	while ((k = rdget(&r, &b, &c)) > 0) {
		if (lines_add(l, b, k) < 0) {
			free(b);
			if (p)
				close(r.f);
			return -1;
		}
		b = 0;
		c = 0;
	}
	free(b);
	if (p)
		close(r.f);
	return k < 0 ? -1 : 0;
}

H int parse_int(const char *s, int *v)
{
	int neg = 0;
	uint x = 0, max;
	if (*s == '+' || *s == '-')
		neg = *s++ == '-';
	if (!*s)
		return -1;
	max = neg ? 2147483648u : 2147483647u;
	while (*s) {
		if (*s < '0' || *s > '9')
			return -1;
		uint d = *s++ - '0';
		if (x > (max - d) / 10)
			return -1;
		x = x * 10 + d;
	}
	*v = neg ? (int) (0u - x) : (int) x;
	return 0;
}

H int parse_scaled(const char *s, int *v, int *prec)
{
	int neg = 0, p = 0, dot = 0, digits = 0;
	uint x = 0;
	if (*s == '+' || *s == '-')
		neg = *s++ == '-';
	if (!*s)
		return -1;
	for (; *s; s++) {
		if (*s == '.') {
			if (dot)
				return -1;
			dot = 1;
			continue;
		}
		if (*s < '0' || *s > '9')
			return -1;
		digits = 1;
		if (dot) {
			if (p == 3)
				return -1;
			p++;
		}
		uint d = *s - '0';
		if (x > (2147483647u - d) / 10)
			return -1;
		x = x * 10 + d;
	}
	if (!digits)
		return -1;
	uint max = p == 0 ? 2147483u : p == 1 ? 21474836u : p == 2 ? 214748364u : 2147483647u;
	if (x > max)
		return -1;
	for (int i = p; i < 3; i++)
		x *= 10;
	*v = neg ? (int) (0u - x) : (int) x;
	*prec = p;
	return 0;
}

H int fmt_scaled(char *b, int v, int prec)
{
	int n = 0;
	uint a = v < 0 ? 0u - (uint) v : (uint) v;
	if (v < 0)
		b[n++] = '-';
	uint whole = a / 1000, frac = a % 1000;
	char t[16];
	int k = 0;
	do {
		t[k++] = '0' + whole % 10;
		whole /= 10;
	} while (whole);
	while (k)
		b[n++] = t[--k];
	if (prec) {
		b[n++] = '.';
		for (int i = 0; i < prec; i++)
			b[n++] = '0' + frac / (i == 0 ? 100 : i == 1 ? 10 : 1) % 10;
	}
	b[n] = 0;
	return n;
}

H int tabnext(int col, int *stops, int n)
{
	if (!n)
		return (col / 8 + 1) * 8;
	if (n == 1)
		return (col / stops[0] + 1) * stops[0];
	for (int i = 0; i < n; i++)
		if (stops[i] > col)
			return stops[i];
	return col + 1;
}

H int tablist(const char *s, int *stops, int cap)
{
	int n = 0;
	if (!*s)
		return -1;
	while (*s) {
		int v = 0, k = 0;
		while (*s >= '0' && *s <= '9') {
			v = v * 10 + *s++ - '0';
			k++;
			if (v > 1000000)
				return -1;
		}
		if (!k || v <= 0 || n == cap)
			return -1;
		stops[n++] = v;
		if (*s == ',')
			s++;
		else if (*s)
			return -1;
	}
	return n;
}

CMD(seq)
{
	const char *sep = "\n";
	int equal = 0, i = 1, n, prec[3] = { 0 }, v[3];
	while (i < ac && av[i][0] == '-') {
		if (eq(av[i], "-w"))
			equal = 1;
		else if (eq(av[i], "-s")) {
			if (++i == ac)
				return 2;
			sep = av[i];
		} else if (av[i][1] == 's' && av[i][2]) {
			sep = av[i] + 2;
		} else
			return 2;
		i++;
	}
	n = ac - i;
	if (n < 1 || n > 3)
		return 2;
	for (int j = 0; j < n; j++)
		if (parse_scaled(av[i + j], v + j, prec + j) < 0)
			return 2;
	int first, inc, last, p = 0;
	if (n == 1)
		first = 1000, inc = 1000, last = v[0];
	else if (n == 2)
		first = v[0], inc = 1000, last = v[1];
	else {
		first = v[0];
		inc = v[1];
		last = v[2];
	}
	if (!inc)
		return 2;
	for (int j = 0; j < n; j++)
		if (prec[j] > p)
			p = prec[j];
	int width = 0;
	if (equal) {
		char b[32];
		int a = fmt_scaled(b, first, p), z = fmt_scaled(b, last, p);
		width = a > z ? a : z;
	}
	int printed = 0;
	long long cur = first, lim = last;
	while (inc > 0 ? cur <= lim : cur >= lim) {
		if (cur > 2147483647LL || cur < -2147483648LL)
			break;
		char b[48];
		int m = fmt_scaled(b, (int) cur, p);
		if (printed && put(1, sep) < 0)
			return 1;
		if (equal) {
			int sg = m > 0 && b[0] == '-';
			for (int j = m - sg; j < width - sg; j++)
				if (put(1, "0") < 0)
					return 1;
		}
		if (send(1, b, m) < 0)
			return 1;
		printed = 1;
		cur += inc;
	}
	if (printed && put(1, "\n") < 0)
		return 1;
	return 0;
}

CMD(rev)
{
	int i = 1, r = 0;
	if (ac == 1)
		ac = 2, av[1] = 0;
	for (; i < ac; i++) {
		struct rd rd;
		const char *p = av[i];
		if (p && eq(p, "-"))
			p = 0;
		if (rdopen(&rd, p) < 0) {
			put(2, "rev: cannot open ");
			put(2, av[i]);
			put(2, "\n");
			r = 1;
			continue;
		}
		char *b = 0;
		int c = 0, n;
		while ((n = rdget(&rd, &b, &c)) > 0) {
			int e = n && b[n - 1] == '\n';
			int m = e ? n - 1 : n;
			for (int j = m - 1; j >= 0; j--)
				if (send(1, b + j, 1) < 0) {
					free(b);
					return 1;
				}
			if (e && put(1, "\n") < 0) {
				free(b);
				return 1;
			}
		}
		free(b);
		if (p)
			close(rd.f);
		if (n < 0)
			r = 1;
	}
	return r;
}

CMD(nl)
{
	int body = 't', fmt = 'r', width = 6, start = 1, step = 1, i = 1;
	const char *sep = "\t";
	while (i < ac && av[i][0] == '-') {
		char *s = av[i] + 1;
		char o = *s++;
		if (!*s) {
			if (++i == ac)
				return 2;
			s = av[i];
		}
		if (o == 'b') {
			if (eq(s, "a"))
				body = 'a';
			else if (eq(s, "t"))
				body = 't';
			else if (eq(s, "n"))
				body = 'n';
			else
				return 2;
		} else if (o == 'n') {
			if (eq(s, "ln"))
				fmt = 'l';
			else if (eq(s, "rn"))
				fmt = 'r';
			else if (eq(s, "rz"))
				fmt = 'z';
			else
				return 2;
		} else if (o == 'w') {
			if (parse_int(s, &width) < 0 || width < 1 || width > 20)
				return 2;
		} else if (o == 'v') {
			if (parse_int(s, &start) < 0)
				return 2;
		} else if (o == 'i') {
			if (parse_int(s, &step) < 0)
				return 2;
		} else if (o == 's')
			sep = s;
		else
			return 2;
		i++;
	}
	if (i == ac)
		ac = i + 1, av[i] = 0;
	int r = 0, num = start;
	for (; i < ac; i++) {
		struct rd rd;
		const char *p = av[i];
		if (p && eq(p, "-"))
			p = 0;
		if (rdopen(&rd, p) < 0) {
			put(2, "nl: cannot open ");
			put(2, av[i]);
			put(2, "\n");
			r = 1;
			continue;
		}
		char *b = 0;
		int c = 0, n;
		while ((n = rdget(&rd, &b, &c)) > 0) {
			int e = n && b[n - 1] == '\n';
			int m = e ? n - 1 : n;
			int doNum = body == 'a' || (body == 't' && m > 0);
			if (doNum) {
				char d[24];
				int k = 0, x = num;
				uint a = x < 0 ? 0u - (uint) x : (uint) x;
				if (x < 0)
					d[k++] = '-';
				char t[16];
				int q = 0;
				do {
					t[q++] = '0' + a % 10;
					a /= 10;
				} while (a);
				int pad = width - k - q;
				if (fmt != 'l')
					for (int j = 0; j < pad; j++)
						d[k++] = fmt == 'z' ? '0' : ' ';
				while (q)
					d[k++] = t[--q];
				if (fmt == 'l')
					for (int j = 0; j < pad; j++)
						d[k++] = ' ';
				if (send(1, d, k) < 0 || put(1, sep) < 0) {
					free(b);
					return 1;
				}
				num += step;
			}
			if (send(1, b, m) < 0 || put(1, "\n") < 0) {
				free(b);
				return 1;
			}
		}
		free(b);
		if (p)
			close(rd.f);
		if (n < 0)
			r = 1;
	}
	return r;
}

CMD(expand)
{
	int stops[64], ns = 0, i = 1;
	while (i < ac && av[i][0] == '-') {
		char *t = 0;
		if (eq(av[i], "-t")) {
			if (++i == ac)
				return 2;
			t = av[i];
		} else if (av[i][1] == 't' && av[i][2])
			t = av[i] + 2;
		else
			return 2;
		ns = tablist(t, stops, 64);
		if (ns < 0)
			return 2;
		i++;
	}
	if (i == ac)
		ac = i + 1, av[i] = 0;
	int r = 0;
	for (; i < ac; i++) {
		struct rd rd;
		const char *p = av[i];
		if (p && eq(p, "-"))
			p = 0;
		if (rdopen(&rd, p) < 0) {
			put(2, "expand: cannot open ");
			put(2, av[i]);
			put(2, "\n");
			r = 1;
			continue;
		}
		char *b = 0;
		int c = 0, n;
		while ((n = rdget(&rd, &b, &c)) > 0) {
			int col = 0;
			for (int j = 0; j < n; j++) {
				char ch = b[j];
				if (ch == '\t') {
					int to = tabnext(col, stops, ns);
					while (col < to) {
						if (put(1, " ") < 0)
							return 1;
						col++;
					}
				} else {
					if (send(1, &ch, 1) < 0)
						return 1;
					if (ch == '\n')
						col = 0;
					else if (ch == '\b') {
						if (col)
							col--;
					} else
						col++;
				}
			}
		}
		free(b);
		if (p)
			close(rd.f);
		if (n < 0)
			r = 1;
	}
	return r;
}

CMD(unexpand)
{
	int stops[64], ns = 0, all = 0, i = 1;
	while (i < ac && av[i][0] == '-') {
		if (eq(av[i], "-a"))
			all = 1;
		else if (eq(av[i], "-t")) {
			if (++i == ac)
				return 2;
			ns = tablist(av[i], stops, 64);
			if (ns < 0)
				return 2;
		} else if (!strncmp(av[i], "-t", 2)) {
			ns = tablist(av[i] + 2, stops, 64);
			if (ns < 0)
				return 2;
		} else
			return 2;
		i++;
	}
	if (i == ac)
		ac = i + 1, av[i] = 0;
	int r = 0;
	for (; i < ac; i++) {
		struct rd rd;
		const char *p = av[i];
		if (p && eq(p, "-"))
			p = 0;
		if (rdopen(&rd, p) < 0) {
			put(2, "unexpand: cannot open ");
			put(2, av[i]);
			put(2, "\n");
			r = 1;
			continue;
		}
		char *b = 0;
		int c = 0, n;
		while ((n = rdget(&rd, &b, &c)) > 0) {
			int col = 0, lead = 1, pending = 0;
			for (int j = 0; j < n; j++) {
				char ch = b[j];
				if (ch == ' ' && (all || lead)) {
					pending++;
					continue;
				}
				while (pending) {
					int to = tabnext(col, stops, ns);
					if (to - col <= pending) {
						if (put(1, "\t") < 0)
							return 1;
						pending -= to - col;
						col = to;
					} else {
						if (put(1, " ") < 0)
							return 1;
						pending--;
						col++;
					}
				}
				if (send(1, &ch, 1) < 0)
					return 1;
				if (ch == '\n') {
					col = 0;
					lead = 1;
				} else if (ch == '\t')
					col = tabnext(col, stops, ns);
				else if (ch == '\b') {
					if (col)
						col--;
				} else {
					col++;
					if (ch != ' ')
						lead = 0;
				}
			}
			while (pending) {
				int to = tabnext(col, stops, ns);
				if (to - col <= pending) {
					if (put(1, "\t") < 0)
						return 1;
					pending -= to - col;
					col = to;
				} else {
					if (put(1, " ") < 0)
						return 1;
					pending--;
					col++;
				}
			}
		}
		free(b);
		if (p)
			close(rd.f);
		if (n < 0)
			r = 1;
	}
	return r;
}

CMD(fold)
{
	int width = 80, spaces = 0, bytes = 0, i = 1;
	while (i < ac && av[i][0] == '-') {
		if (eq(av[i], "-s"))
			spaces = 1;
		else if (eq(av[i], "-b"))
			bytes = 1;
		else if (eq(av[i], "-w")) {
			if (++i == ac || parse_int(av[i], &width) < 0)
				return 2;
		} else if (!strncmp(av[i], "-w", 2)) {
			if (parse_int(av[i] + 2, &width) < 0)
				return 2;
		} else
			return 2;
		i++;
	}
	if (width < 1)
		return 2;
	if (i == ac)
		ac = i + 1, av[i] = 0;
	int r = 0;
	for (; i < ac; i++) {
		struct rd rd;
		const char *p = av[i];
		if (p && eq(p, "-"))
			p = 0;
		if (rdopen(&rd, p) < 0) {
			put(2, "fold: cannot open ");
			put(2, av[i]);
			put(2, "\n");
			r = 1;
			continue;
		}
		char *b = 0;
		int c = 0, n;
		while ((n = rdget(&rd, &b, &c)) > 0) {
			int e = n && b[n - 1] == '\n';
			int m = e ? n - 1 : n, at = 0;
			while (at < m) {
				int col = 0, end = at, last = -1;
				while (end < m) {
					int w = 1;
					if (!bytes) {
						if (b[end] == '\t')
							w = 8 - col % 8;
						else if (b[end] == '\b')
							w = -1;
					}
					if (col + w > width && col > 0)
						break;
					col += w;
					if (col < 0)
						col = 0;
					end++;
					if (spaces && (b[end - 1] == ' ' || b[end - 1] == '\t'))
						last = end;
				}
				if (end < m && spaces && last > at)
					end = last;
				if (send(1, b + at, end - at) < 0)
					return 1;
				at = end;
				if (at < m && spaces && (b[at] == ' ' || b[at] == '\t'))
					at++;
				if ((at < m || e) && put(1, "\n") < 0)
					return 1;
			}
			if (e && m == 0 && put(1, "\n") < 0)
				return 1;
		}
		free(b);
		if (p)
			close(rd.f);
		if (n < 0)
			r = 1;
	}
	return r;
}

CMD(tac)
{
	int i = 1, r = 0;
	if (ac == 1)
		ac = 2, av[1] = 0;
	for (; i < ac; i++) {
		const char *p = av[i];
		if (p && eq(p, "-"))
			p = 0;
		struct lines l = { 0 };
		if (read_all(p, &l) < 0) {
			put(2, "tac: cannot open ");
			put(2, av[i]);
			put(2, "\n");
			lines_free(&l);
			r = 1;
			continue;
		}
		for (int j = l.n - 1; j >= 0; j--) {
			if (send(1, l.v[j].s, l.v[j].n) < 0)
				return 1;
			if (!l.v[j].n || l.v[j].s[l.v[j].n - 1] != '\n')
				if (put(1, "\n") < 0)
					return 1;
		}
		lines_free(&l);
	}
	return r;
}

H uint crcbyte(uint c, uchar b)
{
	c ^= (uint) b << 24;
	for (int i = 0; i < 8; i++)
		c = c & 0x80000000u ? (c << 1) ^ 0x04c11db7u : c << 1;
	return c;
}

CMD(cksum)
{
	int i = 1, r = 0;
	if (ac == 1)
		ac = 2, av[1] = 0;
	for (; i < ac; i++) {
		const char *p = av[i];
		int std = !p || eq(p, "-");
		if (std)
			p = 0;
		int f = p ? open(p, RD) : 0;
		if (f < 0) {
			put(2, "cksum: cannot open ");
			put(2, av[i]);
			put(2, "\n");
			r = 1;
			continue;
		}
		uint c = 0, len = 0;
		uchar b[512];
		int n;
		while ((n = read(f, b, sizeof(b))) > 0) {
			for (int j = 0; j < n; j++)
				c = crcbyte(c, b[j]);
			len += n;
		}
		if (n < 0)
			r = 1;
		uint l = len;
		while (l) {
			c = crcbyte(c, l & 255);
			l >>= 8;
		}
		c = ~c;
		number(1, c);
		put(1, " ");
		number(1, len);
		if (!std) {
			put(1, " ");
			put(1, av[i]);
		}
		put(1, "\n");
		if (p)
			close(f);
	}
	return r;
}

CMD(which)
{
	int all = 0, i = 1, r = 0;
	if (i < ac && eq(av[i], "-a"))
		all = 1, i++;
	if (i == ac)
		return 2;
	char *path = getenv("PATH");
	if (!path)
		path = "/bin";
	for (; i < ac; i++) {
		int found = 0;
		const char *s = av[i];
		if (strchr(s, '/')) {
			struct stat st;
			if (stat(s, &st) == 0 && st.type == REG && (st.mode & 0111)) {
				put(1, s);
				put(1, "\n");
				found = 1;
			}
		} else {
			const char *q = path;
			for (;;) {
				char dir[128], p[192];
				int n = 0;
				while (*q && *q != ':') {
					if (n == 127)
						break;
					dir[n++] = *q++;
				}
				dir[n] = 0;
				if (!n)
					dir[0] = '.', dir[1] = 0;
				if (join(p, sizeof(p), dir, s) == 0) {
					struct stat st;
					if (stat(p, &st) == 0 && st.type == REG && (st.mode & 0111)) {
						put(1, p);
						put(1, "\n");
						found = 1;
						if (!all)
							break;
					}
				}
				if (!*q++)
					break;
			}
		}
		if (!found)
			r = 1;
	}
	return r;
}

int main(int ac, char **av)
{
	return PROGRAM(ac, av);
}
