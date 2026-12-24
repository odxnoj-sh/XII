#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "deh_str.h"
#include "i_sound.h"
#include "w_wad.h"
#include "z_zone.h"

#define RATE 48000
#define AHEAD (RATE / 15)
#define CHANNELS 16

static struct channel {
	const unsigned char *data;
	unsigned length, rate, left, right;
	unsigned long long at;
	int lump;
} channels[CHANNELS];

static int out = -1, prefix;
static long long written;

static long long played(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * (long long)RATE + t.tv_nsec * (long long)RATE / 1000000000;
}

void opl_mix(int *, int);
music_module_t DG_music_module;

static boolean start(boolean use_prefix)
{
	DG_music_module = music_opl_module;
	prefix = use_prefix;
	out = open("/dev/audio", O_WRONLY | O_NONBLOCK);
	if (out < 0)
		fprintf(stderr, "doom: /dev/audio: %s\n", strerror(errno));
	return out >= 0;
}

static void stop_channel(int i)
{
	if (channels[i].data)
		W_ReleaseLumpNum(channels[i].lump);
	channels[i].data = 0;
}

static void shutdown_sound(void)
{
	close(out);
}

static int lump(sfxinfo_t *sfx)
{
	char name[12];
	while (sfx->link)
		sfx = sfx->link;
	snprintf(name, sizeof(name), "%s%s", prefix ? "ds" : "", DEH_String(sfx->name));
	return W_GetNumForName(name);
}

static void params(int i, int volume, int sep)
{
	channels[i].left = volume * (254 - sep) / 127;
	channels[i].right = volume * sep / 127;
}

static int play(sfxinfo_t *sfx, int i, int volume, int sep)
{
	if (i < 0 || i >= CHANNELS)
		return -1;
	stop_channel(i);
	struct channel *c = channels + i;
	unsigned size = W_LumpLength(sfx->lumpnum);
	const unsigned char *p = W_CacheLumpNum(sfx->lumpnum, PU_STATIC);
	c->lump = sfx->lumpnum;
	unsigned length = size < 8 ? 0 : p[4] | p[5] << 8 | p[6] << 16 | (unsigned)p[7] << 24;
	if (size < 8 || p[0] != 3 || p[1] || length > size - 8 || length <= 32) {
		W_ReleaseLumpNum(sfx->lumpnum);
		return -1;
	}
	c->data = p + 24;
	c->length = length - 32;
	c->rate = p[2] | p[3] << 8;
	c->at = 0;
	params(i, volume, sep);
	return i;
}

static boolean playing(int i)
{
	return i >= 0 && i < CHANNELS && channels[i].data;
}

static void update(void)
{
	static short buffer[1024][2];
	static int mix[1024][2];
	long long now = played();
	if (written < now)
		written = now;
	while (written < now + AHEAD) {
		int n = now + AHEAD - written;
		if (n > 1024)
			n = 1024;
		memset(mix, 0, sizeof(mix));
		opl_mix(mix[0], n);
		for (int k = 0; k < n; k++) {
			int left = mix[k][0], right = mix[k][1];
			for (struct channel *c = channels; c < channels + CHANNELS; c++) {
				if (!c->data)
					continue;
				unsigned at = c->at / RATE, part = c->at % RATE;
				if (at + 1 >= c->length) {
					stop_channel(c - channels);
					continue;
				}
				int s = ((c->data[at] - 128) * (int)(RATE - part) + (c->data[at + 1] - 128) * (int)part) / (RATE / 64);
				left += s * (int)c->left / 128;
				right += s * (int)c->right / 128;
				c->at += c->rate;
			}
			buffer[k][0] = left > 32767 ? 32767 : left < -32768 ? -32768 : left;
			buffer[k][1] = right > 32767 ? 32767 : right < -32768 ? -32768 : right;
		}
		int done = write(out, buffer, n * 4);
		if (done <= 0)
			return;
		written += done / 4;
	}
}

static void cache(sfxinfo_t *sounds, int n)
{
	(void)sounds;
	(void)n;
}

static snddevice_t devices[] = { SNDDEVICE_SB };
sound_module_t DG_sound_module = {
	devices, 1, start, shutdown_sound, lump, update, params, play, stop_channel, playing, cache
};
int use_libsamplerate;
float libsamplerate_scale = 1;
