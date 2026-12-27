#include "quakedef.h"
#include "../screen/screen.h"

#define FRAMES 16384

extern int soundtime;

static short ring[FRAMES][2];
static long long start;
static int sent;

qboolean SNDDMA_Init(void)
{
	if (!sound_open())
		return false;
	shm = &sn;
	shm->channels = 2;
	shm->samples = FRAMES * 2;
	shm->submission_chunk = 1;
	shm->samplebits = 16;
	shm->speed = SOUND_RATE;
	shm->buffer = (unsigned char *)ring;
	start = sound_clock();
	return true;
}

int SNDDMA_GetDMAPos(void)
{
	shm->samplepos = (sound_clock() - start) % FRAMES * 2;
	return shm->samplepos;
}

void SNDDMA_Submit(void)
{
	if (sent < soundtime || sent > paintedtime)
		sent = soundtime;
	while (sent < paintedtime) {
		int at = sent % FRAMES, n = paintedtime - sent;
		if (n > FRAMES - at)
			n = FRAMES - at;
		sound_write(ring + at, n);
		sent += n;
	}
}

void SNDDMA_Shutdown(void)
{
}
