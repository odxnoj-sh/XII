#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_STDIO
#define DR_FLAC_NO_OGG
#include "dr_flac.h"
#define DR_MP3_IMPLEMENTATION
#define DR_MP3_NO_STDIO
#include "dr_mp3.h"
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#include "stb_vorbis.c"

static unsigned char *file;
static drflac *flac;
static drmp3 mp3;
static stb_vorbis *vorbis;
static unsigned channels;

static void finish(void)
{
	if (flac)
		drflac_close(flac);
	else if (vorbis)
		stb_vorbis_close(vorbis);
	else
		drmp3_uninit(&mp3);
	flac = 0;
	vorbis = 0;
	free(file);
}

const char *decode_open(const void *head, int have, int fd, unsigned *count, unsigned *rate)
{
	size_t size = have, room = 1 << 20;
	ssize_t n;
	if (!(file = malloc(room)))
		return "out of memory";
	memcpy(file, head, have);
	while ((n = read(fd, file + size, room - size)) > 0) {
		if ((size += n) < room)
			continue;
		unsigned char *more = realloc(file, room *= 2);
		if (!more) {
			free(file);
			return "out of memory";
		}
		file = more;
	}
	if (size > 4 && !memcmp(file, "fLaC", 4)) {
		if ((flac = drflac_open_memory(file, size, 0))) {
			*count = channels = flac->channels;
			*rate = flac->sampleRate;
			return 0;
		}
	} else if (size > 4 && !memcmp(file, "OggS", 4)) {
		if (size <= 0x7fffffff && (vorbis = stb_vorbis_open_memory(file, size, 0, 0))) {
			*count = channels = vorbis->channels;
			*rate = vorbis->sample_rate;
			return 0;
		}
	} else if (size > 4 && (!memcmp(file, "ID3", 3) || (file[0] == 0xff && file[1] >= 0xe0))) {
		if (drmp3_init_memory(&mp3, file, size, 0)) {
			*count = channels = mp3.channels;
			*rate = mp3.sampleRate;
			return 0;
		}
	}
	free(file);
	return "not a sound file";
}

int decode_read(short *out, int size)
{
	int frames = size / 2 / channels, got;
	if (flac)
		got = drflac_read_pcm_frames_s16(flac, frames, out);
	else if (vorbis)
		got = stb_vorbis_get_samples_short_interleaved(vorbis, channels, out, frames * channels);
	else
		got = drmp3_read_pcm_frames_s16(&mp3, frames, out);
	if (got <= 0)
		finish();
	return got * channels * 2;
}
