#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#include "doomgeneric.h"
#include "doomkeys.h"
#include "i_video.h"
#include "xii.h"

#define DATA "/usr/local/share/freedoom-wad"

#define ALL_UP 255

static int fb = -1, kbd = -1, window;
static struct termios terminal;
static unsigned char queue[64], held[256], shade[16][256];
static int queued, taken, extended, releasing;

static const unsigned char keys[] = {
	0, 27, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', KEY_BACKSPACE, KEY_TAB,
	'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', KEY_ENTER, KEY_FIRE, 'a', 's',
	'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`', KEY_RSHIFT, '\\', 'z', 'x', 'c', 'v',
	'b', 'n', 'm', KEY_STRAFE_L, KEY_STRAFE_R, '/', KEY_RSHIFT, '*', KEY_LALT, KEY_USE, KEY_CAPSLOCK,
	KEY_F1, KEY_F2, KEY_F3, KEY_F4, KEY_F5, KEY_F6, KEY_F7, KEY_F8, KEY_F9, KEY_F10,
	KEY_NUMLOCK, KEY_SCRLCK, KEYP_7, KEYP_8, KEYP_9, KEYP_MINUS, KEYP_4, KEYP_5, KEYP_6,
	KEYP_PLUS, KEYP_1, KEYP_2, KEYP_3, KEYP_0, KEYP_PERIOD, 0, 0, 0, KEY_F11, KEY_F12
};

static void fail(const char *s)
{
	if (fb >= 0)
		close(fb);
	fprintf(stderr, "doom: %s: %s\n", s, strerror(errno));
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

static void shades(void)
{
	static const unsigned char bayer[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
	for (int i = 0; i < 16; i++) {
		int more = bayer[i] * 255 + 127;
		for (int c = 0; c < 256; c++)
			shade[i][c] = (colors[c].r * 80 + more) / 4080 * 36 + (colors[c].g * 80 + more) / 4080 * 6 + (colors[c].b * 80 + more) / 4080;
	}
}

static void frame(void)
{
	static unsigned char out[SCREENWIDTH * SCREENHEIGHT];
	if (palette_changed)
		shades();
	palette_changed = false;
	for (int i = 0; i < SCREENWIDTH * SCREENHEIGHT; i++)
		out[i] = shade[i / SCREENWIDTH % 4 * 4 + i % 4][I_VideoBuffer[i]];
	send("\033]frame;320;200\007", 16);
	send(out, sizeof(out));
}

static void display(void)
{
	struct { unsigned width, height, flags; } mode = { DOOMGENERIC_RESX, DOOMGENERIC_RESY, 0 };
	fb = open("/dev/fb", O_RDWR);
	if (fb < 0 && errno != EACCES && enter())
		return;
	if (fb < 0 || write(fb, &mode, sizeof(mode)) != sizeof(mode))
		fail("/dev/fb");
	kbd = open("/dev/kbd", O_RDWR | O_NONBLOCK);
	if (kbd < 0 || write(kbd, "1", 1) != 1)
		fail("/dev/kbd");
}

void DG_Init(void)
{
}

void DG_DrawFrame(void)
{
	if (fb < 0 && !window)
		display();
	if (window) {
		frame();
		return;
	}
	if (palette_changed) {
		struct { unsigned magic; unsigned char rgb[256][3]; } p;
		p.magic = 0x50414c31;
		for (int i = 0; i < 256; i++) {
			p.rgb[i][0] = colors[i].r;
			p.rgb[i][1] = colors[i].g;
			p.rgb[i][2] = colors[i].b;
		}
		if (write(fb, &p, sizeof(p)) != sizeof(p))
			fail("palette");
		palette_changed = false;
	}
	if (write(fb, DG_ScreenBuffer, DOOMGENERIC_RESX * DOOMGENERIC_RESY) != DOOMGENERIC_RESX * DOOMGENERIC_RESY)
		fail("/dev/fb");
}

void DG_SleepMs(uint32_t ms)
{
	struct timespec t = { ms / 1000, ms % 1000 * 1000000 };
	nanosleep(&t, 0);
}

uint32_t DG_GetTicksMs(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

int DG_GetKey(int *pressed, unsigned char *key)
{
	struct pollfd input = { kbd, POLLIN, 0 };
	for (;;) {
		for (int k = 1; releasing && k < 256; k++)
			if (held[k]) {
				*pressed = held[k] = 0;
				*key = k;
				return 1;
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
		int c = queue[taken++], code = c & 127;
		if (window && c == ALL_UP) {
			releasing = 1;
			continue;
		}
		if (c == 0xe0) {
			extended = 1;
			continue;
		}
		int k = code < (int)sizeof(keys) ? keys[code] : 0;
		if (extended && code == 0x35)
			k = '/';
		else if (extended && code == 0x2a)
			k = 0;
		extended = 0;
		if (!k)
			continue;
		*pressed = held[k] = !(c & 128);
		*key = k;
		return 1;
	}
}

void DG_SetWindowTitle(const char *title)
{
	(void)title;
}

int main(int argc, char **argv)
{
	char *args[33];
	int iwad = 0;
	if (argc > 29) {
		fputs("doom: too many arguments\n", stderr);
		return 2;
	}
	for (int i = 0; i < argc; i++) {
		args[i] = argv[i];
		iwad |= !strcmp(argv[i], "-iwad");
	}
	if (!iwad && !access(DATA, R_OK)) {
		args[argc++] = "-iwad";
		args[argc++] = DATA;
	}
	args[argc] = 0;
	doomgeneric_Create(argc, args);
	for (;;)
		doomgeneric_Tick();
}
