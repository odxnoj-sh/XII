#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../screen/screen.h"

static void apu_write(int reg, uint8_t value);
static uint8_t apu_status(void);

#include "agnes.c"

#define CPU_RATE 1789773
#define WIDTH 320

struct envelope { int start, level, divider, volume, constant, loop; };

struct pulse {
	struct envelope env;
	int duty, phase, period, timer, length, on;
	int sweep, sweep_period, sweep_negate, sweep_shift, sweep_reload, sweep_divider;
};

static struct pulse pulse[2];
static struct { int phase, period, timer, length, on, linear, reload, reload_flag, control; } triangle;
static struct { struct envelope env; int shift, mode, period, timer, length, on; } noise = { .shift = 1 };
static struct { int loop, period, timer, level, start, size, at, left, shift, bits; } dmc = { .period = 428, .bits = 8 };
static int five, step;
static uint64_t apu_now;
static agnes_t *nes;
static short samples[2048][2];
static int count;

static const uint8_t lengths[32] = {
	10, 254, 20, 2, 40, 4, 80, 6, 160, 8, 60, 10, 14, 12, 26, 14,
	12, 16, 24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30
};
static const short noise_periods[16] = { 4, 8, 16, 32, 64, 96, 128, 160, 202, 254, 380, 508, 762, 1016, 2034, 4068 };
static const short dmc_periods[16] = { 428, 380, 340, 320, 286, 254, 226, 214, 190, 160, 142, 128, 106, 84, 72, 54 };
static const uint8_t duties[4] = { 0x02, 0x06, 0x1e, 0xf9 };

static void envelope(struct envelope *e)
{
	if (e->start) {
		e->start = 0;
		e->level = 15;
		e->divider = e->volume;
	} else if (e->divider-- <= 0) {
		e->divider = e->volume;
		if (e->level)
			e->level--;
		else if (e->loop)
			e->level = 15;
	}
}

static int volume(const struct envelope *e)
{
	return e->constant ? e->volume : e->level;
}

static int target(const struct pulse *p)
{
	int change = p->period >> p->sweep_shift;
	return p->sweep_negate ? p->period - change - (p == pulse) : p->period + change;
}

static void quarter(void)
{
	envelope(&pulse[0].env);
	envelope(&pulse[1].env);
	envelope(&noise.env);
	if (triangle.reload_flag)
		triangle.linear = triangle.reload;
	else if (triangle.linear)
		triangle.linear--;
	if (!triangle.control)
		triangle.reload_flag = 0;
}

static void half(void)
{
	quarter();
	for (struct pulse *p = pulse; p < pulse + 2; p++) {
		if (p->length && !p->env.loop)
			p->length--;
		if (!p->sweep_divider && p->sweep && p->sweep_shift && p->period >= 8 && target(p) < 0x800)
			p->period = target(p) < 0 ? 0 : target(p);
		if (!p->sweep_divider || p->sweep_reload) {
			p->sweep_divider = p->sweep_period;
			p->sweep_reload = 0;
		} else
			p->sweep_divider--;
	}
	if (triangle.length && !triangle.control)
		triangle.length--;
	if (noise.length && !noise.env.loop)
		noise.length--;
}

static void clock_dmc(void)
{
	if (dmc.bits == 8) {
		dmc.bits = 0;
		dmc.shift = -1;
		if (dmc.left) {
			dmc.shift = cpu_read8(&nes->cpu, dmc.at);
			dmc.at = dmc.at == 0xffff ? 0x8000 : dmc.at + 1;
			if (!--dmc.left && dmc.loop) {
				dmc.at = dmc.start;
				dmc.left = dmc.size;
			}
		}
	}
	dmc.bits++;
	if (dmc.shift < 0)
		return;
	if (dmc.shift & 1)
		dmc.level += dmc.level <= 125 ? 2 : 0;
	else
		dmc.level -= dmc.level >= 2 ? 2 : 0;
	dmc.shift >>= 1;
}

