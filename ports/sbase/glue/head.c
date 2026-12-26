/* See LICENSE file for copyright and license details. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "util.h"

static int bytes;
static int allbut;

static void
head(FILE *fp, const char *fname, size_t n)
{
	char *buf = NULL;
	size_t i = 0, size = 0;
	ssize_t len;
	int c;

	if (bytes) {
		while (i++ < n && (c = getc(fp)) != EOF)
			putchar(c);
	} else {
		while (i < n && (len = getline(&buf, &size, fp)) > 0) {
			fwrite(buf, 1, len, stdout);
			i += (len && (buf[len - 1] == '\n'));
		}
		free(buf);
	}
	if (ferror(fp))
		eprintf("read %s:", fname);
}

static void
drop(FILE *fp, const char *fname, size_t n)
{
	char *buf = NULL, *p;
	size_t len = 0, size = 0, i;

	for (;;) {
		if (len == size)
			buf = erealloc(buf, size += BUFSIZ);
		if (!(i = fread(buf + len, 1, size - len, fp)))
			break;
		len += i;
	}
	if (ferror(fp))
		eprintf("read %s:", fname);
	if (bytes) {
		len -= MIN(len, n);
	} else {
		if (n && len && buf[len - 1] != '\n') {
			while (len && buf[len - 1] != '\n')
				len--;
			n--;
		}
		for (; n && len; n--)
			for (p = buf + len - 1, len = 0; p > buf; p--)
				if (p[-1] == '\n') {
					len = p - buf;
					break;
				}
	}
	fwrite(buf, 1, len, stdout);
	free(buf);
}

static void
usage(void)
{
	eprintf("usage: %s [-num | -n num | -c num] [file ...]\n", argv0);
}

int
main(int argc, char *argv[])
{
	size_t n = 10;
	FILE *fp;
	char *s;
	int ret = 0, newline = 0, many = 0;

	ARGBEGIN {
	case 'c':
	case 'n':
		bytes = ARGC() == 'c';
		s = EARGF(usage());
		allbut = *s == '-';
		n = estrtonum(s + allbut, 0, MIN(LLONG_MAX, SIZE_MAX));
		break;
	ARGNUM:
		n = ARGNUMF();
		break;
	default:
		usage();
	} ARGEND

	if (!argc) {
		(allbut ? drop : head)(stdin, "<stdin>", n);
	} else {
		many = argc > 1;
		for (newline = 0; *argv; argc--, argv++) {
			if (!strcmp(*argv, "-")) {
				*argv = "<stdin>";
				fp = stdin;
			} else if (!(fp = fopen(*argv, "r"))) {
				weprintf("fopen %s:", *argv);
				ret = 1;
				continue;
			}
			if (many) {
				if (newline)
					putchar('\n');
				printf("==> %s <==\n", *argv);
			}
			newline = 1;
			(allbut ? drop : head)(fp, *argv, n);
			if (fp != stdin && fshut(fp, *argv))
				ret = 1;
		}
	}

	ret |= fshut(stdin, "<stdin>") | fshut(stdout, "<stdout>");

	return ret;
}
