/* See LICENSE file for copyright and license details. */
#include <errno.h>
#include <stdlib.h>
#include <time.h>

#include "util.h"

static void
usage(void)
{
	eprintf("usage: %s num[smhd] ...\n", argv0);
}

int
main(int argc, char *argv[])
{
	struct timespec t;
	double seconds = 0, n;
	char *end;

	ARGBEGIN {
	default:
		usage();
	} ARGEND

	if (!argc)
		usage();

	for (; *argv; argv++) {
		n = strtod(*argv, &end);
		if (end == *argv || !(n >= 0))
			eprintf("invalid time %s\n", *argv);
		switch (*end) {
		case 'd':
			n *= 24;
		case 'h':
			n *= 60;
		case 'm':
			n *= 60;
		case 's':
			end++;
		}
		if (*end)
			eprintf("invalid time %s\n", *argv);
		seconds += n;
	}
	if (seconds > INT_MAX)
		seconds = INT_MAX;
	t.tv_sec = seconds;
	t.tv_nsec = (seconds - t.tv_sec) * 1e9;
	while (nanosleep(&t, &t) < 0)
		if (errno != EINTR)
			eprintf("nanosleep:");

	return 0;
}