static float output(void)
{
	int p = 0, t = triangle.phase < 16 ? 15 - triangle.phase : triangle.phase - 16;
	for (int i = 0; i < 2; i++)
		if (pulse[i].length && pulse[i].period >= 8 && target(pulse + i) < 0x800 && duties[pulse[i].duty] >> pulse[i].phase & 1)
			p += volume(&pulse[i].env);
	int n = noise.length && !(noise.shift & 1) ? volume(&noise.env) : 0;
	float rest = t / 8227.0f + n / 12241.0f + dmc.level / 22638.0f;
	return (p ? 95.88f / (8128.0f / p + 100) : 0) + (rest > 0 ? 159.79f / (1 / rest + 100) : 0);
}

static void cycle(void)
{
	static float sum, last, level, value;
	static int part, parts;
	step++;
	if (step == 7457 || step == 22371)
		quarter();
	else if (step == 14913 || step == (five ? 37281 : 29829))
		half();
	else if (step >= (five ? 37282 : 29830))
		step = 0;
	if (triangle.timer-- <= 0) {
		triangle.timer = triangle.period;
		if (triangle.length && triangle.linear && triangle.period >= 2)
			triangle.phase = (triangle.phase + 1) & 31;
	}
	if (dmc.timer-- <= 0) {
		dmc.timer = dmc.period - 1;
		clock_dmc();
	}
	if (noise.timer-- <= 0) {
		noise.timer = noise.period - 1;
		noise.shift |= ((noise.shift ^ noise.shift >> (noise.mode ? 6 : 1)) & 1) << 15;
		noise.shift >>= 1;
	}
	if (step & 1)
		for (struct pulse *p = pulse; p < pulse + 2; p++)
			if (p->timer-- <= 0) {
				p->timer = p->period;
				p->phase = (p->phase + 1) & 7;
			}
	if (!(step & 3))
		value = output();
	sum += value;
	parts++;
	part += SOUND_RATE;
	if (part < CPU_RATE)
		return;
	part -= CPU_RATE;
	level = level * 0.996f + sum / parts - last;
	last = sum / parts;
	sum = parts = 0;
	if (count < 2048) {
		samples[count][0] = samples[count][1] = level * 24000;
		count++;
	}
}

static void catch_up(void)
{
	for (; apu_now < nes->cpu.cycles; apu_now++)
		cycle();
}

static void set_envelope(struct envelope *e, uint8_t v)
{
	e->loop = v >> 5 & 1;
	e->constant = v >> 4 & 1;
	e->volume = v & 15;
}

static void apu_write(int reg, uint8_t v)
{
	struct pulse *p = pulse + (reg >> 2 & 1);
	catch_up();
	switch (reg & 31) {
	case 0: case 4:
		set_envelope(&p->env, v);
		p->duty = v >> 6;
		break;
	case 1: case 5:
		p->sweep = v >> 7;
		p->sweep_period = v >> 4 & 7;
		p->sweep_negate = v >> 3 & 1;
		p->sweep_shift = v & 7;
		p->sweep_reload = 1;
		break;
	case 2: case 6:
		p->period = (p->period & 0x700) | v;
		break;
	case 3: case 7:
		p->period = (p->period & 0xff) | (v & 7) << 8;
		if (p->on)
			p->length = lengths[v >> 3];
		p->env.start = 1;
		p->phase = 0;
		break;
	case 8:
		triangle.control = v >> 7;
		triangle.reload = v & 127;
		break;
	case 10:
		triangle.period = (triangle.period & 0x700) | v;
		break;
	case 11:
		triangle.period = (triangle.period & 0xff) | (v & 7) << 8;
		if (triangle.on)
			triangle.length = lengths[v >> 3];
		triangle.reload_flag = 1;
		break;
	case 12:
		set_envelope(&noise.env, v);
		break;
	case 14:
		noise.mode = v >> 7;
		noise.period = noise_periods[v & 15];
		break;
	case 15:
		if (noise.on)
			noise.length = lengths[v >> 3];
		noise.env.start = 1;
		break;
	case 16:
		dmc.loop = v >> 6 & 1;
		dmc.period = dmc_periods[v & 15];
		break;
	case 17:
		dmc.level = v & 127;
		break;
	case 18:
		dmc.start = 0xc000 + v * 64;
		break;
	case 19:
		dmc.size = v * 16 + 1;
		break;
	case 21:
		if (!(pulse[0].on = v & 1))
			pulse[0].length = 0;
		if (!(pulse[1].on = v >> 1 & 1))
			pulse[1].length = 0;
		if (!(triangle.on = v >> 2 & 1))
			triangle.length = 0;
		if (!(noise.on = v >> 3 & 1))
			noise.length = 0;
		if (!(v & 16))
			dmc.left = 0;
		else if (!dmc.left) {
			dmc.at = dmc.start;
			dmc.left = dmc.size;
		}
		break;
	case 23:
		five = v >> 7;
		step = 0;
		if (five)
			half();
		break;
	}
}

