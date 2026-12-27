#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "doomgeneric.h"
#include "doomkeys.h"
#include "i_video.h"
#include "xii.h"
#include "../screen/screen.h"

#define DATA "/usr/local/share/freedoom-wad"

static const unsigned char keys[] = {
	0, 27, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', KEY_BACKSPACE, KEY_TAB,
	'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', KEY_ENTER, KEY_FIRE, 'a', 's',
	'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`', KEY_RSHIFT, '\\', 'z', 'x', 'c', 'v',
	'b', 'n', 'm', KEY_STRAFE_L, KEY_STRAFE_R, '/', KEY_RSHIFT, '*', KEY_LALT, KEY_USE, KEY_CAPSLOCK,
	KEY_F1, KEY_F2, KEY_F3, KEY_F4, KEY_F5, KEY_F6, KEY_F7, KEY_F8, KEY_F9, KEY_F10,
	KEY_NUMLOCK, KEY_SCRLCK, KEYP_7, KEYP_8, KEYP_9, KEYP_MINUS, KEYP_4, KEYP_5, KEYP_6,
	KEYP_PLUS, KEYP_1, KEYP_2, KEYP_3, KEYP_0, KEYP_PERIOD, 0, 0, 0, KEY_F11, KEY_F12
};

void DG_Init(void)
{
}

void DG_DrawFrame(void)
{
	static int opened;
	if (!opened)
		screen_open("doom", SCREENWIDTH, SCREENHEIGHT);
	opened = 1;
	if (palette_changed) {
		unsigned char rgb[256][3];
		for (int i = 0; i < 256; i++) {
			rgb[i][0] = colors[i].r;
			rgb[i][1] = colors[i].g;
			rgb[i][2] = colors[i].b;
		}
		screen_palette(rgb);
		palette_changed = false;
	}
	screen_draw(I_VideoBuffer);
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
	int c;
	while ((c = screen_key())) {
		unsigned code = c & 127;
		if (code >= sizeof(keys) || !keys[code])
			continue;
		*pressed = !(c & SCREEN_UP);
		*key = keys[code];
		return 1;
	}
	return 0;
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
