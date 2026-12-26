/* See LICENSE file for copyright and license details. */
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "util.h"

static int bflag;
static int eflag;
static int nflag;
static int sflag;
static int tflag;
static int vflag;

static int
show(int fd, const char *name)
{
	static unsigned long line;
	static int last = '\n', empty;
	char buf[BUFSIZ];
	ssize_t n, i;
	int c;

	while ((n = read(fd, buf, sizeof(buf))) > 0) {
		for (i = 0; i < n; i++) {
			c = (unsigned char)buf[i];
			if (last == '\n') {
				if (c == '\n' && sflag && empty)
					continue;
				empty = c == '\n';
				if (bflag ? c != '\n' : nflag)
					printf("%6lu\t", ++line);
			}
			last = c;
			if (c == '\n') {
				if (eflag)
					putchar('$');
			} else if (c == '\t') {
				if (tflag) {
					putchar('^');
					c = 'I';
				}
			} else if (vflag) {
				if (c >= 128) {
					fputs("M-", stdout);
					c -= 128;
				}
				if (c < 32 || c == 127) {
					putchar('^');
					c ^= 64;
				}
			}
			putchar(c);
		}
		if (fflush(stdout)) {
			weprintf("write <stdout>:");
			return -2;
		}
	}
	if (n < 0) {
		weprintf("read %s:", name);
		return -1;
	}
	return 0;
}

static void
usage(void)
{
	eprintf("usage: %s [-AbEensTtuv] [file ...]\n", argv0);
}

int
main(int argc, char *argv[])
{
	int fd, ret = 0, plain;

	ARGBEGIN {
	case 'A':
		vflag = eflag = tflag = 1;
		break;
	case 'b':
		bflag = 1;
		break;
	case 'e':
		vflag = 1;
	case 'E':
		eflag = 1;
		break;
	case 'n':
		nflag = 1;
		break;
	case 's':
		sflag = 1;
		break;
	case 't':
		vflag = 1;
	case 'T':
		tflag = 1;
		break;
	case 'u':
		break;
	case 'v':
		vflag = 1;
		break;
	default:
		usage();
	} ARGEND

	plain = !(bflag | eflag | nflag | sflag | tflag | vflag);
	if (!argc) {
		if ((plain ? concat(0, "<stdin>", 1, "<stdout>") : show(0, "<stdin>")) < 0)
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
			switch (plain ? concat(fd, *argv, 1, "<stdout>") : show(fd, *argv)) {
			case -1:
				ret = 1;
				break;
			case -2:
				return 1;  /* exit on write error */
			}
			if (fd != 0)
				close(fd);
		}
	}

	return ret;
}
