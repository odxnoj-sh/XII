#include <fcntl.h>
#include <time.h>
#include <unistd.h>
#include "screen.h"

#define AHEAD (SOUND_RATE / 15)

static int out = -1;
static long long written;

long long sound_clock(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * (long long)SOUND_RATE + t.tv_nsec * (long long)SOUND_RATE / 1000000000;
}

int sound_open(void)
{
	out = open("/dev/audio", O_WRONLY | O_NONBLOCK);
	return out >= 0;
}

int sound_room(void)
{
	long long now = sound_clock();
	if (written < now)
		written = now;
	return now + AHEAD - written;
}

void sound_write(short (*samples)[2], int count)
{
	if (out >= 0)
		write(out, samples, count * 4);
	written += count;
}
