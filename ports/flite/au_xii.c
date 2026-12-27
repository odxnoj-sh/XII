#include <fcntl.h>
#include <unistd.h>
#include "cst_audio.h"

#define RATE 48000

static int out, phase, before;

cst_audiodev *audio_open_none(int sps, int channels, int fmt)
{
	cst_audiodev *ad;
	if (fmt != CST_AUDIO_LINEAR16 || sps <= 0 || sps > RATE || (channels != 1 && channels != 2))
		return 0;
	out = open("/dev/audio", O_WRONLY);
	if (out < 0) {
		perror("/dev/audio");
		return 0;
	}
	phase = before = 0;
	ad = cst_alloc(cst_audiodev, 1);
	ad->sps = ad->real_sps = sps;
	ad->channels = ad->real_channels = channels;
	ad->fmt = ad->real_fmt = fmt;
	return ad;
}

int audio_close_none(cst_audiodev *ad)
{
	if (ad) {
		close(out);
		cst_free(ad);
	}
	return 0;
}

static int send(const char *p, int size)
{
	while (size > 0) {
		int n = write(out, p, size);
		if (n <= 0)
			return -1;
		p += n;
		size -= n;
	}
	return 0;
}

int audio_write_none(cst_audiodev *ad, void *samples, int num_bytes)
{
	static short frames[1024][2];
	const short *in = samples;
	int have = 0, step = ad->channels;
	for (int i = 0; i + step <= num_bytes / 2; i += step) {
		for (; phase < RATE; phase += ad->sps) {
			frames[have][0] = frames[have][1] = before + (in[i] - before) * (long long)phase / RATE;
			if (++have == 1024) {
				if (send((char *)frames, sizeof(frames)))
					return -1;
				have = 0;
			}
		}
		phase -= RATE;
		before = in[i];
	}
	return send((char *)frames, have * 4) ? -1 : num_bytes;
}

int audio_drain_none(cst_audiodev *ad)
{
	(void)ad;
	return 0;
}

int audio_flush_none(cst_audiodev *ad)
{
	(void)ad;
	return 0;
}
