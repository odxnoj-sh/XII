#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#include "quakedef.h"
#include "quakegeneric.h"
#include "../screen/screen.h"

static const unsigned char keys[] = {
	0, K_ESCAPE, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', K_BACKSPACE, K_TAB,
	'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', K_ENTER, K_CTRL, 'a', 's',
	'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`', K_SHIFT, '\\', 'z', 'x', 'c', 'v',
	'b', 'n', 'm', ',', '.', '/', K_SHIFT, '*', K_ALT, K_SPACE, 0,
	K_F1, K_F2, K_F3, K_F4, K_F5, K_F6, K_F7, K_F8, K_F9, K_F10,
	0, 0, K_HOME, K_UPARROW, K_PGUP, '-', K_LEFTARROW, '5', K_RIGHTARROW,
	'+', K_END, K_DOWNARROW, K_PGDN, K_INS, K_DEL, 0, 0, 0, K_F11, K_F12
};

double Sys_FloatTime(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec / 1e9;
}

void QG_Init(void)
{
	screen_open("quake", QUAKEGENERIC_RES_X, QUAKEGENERIC_RES_Y);
}

void QG_Quit(void)
{
}

void QG_DrawFrame(void *pixels)
{
	screen_draw(pixels);
}

void QG_SetPalette(unsigned char palette[768])
{
	screen_palette((unsigned char (*)[3])palette);
}

int QG_GetKey(int *down, int *key)
{
	int c;
	while ((c = screen_key())) {
		unsigned code = c & 127;
		if (code >= sizeof(keys) || !keys[code])
			continue;
		*down = !(c & SCREEN_UP);
		*key = keys[code];
		return 1;
	}
	return 0;
}

void QG_GetMouseMove(int *x, int *y)
{
	*x = *y = 0;
}

void QG_GetJoyAxes(float *axes)
{
	memset(axes, 0, QUAKEGENERIC_JOY_MAX_AXES * sizeof(*axes));
}

int main(int argc, char **argv)
{
	static char base[100], game[110];
	char *args[34] = { argv[0], "-basedir", base };
	int count = 3;
	double before, now;
	if (snprintf(base, sizeof(base), "%s/.quake", getenv("HOME") ? getenv("HOME") : ".") >= (int)sizeof(base) || argc > 30) {
		fputs("quake: arguments too long\n", stderr);
		return 2;
	}
	snprintf(game, sizeof(game), "%s/id1", base);
	mkdir(base, 0755);
	mkdir(game, 0755);
	for (int i = 1; i < argc; i++)
		args[count++] = argv[i];
	QG_Create(count, args);
	for (before = Sys_FloatTime();; before = now) {
		now = Sys_FloatTime();
		if (now - before < 1.0 / 72)
			nanosleep(&(struct timespec){ 0, (1.0 / 72 - (now - before)) * 1e9 }, 0);
		now = Sys_FloatTime();
		QG_Tick(now - before);
	}
}
