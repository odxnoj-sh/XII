#include "u.h"

#define RATE 48000
static uchar buf[4096];

static int header(int out, uint size)
{
	uint h[11] = { 0x46464952, size + 36, 0x45564157, 0x20746d66, 16, 2 << 16 | 1, RATE, RATE * 4, 16 << 16 | 4, 0x61746164, size };
	return send(out, (char *)h, sizeof(h));
}

int main(int ac, char **av)
{
	uint left = ~0u, size = 0, saved = 0;
	int first = 1;
	if (ac == 4 && eq(av[1], "-t")) {
		int seconds = integer(av[2]);
		first = seconds > 0 && seconds < 20000 ? 3 : ac;
		left = seconds * RATE * 4;
	}
	if (first != ac - 1) {
		put(2, "usage: record [-t seconds] file.wav\n");
		return 2;
	}
	int in = open("/dev/mic", RD);
	if (in < 0) {
		put(2, in == -16 ? "record: microphone busy\n" : "record: no microphone\n");
		return 1;
	}
	int out = open(av[first], WR | CREATE | TRUNC);
	if (out < 0 || header(out, 0) < 0) {
		put(2, "record: cannot write ");
		put(2, av[first]);
		put(2, "\n");
		return 1;
	}
	while (left) {
		int n = read(in, buf, left < sizeof(buf) ? left : sizeof(buf));
		if (n <= 0 || send(out, buf, n) < 0) {
			put(2, n <= 0 ? "record: read failed\n" : "record: write failed\n");
			return 1;
		}
		left -= n;
		size += n;
		if ((size - saved >= RATE * 4 || !left) && S(LSEEK, out, 0, 0) >= 0) {
			if (header(out, size) < 0 || S(LSEEK, out, 0, 2) < 0)
				return 1;
			saved = size;
		}
	}
	return 0;
}