static uint8_t apu_status(void)
{
	catch_up();
	return !!pulse[0].length | !!pulse[1].length << 1 | !!triangle.length << 2 | !!noise.length << 3 | !!dmc.left << 4;
}

static void colours(void)
{
	unsigned char rgb[256][3] = { { 0 } };
	for (int i = 0; i < 64; i++) {
		rgb[i + 1][0] = g_colors[i].r;
		rgb[i + 1][1] = g_colors[i].g;
		rgb[i + 1][2] = g_colors[i].b;
	}
	screen_palette(rgb);
}

static void draw(void)
{
	static unsigned char out[AGNES_SCREEN_HEIGHT][WIDTH];
	for (int y = 0; y < AGNES_SCREEN_HEIGHT; y++)
		for (int x = 0; x < AGNES_SCREEN_WIDTH; x++)
			out[y][x + (WIDTH - AGNES_SCREEN_WIDTH) / 2] = (nes->ppu.screen_buffer[y * AGNES_SCREEN_WIDTH + x] & 63) + 1;
	screen_draw(out[0]);
}

static void keys(agnes_input_t *pad)
{
	int c;
	while ((c = screen_key())) {
		int down = !(c & SCREEN_UP);
		switch (c & 127) {
		case 0x01: exit(0);
		case 0x2d: pad->a = down; break;
		case 0x2c: pad->b = down; break;
		case 0x1c: pad->start = down; break;
		case 0x0e: pad->select = down; break;
		case 0x48: pad->up = down; break;
		case 0x50: pad->down = down; break;
		case 0x4b: pad->left = down; break;
		case 0x4d: pad->right = down; break;
		}
	}
	agnes_set_input(nes, pad, 0);
}

int main(int argc, char **argv)
{
	static unsigned char rom[1 << 21];
	agnes_input_t pad = { 0 };
	const char *path = argv[1];
#ifdef ROM
	path = ROM;
#else
	if (argc != 2) {
		fputs("usage: nes game.nes\narrows move, x is A, z is B, enter is start, backspace is select, escape leaves\n", stderr);
		return 2;
	}
#endif
	FILE *f = fopen(path, "rb");
	size_t size = f ? fread(rom, 1, sizeof(rom), f) : 0;
	if (!f) {
		perror(path);
		return 1;
	}
	nes = agnes_make();
	if (!nes || !agnes_load_ines_data(nes, rom, size)) {
		fprintf(stderr, "%s: not a NES game this program can run\n", path);
		return 1;
	}
	sound_open();
	screen_open(argv[0], WIDTH, AGNES_SCREEN_HEIGHT);
	colours();
	for (;;) {
		int room = sound_room();
		if (room <= 0) {
			nanosleep(&(struct timespec){ 0, 2000000 }, 0);
			continue;
		}
		keys(&pad);
		if (!agnes_next_frame(nes))
			return 1;
		catch_up();
		sound_write(samples, count);
		if (room - count < SOUND_RATE / 30)
			draw();
		count = 0;
	}
}
