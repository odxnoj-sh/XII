#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>
#include "screen.h"

#define ALL_UP 255

static const char *program;
static int fb = -1, kbd = -1, window, width, height;
static struct termios terminal;
static unsigned char queue[64], held[256], shade[16][256], *out;
static int queued, taken, extended, releasing, mouse, part = -1, report[3], pointer[2];

static void fail(const char *s)
{
	if (fb >= 0)
		close(fb);
	fprintf(stderr, "%s: %s: %s\n", program, s, strerror(errno));
	exit(1);
}

static void send(const void *data, int size)
{
	const char *p = data;
	while (size > 0) {
		int n = write(1, p, size);
		if (n <= 0)
			exit(1);
		p += n;
		size -= n;
	}
}

static void leave(void)
{
	if (mouse)
		write(1, "\033[?1003l\033[?1006l", 16);
	if (window)
		write(1, "\033[?9002l", 8);
	tcsetattr(0, TCSAFLUSH, &terminal);
}

static int enter(void)
{
	struct pollfd input = { 0, POLLIN, 0 };
	struct termios raw;
	unsigned char c;
	if (tcgetattr(0, &terminal) || !isatty(1))
		return 0;
	raw = terminal;
	cfmakeraw(&raw);
	atexit(leave);
	tcsetattr(0, TCSAFLUSH, &raw);
	send("\033[?9002h", 8);
	while (!window && poll(&input, 1, 500) > 0 && read(0, &c, 1) == 1)
		window = c == ALL_UP;
	kbd = 0;
	return window;
}

void screen_mode(int w, int h)
{
	struct { unsigned width, height, flags; } mode = { w, h, 0 };
	width = w;
	height = h;
	if (window) {
		free(out);
		if (!(out = malloc(w * h)))
			fail("frame");
	} else if (write(fb, &mode, sizeof(mode)) != sizeof(mode))
		fail("/dev/fb");
}

void screen_open(const char *name, int w, int h)
{
	program = name;
	fb = open("/dev/fb", O_RDWR);
	if (fb < 0) {
		int error = errno;
		if (!enter()) {
			errno = error;
			fail("/dev/fb");
		}
	}
	screen_mode(w, h);
	if (window)
		return;
	kbd = open("/dev/kbd", O_RDWR | O_NONBLOCK);
	if (kbd < 0 || write(kbd, "1", 1) != 1)
		fail("/dev/kbd");
}

void screen_size(int *w, int *h)
{
	struct winsize size;
	unsigned info[4];
	if (window && !ioctl(1, TIOCGWINSZ, &size)) {
		*w = size.ws_xpixel;
		*h = size.ws_ypixel;
	} else if (!window && read(fb, info, sizeof(info)) == sizeof(info)) {
		*w = info[0];
		*h = info[1];
	}
}

void screen_palette(unsigned char rgb[256][3])
{
	static const unsigned char bayer[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
	struct { unsigned magic; unsigned char rgb[256][3]; } p = { 0x50414c31, { { 0 } } };
	if (window) {
		for (int i = 0; i < 16; i++) {
			int more = bayer[i] * 255 + 127;
			for (int c = 0; c < 256; c++)
				shade[i][c] = (rgb[c][0] * 80 + more) / 4080 * 36 + (rgb[c][1] * 80 + more) / 4080 * 6 + (rgb[c][2] * 80 + more) / 4080;
		}
		return;
	}
	memcpy(p.rgb, rgb, sizeof(p.rgb));
	if (write(fb, &p, sizeof(p)) != sizeof(p))
		fail("palette");
}

void screen_draw(const unsigned char *pixels)
{
	char head[40];
	if (window) {
		for (int y = 0; y < height; y++)
			for (int x = 0; x < width; x++)
				out[y * width + x] = shade[y % 4 * 4 + x % 4][pixels[y * width + x]];
		send(head, snprintf(head, sizeof(head), "\033]frame;%d;%d\007", width, height));
		send(out, width * height);
	} else if (write(fb, pixels, width * height) != width * height)
		fail("/dev/fb");
}

void screen_mouse(void)
{
	mouse = window;
	if (mouse)
		send("\033[?1003h\033[?1006h", 16);
}

void screen_pointer(int *x, int *y)
{
	*x = pointer[0];
	*y = pointer[1];
}

static int reported(int c)
{
	if (c >= '0' && c <= '9')
		report[part] = report[part] % 10000 * 10 + c - '0';
	else if (c == ';' && part < 2)
		part++;
	else if (c == 'M' || c == 'm') {
		part = -1;
		pointer[0] = report[1] - 1;
		pointer[1] = report[2] - 1;
		return SCREEN_MOUSE | (report[0] & 127) | (c == 'm' ? SCREEN_UP : 0);
	} else if (c != '[' && c != '<')
		part = -1;
	return 0;
}

int screen_key(void)
{
	struct pollfd input = { kbd, POLLIN, 0 };
	for (;;) {
		for (int k = 1; releasing && k < 256; k++)
			if (held[k]) {
				held[k] = 0;
				return k | SCREEN_UP;
			}
		releasing = 0;
		if (taken == queued) {
			taken = 0;
			queued = kbd < 0 || poll(&input, 1, 0) <= 0 ? 0 : read(kbd, queue, sizeof(queue));
			if (queued <= 0) {
				queued = 0;
				return 0;
			}
		}
		int c = queue[taken++], k;
		if (mouse && c == '\033') {
			memset(report, 0, sizeof(report));
			part = 0;
			continue;
		}
		if (part >= 0) {
			if ((k = reported(c)))
				return k;
			if (part >= 0)
				continue;
		}
		if (window && c == ALL_UP) {
			releasing = 1;
			continue;
		}
		if (c == 0xe0) {
			extended = SCREEN_EXTENDED;
			continue;
		}
		k = (c & 127) | extended;
		extended = 0;
		if (k == (SCREEN_EXTENDED | 0x2a) || !k)
			continue;
		held[k] = !(c & 128);
		return held[k] ? k : k | SCREEN_UP;
	}
}
