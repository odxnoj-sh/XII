/*
 * XII glue, derived from upstream sbase od.c at
 * c546c3a5724c81cee9a11d816a38ccdf17472129.  Upstream reads the width
 * digit after -t but does not consume it, so "-t x1" falls through to
 * usage().  The parser and numeric formatting are corrected; see
 * ports/sbase/XII.md.
 */
/* See LICENSE file for copyright and license details. */
#include <ctype.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "queue.h"
#include "util.h"

struct type {
	unsigned char     format;
	unsigned int      len;
	TAILQ_ENTRY(type) entry;
};

static TAILQ_HEAD(head, type) head = TAILQ_HEAD_INITIALIZER(head);
static unsigned char addr_format = 'o';
static off_t skip = 0;
static off_t max = -1;
static size_t linelen = 1;
static int big_endian;
static int vflag;

static int
width(const struct type *t)
{
	static const char digits[][9] = {
		['d'] = { 0, 4, 6, 9, 11, 14, 16, 18, 20 },
		['o'] = { 0, 3, 6, 8, 11, 14, 16, 19, 22 },
		['u'] = { 0, 3, 5, 8, 10, 13, 15, 17, 20 },
		['x'] = { 0, 2, 4, 6, 8, 10, 12, 14, 16 },
	};

	return t->format == 'a' || t->format == 'c' ? 3 : digits[t->format][t->len];
}

static void
printaddress(off_t addr)
{
	const char *fmt = addr_format == 'x' ? "%06jx" : addr_format == 'd' ? "%07jd" : "%07jo";

	if (addr_format != 'n')
		printf(fmt, (intmax_t)addr);
}

static void
printchunk(const unsigned char *s, const struct type *t, int pad)
{
	unsigned long long res;
	size_t i, len = t->len;
	unsigned char c = *s;
	int digits = width(t);

	static const char *namedict[] = {
		"nul", "soh", "stx", "etx", "eot", "enq", "ack",
		"bel", "bs",  "ht",  "nl",  "vt",  "ff",  "cr",
		"so",  "si",  "dle", "dc1", "dc2", "dc3", "dc4",
		"nak", "syn", "etb", "can", "em",  "sub", "esc",
		"fs",  "gs",  "rs",  "us",  "sp",
	};
	static const char *escdict[] = {
		['\0'] = "\\0", ['\a'] = "\\a",
		['\b'] = "\\b", ['\t'] = "\\t",
		['\n'] = "\\n", ['\v'] = "\\v",
		['\f'] = "\\f", ['\r'] = "\\r",
	};

	printf("%*s ", pad, "");
	switch (t->format) {
	case 'a':
		c &= ~128; /* clear high bit as required by standard */
		if (c < LEN(namedict) || c == 127)
			printf("%3s", (c == 127) ? "del" : namedict[c]);
		else
			printf("%3c", c);
		return;
	case 'c':
		if (c < LEN(escdict) && escdict[c])
			printf("%3s", escdict[c]);
		else
			printf(c >= ' ' && c < 127 ? "%3c" : "%03o", c);
		return;
	}
	/* Accumulate unsigned: shifting a signed value into bit 63 is UB. */
	res = 0;
	for (i = 0; i < len; i++)
		res = (res << 8) | s[big_endian ? i : len - 1 - i];
	switch (t->format) {
	case 'x':
		printf("%0*llx", digits, res);
		break;
	case 'o':
		printf("%0*llo", digits, res);
		break;
	case 'd':
		if (len < 8 && (res & (1ULL << (8 * len - 1))))
			res |= ~0ULL << (8 * len);
		printf("%*lld", digits, (long long)res);
		break;
	default:
		printf("%*llu", digits, res);
	}
}

static void
printline(const unsigned char *line, size_t len, off_t addr)
{
	static unsigned char *old;
	static int same;
	struct type *t;
	unsigned char *full;
	size_t i, most = 0;
	int first = 1;

	if (!vflag && old && len == linelen && !memcmp(old, line, len)) {
		if (!same)
			puts("*");
		same = 1;
		return;
	}
	same = 0;
	if (!len) {
		if (addr_format != 'n') {
			printaddress(addr);
			putchar('\n');
		}
		return;
	}
	if (!old)
		old = emalloc(linelen);
	full = ecalloc(linelen, 1);
	memcpy(full, line, len);
	if (len == linelen)
		memcpy(old, line, len);
	TAILQ_FOREACH(t, &head, entry)
		most = MAX(most, linelen / t->len * (width(t) + 1));
	TAILQ_FOREACH(t, &head, entry) {
		if (first)
			printaddress(addr);
		else
			printf("%*s", addr_format == 'n' ? 0 : addr_format == 'x' ? 6 : 7, "");
		first = 0;
		for (i = 0; i < len; i += t->len)
			printchunk(full + i, t, most / (linelen / t->len) - width(t) - 1);
		putchar('\n');
	}
	free(full);
}

