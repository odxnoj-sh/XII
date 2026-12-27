#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "minigb_apu.h"
#include "../screen/screen.h"

static struct minigb_apu_ctx apu;

static uint8_t audio_read(uint16_t at)
{
	return minigb_apu_audio_read(&apu, at);
}

static void audio_write(uint16_t at, uint8_t v)
{
	minigb_apu_audio_write(&apu, at, v);
}

#define ENABLE_SOUND 1
#include "peanut_gb.h"

static struct gb_s gb;
static unsigned char rom[1 << 23], ram[1 << 17], out[LCD_HEIGHT * 2][LCD_WIDTH * 2];
static size_t size, saved;
static char save[256];

static uint8_t rom_read(struct gb_s *g, const uint_fast32_t at)
{
	(void)g;
	return at < size ? rom[at] : 0xff;
}

static uint8_t ram_read(struct gb_s *g, const uint_fast32_t at)
{
	(void)g;
	return at < sizeof(ram) ? ram[at] : 0xff;
}

static void ram_write(struct gb_s *g, const uint_fast32_t at, const uint8_t v)
{
	(void)g;
	if (at < sizeof(ram))
		ram[at] = v;
}

static void failed(struct gb_s *g, const enum gb_error_e error, const uint16_t at)
{
	(void)g;
	fprintf(stderr, "game stopped: error %d at %04x\r\n", error, at);
	exit(1);
}

static void line(struct gb_s *g, const uint8_t *pixels, const uint_fast8_t y)
{
	(void)g;
	for (int x = 0; x < LCD_WIDTH; x++)
		out[y * 2][x * 2] = out[y * 2][x * 2 + 1] = pixels[x] & 3;
	memcpy(out[y * 2 + 1], out[y * 2], sizeof(out[0]));
}

static void keep(void)
{
	FILE *f = saved ? fopen(save, "wb") : 0;
	if (!f)
		return;
	if (fwrite(ram, 1, saved, f) != saved || fclose(f))
		perror(save);
}

static void keys(void)
{
	int c;
	while ((c = screen_key())) {
		int bit = 0;
		switch (c & 127) {
		case 0x01: exit(0);
		case 0x2d: bit = JOYPAD_A; break;
		case 0x2c: bit = JOYPAD_B; break;
		case 0x1c: bit = JOYPAD_START; break;
		case 0x0e: bit = JOYPAD_SELECT; break;
		case 0x48: bit = JOYPAD_UP; break;
		case 0x50: bit = JOYPAD_DOWN; break;
		case 0x4b: bit = JOYPAD_LEFT; break;
		case 0x4d: bit = JOYPAD_RIGHT; break;
		}
		if (c & SCREEN_UP)
			gb.direct.joypad |= bit;
		else
			gb.direct.joypad &= ~bit;
	}
}

int main(int argc, char **argv)
{
	static const unsigned char greys[4] = { 238, 170, 85, 17 };
	static short samples[1024][2];
	unsigned char rgb[256][3] = { { 0 } };
	const char *path = argv[1];
#ifdef ROM
	path = ROM;
	snprintf(save, sizeof(save), "%s/.%s.sav", getenv("HOME") ? getenv("HOME") : ".", ROM + 1);
#else
	if (argc != 2) {
		fputs("usage: gb game.gb\narrows move, x is A, z is B, enter is start, backspace is select, escape leaves\n", stderr);
		return 2;
	}
	if (snprintf(save, sizeof(save), "%s.sav", path) >= (int)sizeof(save)) {
		fputs("gb: name too long\n", stderr);
		return 1;
	}
#endif
	FILE *f = fopen(path, "rb");
	if (!f) {
		perror(path);
		return 1;
	}
	size = fread(rom, 1, sizeof(rom), f);
	fclose(f);
	if (size < 0x150 || gb_init(&gb, rom_read, ram_read, ram_write, failed, 0) != GB_INIT_NO_ERROR) {
		fprintf(stderr, "%s: not a Game Boy game this program can run\n", path);
		return 1;
	}
	saved = gb_get_save_size(&gb);
	if (saved > sizeof(ram))
		saved = sizeof(ram);
	if (saved && (f = fopen(save, "rb"))) {
		fread(ram, 1, saved, f);
		fclose(f);
	}
	atexit(keep);
	minigb_apu_audio_init(&apu);
	gb_init_lcd(&gb, line);
	sound_open();
	screen_open(argv[0], LCD_WIDTH * 2, LCD_HEIGHT * 2);
	for (int i = 0; i < 4; i++)
		memset(rgb[i], greys[i], 3);
	screen_palette(rgb);
	for (;;) {
		int room = sound_room();
		if (room <= 0) {
			nanosleep(&(struct timespec){ 0, 2000000 }, 0);
			continue;
		}
		keys();
		gb_run_frame(&gb);
		minigb_apu_audio_callback(&apu, samples[0]);
		sound_write(samples, AUDIO_SAMPLES);
		if (room - (int)AUDIO_SAMPLES < SOUND_RATE / 30)
			screen_draw(out[0]);
	}
}