static int
od(int fd, char *fname, int last)
{
	static unsigned char *line;
	static size_t lineoff;
	static off_t addr;
	unsigned char buf[BUFSIZ];
	size_t i, size = sizeof(buf);
	ssize_t n;

	while (skip - addr > 0) {
		n = read(fd, buf, MIN(skip - addr, sizeof(buf)));
		if (n < 0)
			weprintf("read %s:", fname);
		if (n <= 0)
			return n;
		addr += n;
	}
	if (!line)
		line = emalloc(linelen);

	for (;;) {
		if (max >= 0)
			size = MIN(max - (addr - skip), size);
		if ((n = read(fd, buf, size)) <= 0)
			break;
		for (i = 0; i < n; i++, addr++) {
			line[lineoff++] = buf[i];
			if (lineoff == linelen) {
				printline(line, lineoff, addr - lineoff + 1);
				lineoff = 0;
			}
		}
	}
	if (n < 0) {
		weprintf("read %s:", fname);
		return n;
	}
	if (lineoff && last)
		printline(line, lineoff, addr - lineoff);
	if (last)
		printline((unsigned char *)"", 0, addr);
	return 0;
}

static int
lcm(unsigned int a, unsigned int b)
{
	unsigned int c, d, e;

	for (c = a, d = b; c ;) {
		e = c;
		c = d % c;
		d = e;
	}

	return a / d * b;
}

static void
addtype(char format, int len)
{
	struct type *t;

	t = emalloc(sizeof(*t));
	t->format = format;
	t->len = len;
	TAILQ_INSERT_TAIL(&head, t, entry);
}

static void
usage(void)
{
	eprintf("usage: %s [-bcdosvx] [-A addressformat] [-E | -e] [-j skip] "
	        "[-t outputformat] [file ...]\n", argv0);
}

int
main(int argc, char *argv[])
{
	int fd;
	struct type *t;
	int ret = 0, len;
	char *s, fmt;

	big_endian = (*(uint16_t *)"\0\xff" == 0xff);

	ARGBEGIN {
	case 'A':
		s = EARGF(usage());
		if (strlen(s) != 1 || !strchr("doxn", s[0]))
			usage();
		addr_format = s[0];
		break;
	case 'b':
		addtype('o', 1);
		break;
	case 'c':
		addtype('c', 1);
		break;
	case 'd':
		addtype('u', 2);
		break;
	case 'E':
	case 'e':
		big_endian = (ARGC() == 'E');
		break;
	case 'j':
		if ((skip = parseoffset(EARGF(usage()))) < 0)
			usage();
		break;
	case 'N':
		if ((max = parseoffset(EARGF(usage()))) < 0)
			usage();
		break;
	case 'o':
		addtype('o', 2);
		break;
	case 's':
		addtype('d', 2);
		break;
	case 't':
		s = EARGF(usage());
		for (; *s; s++) {
			switch (*s) {
			case 'a':
			case 'c':
				addtype(*s, 1);
				break;
			case 'd':
			case 'o':
			case 'u':
			case 'x':
				/* todo: allow multiple digits */
				fmt = *s;
				if (*(s+1) > '0' && *(s+1) <= '9') {
					len = *(s+1) - '0';
					s++;
				} else {
					switch (*(s+1)) {
					case 'C':
						len = sizeof(char);
						break;
					case 'S':
						len = sizeof(short);
						break;
					case 'I':
						len = sizeof(int);
						break;
					case 'L':
						len = sizeof(long);
						break;
					default:
						len = sizeof(int);
					}
				}
				if (s[1] && strchr("CSIL", s[1]))
					s++;
				if (len < 1 || len > 8)
					usage();
				addtype(fmt, len);
				break;
			default:
				usage();
			}
		}
		break;
	case 'v':
		vflag = 1;
		break;
	case 'x':
		addtype('x', 2);
		break;
	default:
		usage();
	} ARGEND

	if (TAILQ_EMPTY(&head))
		addtype('o', 2);

	/* line length is lcm of type lengths and >= 16 by doubling */
	TAILQ_FOREACH(t, &head, entry)
		linelen = lcm(linelen, t->len);
	while (linelen < 16)
		linelen *= 2;

	if (!argc) {
		if (od(0, "<stdin>", 1) < 0)
			ret = 1;
	} else {
		for (; *argv; argc--, argv++) {
			if (!strcmp(*argv, "-")) {
				*argv = "<stdin>";
				fd = 0;
			} else if ((fd = open(*argv, O_RDONLY)) < 0) {
				weprintf("open %s:", *argv);
				ret = 1;
				continue;
			}
			if (od(fd, *argv, (!*(argv + 1))) < 0)
				ret = 1;
			if (fd != 0)
				close(fd);
		}
	}

	ret |= fshut(stdout, "<stdout>") | fshut(stderr, "<stderr>");

	return ret;
}
