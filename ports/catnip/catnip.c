#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/audio_fifo.h>
#include <libavutil/fifo.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
#include "../screen/screen.h"
#include "../../user/httpurl.h"
#include "../../font/unicode.h"

#define NEAR (1 << 20)
#define FRAMES 4
#define DEVICE (12288.0 / SOUND_RATE)
#define SLACK 0.05
#define TRIES 5
#define HOPS 6
#define KNOWN "https://yt.chocolatemoo53.com"
#define STEP 5
#define REST 0.2
#define LETTER 12
#define TALL 28
#define WEIGHT(p) ((p)->size + 512)
#define EACH(s) for (struct source *s = sources; s < sources + count; s++)

enum { SOUND, PICTURE };
enum { BACK, PAUSE, ON, LINE, SPOTS };

static struct source {
	int fd, to, left, idle, asked, hops, tries, room, queued, finished;
	pid_t pid;
	int64_t at, size;
	double reached;
	char *url, place[8192];
	AVFormatContext *file;
} sources[2] = { { .fd = -1, .to = -1, .room = 32 << 20 }, { .fd = -1, .to = -1, .room = 8 << 20 } };
static int count = 1;
static struct track {
	struct source *from;
	AVStream *stream;
	AVCodecContext *codec;
	AVFifo *packets;
	int at, behind, ended;
} tracks[2];
static struct { int from, to; } spots[SPOTS];
static char problem[256], head[16384];
static AVFifo *frames;
static AVFrame *shown, *rgb;
static AVAudioFifo *pcm;
static SwrContext *mixer;
static SwsContext *scaler;
static unsigned char *pixels, level[3][16][256];
static int width, height, device = -1, volume = 100, cold = 1, opened, early, barred, paused, started, leaving;
static double begin = 1e9, length, from, heard, busy, sounded, patience = 2, silence = 20, target = -1, aim = -1, touched = -3, pressed;
extern const unsigned char _binary_build_whisker_start[];

static double now(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec / 1e9;
}

static double position(void)
{
	return fmax(heard - fmax(busy - now(), 0), from);
}

static void hangup(struct source *s)
{
	if (s->pid) {
		kill(s->pid, SIGKILL);
		waitpid(s->pid, 0, 0);
		close(s->to);
		close(s->fd);
	}
	s->pid = s->left = s->idle = s->asked = 0;
	s->fd = s->to = -1;
}

static int tick(void);

static int ready(struct source *s, int wait)
{
	struct pollfd p = { s->fd, POLLIN, 0 };
	double until = now() + silence;
	int working = 0;
	while (!poll(&p, 1, working ? 0 : wait)) {
		if (!wait || (s->url && now() > until))
			return 0;
		working = tick();
		if (leaving || target >= 0)
			return 0;
	}
	return 1;
}

static int gather(struct source *s, void *to, int n)
{
	if (s->fd < 0 || !ready(s, 10))
		return -1;
	for (int got = 0, k; got < n; got += k)
		if ((k = read(s->fd, (char *)to + got, n - got)) <= 0)
			return -1;
	return 0;
}

static int frame(struct source *s)
{
	while (!s->left) {
		int n;
		if (s->idle || gather(s, &n, sizeof(n)) < 0)
			return -1;
		if (n < 0 && n > -(int)sizeof(problem) && !gather(s, problem, -n))
			problem[-n] = 0;
		s->idle = n <= 0;
		s->left = FFMAX(n, 0);
	}
	return 0;
}

static int call(struct source *s, int64_t at)
{
	static char *args[] = { "/bin/httpsget", "-k", 0 };
	char range[64];
	int down[2], up[2];
	if (!s->idle) {
		hangup(s);
		if (leaving || pipe(down))
			return -1;
		if (pipe(up)) {
			close(down[0]);
			close(down[1]);
			return -1;
		}
		fcntl(down[1], F_SETFD, FD_CLOEXEC);
		fcntl(up[0], F_SETFD, FD_CLOEXEC);
		s->pid = vfork();
		if (!s->pid) {
			dup2(down[0], 0);
			dup2(up[1], 1);
			close(down[0]);
			close(up[1]);
			execv(args[0], args);
			_exit(127);
		}
		close(down[0]);
		close(up[1]);
		s->to = down[1];
		s->fd = up[0];
	}
	s->idle = 0;
	snprintf(range, sizeof(range), at < 0 ? "\n\n" : "\nRange: bytes=%lld-\n\n", (long long)at);
	write(s->to, s->url, strlen(s->url));
	write(s->to, range, strlen(range));
	return 0;
}

static int answer(struct source *s, int64_t at)
{
	char next[8192], *line;
	int code, n = 0;
	do {
		if (n == sizeof(head) - 1 || frame(s) < 0 || gather(s, head + n, 1) < 0)
			return -1;
		s->left--;
		head[++n] = 0;
	} while (n < 4 || strcmp(head + n - 4, "\r\n\r\n"));
	code = atoi(head + 9);
	if (code / 100 == 3 && s->hops-- && (line = strcasestr(head, "\r\nLocation:"))) {
		line += strspn(line + 11, " ") + 11;
		line[strcspn(line, "\r")] = 0;
		if (httpredirect(next, sizeof(next), s->url, line) >= 0 && (strncmp(s->url, "https:", 6) || !strncmp(next, "https:", 6))) {
			s->url = strcpy(s->place, next);
			return call(s, at) < 0 ? -1 : 1;
		}
	}
	if ((line = strcasestr(head, "\r\nContent-Range: bytes ")))
		line = strchr(line, '/');
	if (code / 100 != 2 || (at > 0 && !line)) {
		snprintf(problem, sizeof(problem), "the server answers %d", code);
		return -1;
	}
	if (line)
		s->size = strtoll(line + 1, 0, 10);
	s->at = FFMAX(at, 0);
	return 0;
}

static int settle(struct source *s, int64_t at)
{
	int more = 1;
	while (more > 0)
		more = answer(s, at);
	s->asked = 0;
	if (more)
		hangup(s);
	return more;
}

static int dial(struct source *s, int64_t at)
{
	s->hops = HOPS;
	return call(s, at) < 0 ? -1 : settle(s, at);
}

static int reach(void)
{
	int more[2] = { 0 }, bad = 0;
	EACH(s) {
		s->hops = HOPS;
		s->size = 0;
		more[s - sources] = call(s, 0) < 0 ? -1 : 1;
	}
	while (more[0] > 0 || more[1] > 0)
		EACH(s)
			if (more[s - sources] > 0)
				more[s - sources] = answer(s, 0);
	EACH(s)
		bad |= more[s - sources];
	return bad;
}

static int pull(void *from, uint8_t *to, int n)
{
	struct source *s = from;
	while (s->tries <= TRIES && (!s->size || s->at < s->size)) {
		int got = 0;
		if (s->asked && early)
			return AVERROR_EXIT;
		if ((!s->asked || !settle(s, s->at)) && (!s->url || !frame(s)) && ready(s, 10))
			got = read(s->fd, to, s->url ? FFMIN(n, s->left) : n);
		if (got > 0) {
			if (s->url)
				s->left -= got;
			s->at += got;
			s->tries = 0;
			return got;
		}
		for (double until = now() + s->tries; s->tries && now() < until && !leaving && target < 0; )
			if (!tick())
				poll(0, 0, 10);
		if (leaving || target >= 0)
			return AVERROR_EXIT;
		if (!s->url || s->at >= s->size) {
			s->size = s->at;
			break;
		}
		s->tries++;
		dial(s, s->at);
	}
	return AVERROR_EOF;
}

static int64_t turn(void *from, int64_t to, int whence)
{
	struct source *s = from;
	uint8_t waste[4096];
	if (whence == AVSEEK_SIZE)
		return s->size > 0 ? s->size : AVERROR(ENOSYS);
	if (leaving || target >= 0 || (s->asked && early))
		return AVERROR_EXIT;
	if (whence == SEEK_CUR)
		to += s->at;
	if (whence == SEEK_END)
		to += s->size;
	if (!s->url)
		return s->at = lseek(s->fd, to, SEEK_SET);
	if (to < 0 || to > s->size)
		return AVERROR(EINVAL);
	while (to > s->at && to - s->at < NEAR)
		if (pull(s, waste, FFMIN(to - s->at, (int64_t)sizeof(waste))) < 0)
			return AVERROR(EIO);
	if (to != s->at) {
		s->hops = HOPS;
		s->asked = !call(s, to);
	}
	return s->at = to;
}

static char *fetch(const char *address, ...)
{
	struct source *s = sources;
	char *text = malloc(NEAR);
	int n = 0, got;
	va_list args;
	va_start(args, address);
	vsnprintf(s->place, sizeof(s->place), address, args);
	va_end(args);
	s->url = s->place;
	s->size = 0;
	silence = 8;
	if (text && !dial(s, -1)) {
		while (n < NEAR - 1 && (got = pull(s, (uint8_t *)text + n, NEAR - 1 - n)) > 0)
			n += got;
		frame(s);
		text[n] = 0;
	} else {
		free(text);
		text = 0;
	}
	silence = 20;
	return text;
}

static char *cut(char **at, const char *mark)
{
	char *value = strstr(*at, mark), *end = value ? strchr(value += strlen(mark), '"') : 0;
	if (!end)
		return 0;
	*end = 0;
	*at = end + 1;
	return value;
}

static int offered(const char *server, const char *id)
{
	static const int sizes[] = { 160, 133, 134, 298, 135, 136 };
	char *text = fetch("%s/api/v1/videos/%s?local=true", server, id), *at = text, *url, *picture = 0, *sound = 0;
	int best = -1, bad = -1;
	while (at && (url = cut(&at, "\"url\":\""))) {
		char *itag = strstr(url, "itag=");
		int kind = itag ? atoi(itag + 5) : 0;
		if (kind == 140 && !sound && (!strstr(url, "acont") || strstr(url, "original")))
			sound = url;
		for (int i = best + 1; i < (int)FF_ARRAY_ELEMS(sizes); i++)
			if (sizes[i] == kind) {
				best = i;
				picture = url;
			}
	}
	if (picture && sound) {
		count = 2;
		snprintf(sources[0].place, sizeof(sources[0].place), "%s", picture);
		snprintf(sources[1].place, sizeof(sources[1].place), "%s", sound);
		sources[1].url = sources[1].place;
		bad = reach() || !sources[0].size || !sources[1].size;
	}
	if (bad) {
		hangup(sources + 1);
		count = 1;
	}
	free(text);
	return bad;
}

static int refused(const char *server, const char *id)
{
	*problem = 0;
	return offered(server, id) && (!strstr(problem, "answers 502") || offered(server, id));
}

static int tube(const char *url, char *id)
{
	static const char *const marks[] = { "youtu.be/", "?v=", "&v=", "/embed/", "/shorts/", "/live/" };
	char host[64];
	if (sscanf(url, "%*[^/]//%63[^/]", host) != 1 || !strstr(host, "youtu"))
		return 0;
	for (int i = 0; i < (int)FF_ARRAY_ELEMS(marks); i++) {
		const char *at = strstr(url, marks[i]);
		if (at && sscanf(at + strlen(marks[i]), "%11[A-Za-z0-9_-]", id) == 1 && strlen(id) == 11)
			return 1;
	}
	return 0;
}

static int youtube(const char *id)
{
	char path[256], line[1024], server[1024], *list, *at, *uri;
	int found = 0;
	snprintf(path, sizeof(path), "%s/.catniprc", getenv("HOME") ? getenv("HOME") : "");
	FILE *own = fopen(path, "r");
	while (own && !found && fgets(line, sizeof(line), own))
		found = sscanf(line, " server = %1000s", server) == 1 && !refused(server, id);
	if (own)
		fclose(own);
	if (found || !refused(KNOWN, id))
		return 0;
	at = list = fetch("https://api.invidious.io/instances.json?sort_by=type,health");
	while (at && !found && (at = strstr(at, "\"api\":true")) && (uri = cut(&at, "\"uri\":\"")))
		found = strcmp(uri, KNOWN) && !strncmp(uri, "https://", 8) && !refused(uri, id);
	int online = !!list;
	free(list);
	if (found)
		return 0;
	if ((list = fetch("https://api.odysee.com/yt/resolve?video_ids=%s", id)) && (at = strchr(list, '#')) && (uri = strtok(at + 1, "\""))) {
		snprintf(sources[0].place, sizeof(sources[0].place), "https://odysee.com/$/download/%s/%s", id, uri);
		found = !reach() && sources[0].size;
	}
	free(list);
	if (found)
		return 0;
	snprintf(sources[0].place, sizeof(sources[0].place), "https://web.archive.org/web/2012oe_/http://wayback-fakeurl.archive.org/yt/%s", id);
	found = !reach();
	if (!found && (online || !strncmp(problem, "the server", 10)))
		strcpy(problem, "no copy of this video plays without a script");
	return !found;
}

static int wants(int which)
{
	struct track *t = tracks + which;
	return t->codec && !t->ended && (which == PICTURE ? av_fifo_can_read(frames) < FRAMES : av_audio_fifo_size(pcm) < SOUND_RATE);
}

static int over(void)
{
	EACH(s)
		if (!s->finished)
			return 0;
	return !wants(SOUND) && !wants(PICTURE) && !av_fifo_can_read(frames) && (!pcm || !av_audio_fifo_size(pcm));
}

static void feed(void)
{
	static int16_t chunk[2048];
	static int at, left;
	double t = now();
	if (busy < t)
		busy = t;
	EACH(s)
		if (started && !s->finished && position() > s->reached - 0.1) {
			started = 0;
			patience = fmin(2 * patience, 60);
		}
	while (started && !paused && (device >= 0 || busy - t < DEVICE)) {
		if (!left) {
			struct track *s = tracks + SOUND;
			int have = s->codec ? av_audio_fifo_size(pcm) : 0, n = 1024;
			double gap = have ? sounded - (double)have / SOUND_RATE - heard : n;
			if (!have && ((s->codec && !s->ended) || over()))
				return;
			if (gap < -SLACK) {
				av_audio_fifo_drain(pcm, FFMIN(have, -gap * SOUND_RATE));
				continue;
			}
			if (gap > SLACK)
				memset(chunk, 0, sizeof(chunk));
			else {
				n = av_audio_fifo_read(pcm, (void *[]){ chunk }, n);
				for (int i = 0; volume < 100 && i < n * 2; i++)
					chunk[i] = chunk[i] * volume / 100;
			}
			at = 0;
			left = n * 4;
		}
		int n = device < 0 ? left : write(device, (char *)chunk + at, left);
		int full = n < left;
		if (n < 0)
			n = 0;
		at += n;
		left -= n;
		heard += n / 4.0 / SOUND_RATE;
		busy += n / 4.0 / SOUND_RATE;
		if (full) {
			busy = t + DEVICE;
			return;
		}
	}
}

static const char *spoken(double t)
{
	static char text[16];
	int left = t;
	if (left < 3600)
		snprintf(text, sizeof(text), "%d:%02d", left / 60, left % 60);
	else
		snprintf(text, sizeof(text), "%d:%02d:%02d", left / 3600, left / 60 % 60, left % 60);
	return text;
}

static int scale(void)
{
	return FFMAX(height / 1000, 1);
}

static int label(int x, const char *s, int ink, int paper)
{
	int size = scale();
	for (; *s && x + LETTER * size <= width; s++, x += LETTER * size) {
		const unsigned char *cell = mx_cell(_binary_build_whisker_start, *s);
		for (int y = 0; y < (TALL - 2) * size; y++) {
			unsigned char *line = pixels + (height - (TALL - 2) * size + y) * width + x;
			int row = y / size - 2, bits = row >= 0 && row < 22 ? cell[row * 2] << 8 | cell[row * 2 + 1] : 0;
			for (int i = 0; i < LETTER * size; i++)
				line[i] = bits & 0x8000 >> i / size ? ink : paper;
		}
	}
	return x;
}

static void strip(void)
{
	int size = scale(), letter = LETTER * size, y = height - TALL * size, x, wide, block;
	double loaded = length, there = aim >= 0 ? aim : target >= 0 ? target : position();
	char whole[16], text[32];
	memset(pixels + y * width, 0, 2 * size * width);
	memset(pixels + (y + 2 * size) * width, 215, (TALL - 2) * size * width);
	spots[BACK].to = spots[PAUSE].from = label(0, " -5s ", 215, 0);
	spots[PAUSE].to = spots[ON].from = label(spots[PAUSE].from, paused ? " play  " : " pause ", 215, 0);
	spots[ON].to = label(spots[ON].from, " +5s ", 215, 0);
	strcpy(whole, length > 0 ? spoken(length) : "");
	snprintf(text, sizeof(text), " %*s ", (int)strlen(whole), spoken(there));
	x = spots[LINE].from = label(spots[ON].to, text, 0, 215);
	snprintf(text, sizeof(text), " %s  vol %3d ", whole, volume);
	spots[LINE].to = FFMAX(width - (int)strlen(text) * letter, x);
	label(spots[LINE].to, text, 0, 215);
	wide = spots[LINE].to - x;
	if (length <= 0)
		return;
	EACH(s)
		if (!s->finished)
			loaded = fmin(loaded, s->reached);
	block = started || paused ? 0 : wide / 12;
	for (int row = y + 11 * size; row < y + 17 * size; row++) {
		unsigned char *line = pixels + row * width + x;
		memset(line, 172, wide);
		memset(line, 129, wide * av_clipd(loaded / length, 0, 1));
		memset(line, 0, wide * av_clipd(there / length, 0, 1));
		memset(line + (int)((wide - block) * fabs(fmod(now(), 2) - 1)), 215, block);
	}
}

static void draw(void)
{
	int w = 320, h = 200;
	screen_size(&w, &h);
	if (shown) {
		AVRational shape = av_guess_sample_aspect_ratio(tracks[PICTURE].from->file, tracks[PICTURE].stream, shown);
		double wide = shown->width * (shape.num ? av_q2d(shape) : 1);
		if (wide * h > (double)shown->height * w)
			h = FFMAX(shown->height * w / wide, 1);
		else
			w = FFMAX(wide * h / shown->height, 1);
	}
	if (w != width || h != height) {
		screen_mode(width = w, height = h);
		free(pixels);
		av_frame_free(&rgb);
		rgb = av_frame_alloc();
		rgb->format = AV_PIX_FMT_BGR0;
		rgb->width = w;
		rgb->height = h;
		if (!(pixels = calloc(h, w)) || av_frame_get_buffer(rgb, 0) < 0) {
			leaving = 1;
			return;
		}
	}
	if (shown && sws_scale_frame(scaler, rgb, shown) >= 0)
		for (int y = 0; y < h; y++) {
			unsigned char *from = rgb->data[0] + y * rgb->linesize[0], *to = pixels + y * w;
			for (int x = 0; x < w; x++, from += 4) {
				int spot = y % 4 * 4 + x % 4;
				to[x] = level[0][spot][from[2]] + level[1][spot][from[1]] + level[2][spot][from[0]];
			}
		}
	if (barred && h > 2 * TALL)
		strip();
	screen_draw(pixels);
}

static double stamp(AVFrame *f)
{
	return f->pts * av_q2d(tracks[PICTURE].stream->time_base) - begin;
}

static void present(void)
{
	static int before, wide, high;
	static double last;
	AVFrame *f;
	int w = wide, h = high, fresh;
	barred = paused || !started || now() < touched + 3 || !tracks[PICTURE].codec;
	screen_size(&w, &h);
	fresh = barred != before || w != wide || h != high || (barred && now() > last + (touched > last ? 0.04 : started || paused ? 0.5 : 0.1));
	while (av_fifo_peek(frames, &f, 1, 0) >= 0 && (cold || stamp(f) <= position())) {
		av_frame_free(&shown);
		av_fifo_read(frames, &shown, 1);
		fresh = 1;
		cold = 0;
	}
	if (fresh) {
		last = now();
		before = barred;
		wide = w;
		high = h;
		draw();
	}
}

static double mouse(int k)
{
	int x, y, spot = PAUSE;
	screen_pointer(&x, &y);
	if (barred && y >= height - TALL * scale())
		for (spot = 0; spot < SPOTS && (x < spots[spot].from || x >= spots[spot].to); )
			spot++;
	if (k == SCREEN_MOUSE && spot == PAUSE)
		paused = !paused;
	if (opened && length > 0 && ((k == SCREEN_MOUSE && spot == LINE) || (k == (SCREEN_MOUSE | 32) && aim >= 0)))
		aim = av_clipd((x - spots[LINE].from) / (double)(spots[LINE].to - spots[LINE].from), 0, 1) * length;
	if (k == (SCREEN_MOUSE | SCREEN_UP) && aim >= 0) {
		target = aim;
		aim = -1;
	}
	return k != SCREEN_MOUSE ? 0 : spot == BACK ? -STEP : spot == ON ? STEP : 0;
}

static void keys(void)
{
	double step = 0;
	for (int k; (k = screen_key()); ) {
		if (k & SCREEN_MOUSE || !(k & SCREEN_UP))
			touched = now();
		switch (k) {
		case 0x01:
		case 0x10: leaving = 1; break;
		case 0x39: paused = !paused; break;
		case SCREEN_MOUSE | 65:
		case 0x0c: volume = FFMAX(volume - 10, 0); break;
		case SCREEN_MOUSE | 64:
		case 0x0d: volume = FFMIN(volume + 10, 100); break;
		case SCREEN_EXTENDED | 0x4b: step -= STEP; break;
		case SCREEN_EXTENDED | 0x4d: step += STEP; break;
		case SCREEN_EXTENDED | 0x50: step -= 60; break;
		case SCREEN_EXTENDED | 0x48: step += 60; break;
		default: step += k & SCREEN_MOUSE ? mouse(k) : 0;
		}
	}
	if (step && opened) {
		target = av_clipd((target >= 0 ? target : position()) + step, 0, length > 0 ? length : 1e9);
		pressed = now();
	}
}

static void move(struct track *t, int to)
{
	for (AVPacket *p; t->at != to; ) {
		int back = t->at > to;
		av_fifo_peek(t->packets, &p, 1, t->at - back);
		t->at += back ? -1 : 1;
		t->behind += back ? -WEIGHT(p) : WEIGHT(p);
		t->from->queued -= back ? -WEIGHT(p) : WEIGHT(p);
	}
	while (t->behind > t->from->room / 4) {
		AVPacket *p;
		av_fifo_read(t->packets, &p, 1);
		t->at--;
		t->behind -= WEIGHT(p);
		av_packet_free(&p);
	}
}

static int held(struct track *t, double to)
{
	AVPacket *p;
	int found = -1;
	for (int i = 0; av_fifo_peek(t->packets, &p, 1, i) >= 0; i++) {
		int64_t at = p->pts == AV_NOPTS_VALUE ? p->dts : p->pts;
		if (p->flags & AV_PKT_FLAG_KEY && at != AV_NOPTS_VALUE && at * av_q2d(t->stream->time_base) - begin <= to)
			found = i;
	}
	return t->from->finished || t->from->reached >= to ? found : -1;
}

static void restart(double to)
{
	for (struct track *t = tracks; t < tracks + 2; t++)
		if (t->codec) {
			avcodec_flush_buffers(t->codec);
			t->ended = 0;
		}
	for (AVFrame *f; av_fifo_read(frames, &f, 1) >= 0; )
		av_frame_free(&f);
	if (pcm)
		av_audio_fifo_reset(pcm);
	from = heard = to;
	target = -1;
	started = 0;
	cold = 1;
}

static void hop(void)
{
	int to[2] = { 0 };
	for (int i = 0; i < 2; i++)
		if (tracks[i].codec && (to[i] = held(tracks + i, target)) < 0) {
			if (!sources[0].file->pb->seekable || !sources[count - 1].file->pb->seekable)
				target = -1;
			return;
		}
	for (int i = 0; i < 2; i++)
		if (tracks[i].codec)
			move(tracks + i, to[i]);
	restart(target);
}

static int rising(const void *a, const void *b)
{
	return *(char **)a < *(char **)b ? -1 : 1;
}

static void empty(void)
{
	AVPacket **all = 0;
	size_t n = 0;
	for (struct track *t = tracks; t < tracks + 2; t++) {
		size_t more = t->codec ? av_fifo_can_read(t->packets) : 0;
		t->at = t->behind = 0;
		if (!more)
			continue;
		if (!(all = av_realloc_f(all, n + more, sizeof(*all)))) {
			leaving = 1;
			return;
		}
		av_fifo_read(t->packets, all + n, more);
		n += more;
	}
	if (n)
		qsort(all, n, sizeof(*all), rising);
	for (size_t i = 0; i < n; i++)
		av_packet_free(all + i);
	av_free(all);
}

static void grab(struct source *s)
{
	AVPacket *p = av_packet_alloc();
	if (!p || av_read_frame(s->file, p) < 0) {
		av_packet_free(&p);
		s->finished = target < 0;
		return;
	}
	for (struct track *t = tracks; t < tracks + 2; t++)
		if (t->from == s && t->stream->index == p->stream_index && av_fifo_write(t->packets, &p, 1) >= 0) {
			s->queued += WEIGHT(p);
			if (p->dts != AV_NOPTS_VALUE)
				s->reached = fmax(s->reached, p->dts * av_q2d(t->stream->time_base) - begin);
			return;
		}
	av_packet_free(&p);
}

static void seek(double to)
{
	empty();
	EACH(s) {
		s->reached = to;
		s->queued = s->finished = s->tries = s->file->pb->eof_reached = s->file->pb->error = 0;
		if (target < 0)
			av_seek_frame(s->file, -1, (to + begin) * AV_TIME_BASE, AVSEEK_FLAG_BACKWARD);
		if (early)
			grab(s);
	}
}

static void jump(void)
{
	double to = target;
	restart(to);
	early = 1;
	seek(to);
	early = 0;
	seek(to);
}

static void hear(AVFrame *f)
{
	AVFrame *out = av_frame_alloc();
	if (f->pts != AV_NOPTS_VALUE)
		sounded = f->pts * av_q2d(tracks[SOUND].stream->time_base) - begin;
	if (!out)
		return;
	out->format = AV_SAMPLE_FMT_S16;
	out->sample_rate = SOUND_RATE;
	out->ch_layout = (AVChannelLayout)AV_CHANNEL_LAYOUT_STEREO;
	int bad = swr_convert_frame(mixer, out, f);
	if (bad) {
		swr_close(mixer);
		bad = swr_convert_frame(mixer, out, f);
	}
	if (!bad) {
		sounded += (double)out->nb_samples / SOUND_RATE;
		if (sounded > from)
			av_audio_fifo_write(pcm, (void **)out->data, out->nb_samples);
	}
	av_frame_free(&out);
}

static int decode(int which)
{
	static int64_t next;
	struct track *t = tracks + which;
	AVFrame *f = av_frame_alloc();
	AVPacket *p = 0;
	int r = avcodec_receive_frame(t->codec, f);
	if (r >= 0 && which == PICTURE) {
		f->pts = f->best_effort_timestamp == AV_NOPTS_VALUE ? next : f->best_effort_timestamp;
		next = f->pts + f->duration;
		double late = fmax(from, started ? position() : 0) - stamp(f);
		t->codec->skip_frame = late > 0.3 ? AVDISCARD_NONREF : AVDISCARD_DEFAULT;
		if (stamp(f) >= from - SLACK && av_fifo_write(frames, &f, 1) >= 0)
			return 1;
	} else if (r >= 0)
		hear(f);
	av_frame_free(&f);
	if (r >= 0)
		return 1;
	if (r == AVERROR_EOF) {
		t->ended = 1;
		return 0;
	}
	if (av_fifo_peek(t->packets, &p, 1, t->at) < 0 && !t->from->finished)
		return 0;
	avcodec_send_packet(t->codec, p);
	if (p)
		move(t, t->at + 1);
	return 1;
}

static void start(void)
{
	AVFrame *f;
	double first = 1e9;
	if (av_fifo_peek(frames, &f, 1, 0) >= 0)
		first = stamp(f);
	else if (tracks[PICTURE].codec && !tracks[PICTURE].ended)
		return;
	if (tracks[SOUND].codec && av_audio_fifo_size(pcm))
		first = fmin(first, sounded - (double)av_audio_fifo_size(pcm) / SOUND_RATE);
	else if (tracks[SOUND].codec && !tracks[SOUND].ended)
		return;
	first = first < 1e9 ? fmax(first, from) : from;
	EACH(s)
		if (!s->finished && s->queued < s->room && s->reached - first < patience)
			return;
	heard = first;
	started = 1;
}

static int tick(void)
{
	int working = 0;
	if (!pixels)
		return 0;
	keys();
	if (target >= 0)
		hop();
	feed();
	present();
	for (int i = 0; i < 2 && target < 0; i++)
		working |= wants(i) && decode(i);
	if (!started && target < 0)
		start();
	return working;
}

static int wanted(struct source *s)
{
	return (tracks[SOUND].from == s && wants(SOUND)) || (tracks[PICTURE].from == s && wants(PICTURE));
}

static int fetchable(struct source *s, int round)
{
	AVIOContext *io = s->file->pb;
	return round == 0 ? ready(s, 0) : round == 1 ? s->fd < 0 || io->buf_ptr < io->buf_end : wanted(s);
}

static struct source *hungry(void)
{
	struct source *next = 0;
	for (int round = 0; round < 3 && !next; round++)
		EACH(s)
			if (!s->finished && s->queued < s->room && fetchable(s, round) && (!next || s->reached < next->reached))
				next = s;
	return next;
}

static void play(void)
{
	while (!leaving) {
		struct pollfd idle[2];
		struct source *next;
		int working = tick();
		if (target >= 0) {
			if (now() > pressed + REST)
				jump();
			else
				poll(0, 0, 5);
			continue;
		}
		if (working)
			continue;
		if ((next = hungry())) {
			grab(next);
			continue;
		}
		if (over() && now() > busy)
			return;
		EACH(s)
			idle[s - sources] = (struct pollfd){ s->finished || s->queued >= s->room ? -1 : s->fd, POLLIN, 0 };
		poll(idle, count, 5);
	}
}

static int attach(int which, struct source *s, enum AVMediaType type)
{
	const AVCodec *codec;
	struct track *t = tracks + which;
	int i = av_find_best_stream(s->file, type, -1, -1, &codec, 0);
	if (i < 0)
		return 0;
	t->from = s;
	t->stream = s->file->streams[i];
	t->codec = avcodec_alloc_context3(codec);
	t->packets = av_fifo_alloc2(256, sizeof(AVPacket *), AV_FIFO_FLAG_AUTO_GROW);
	if (!t->codec || !t->packets || avcodec_parameters_to_context(t->codec, t->stream->codecpar) < 0)
		return -1;
	t->codec->pkt_timebase = t->stream->time_base;
	if (avcodec_open2(t->codec, codec, 0) < 0)
		return -1;
	t->stream->discard = AVDISCARD_DEFAULT;
	return 1;
}

static const char *prepare(const char *name)
{
	EACH(s) {
		unsigned char *buffer = av_malloc(NEAR);
		AVIOContext *io = buffer ? avio_alloc_context(buffer, NEAR, 0, s, pull, 0, turn) : 0;
		if (!io || !(s->file = avformat_alloc_context()))
			return "out of memory";
		if (!s->size)
			io->seekable = 0;
		s->file->pb = io;
		if (avformat_open_input(&s->file, name, 0, 0) < 0)
			return "not a video I can read";
		if (s->file->nb_streams)
			av_opt_set_int(s->file, "interleaved_read", s->file->streams[0]->nb_frames > 0, AV_OPT_SEARCH_CHILDREN);
		if (avformat_find_stream_info(s->file, 0) < 0)
			return "not a video I can read";
		for (unsigned i = 0; i < s->file->nb_streams; i++)
			s->file->streams[i]->discard = AVDISCARD_ALL;
		begin = fmin(begin, s->file->start_time == AV_NOPTS_VALUE ? 0 : (double)s->file->start_time / AV_TIME_BASE);
		length = fmax(length, (double)s->file->duration / AV_TIME_BASE);
	}
	int sound = attach(SOUND, sources + count - 1, AVMEDIA_TYPE_AUDIO), picture = attach(PICTURE, sources, AVMEDIA_TYPE_VIDEO);
	if (sound < 0 || picture < 0 || !(sound + picture))
		return "nothing in it I can play";
	if (sound) {
		pcm = av_audio_fifo_alloc(AV_SAMPLE_FMT_S16, 2, 2 * SOUND_RATE);
		if (!pcm || !(mixer = swr_alloc()))
			return "out of memory";
		device = open("/dev/audio", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
	}
	opened = 1;
	return 0;
}

static int appear(void)
{
	static const unsigned char bayer[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
	unsigned char palette[256][3] = { 0 };
	frames = av_fifo_alloc2(FRAMES + 1, sizeof(AVFrame *), 0);
	scaler = sws_alloc_context();
	if (!frames || !scaler)
		return -1;
	scaler->flags = SWS_BILINEAR;
	for (int i = 0; i < 16; i++)
		for (int c = 0; c < 256; c++) {
			int step = (c * 80 + bayer[i] * 255 + 127) / 4080;
			level[0][i][c] = step * 36;
			level[1][i][c] = step * 6;
			level[2][i][c] = step;
		}
	screen_open("catnip", 320, 200);
	screen_mouse();
	for (int i = 0; i < 216; i++) {
		palette[i][0] = i / 36 * 51;
		palette[i][1] = i / 6 % 6 * 51;
		palette[i][2] = i % 6 * 51;
	}
	screen_palette(palette);
	barred = 1;
	draw();
	return 0;
}

int main(int argc, char **argv)
{
	const char *why = 0;
	struct source *s = sources;
	char *name = argv[1], id[12];
	if (argc != 2) {
		fputs("usage: catnip file | address | -\nthe mouse shows the buttons, left and right jump 5 seconds, down and up a minute, space waits, - and = change the volume, q leaves\n", stderr);
		return 2;
	}
	av_log_set_level(AV_LOG_QUIET);
	signal(SIGPIPE, SIG_IGN);
	if (!strncmp(name, "http://", 7) || !strncmp(name, "https://", 8))
		s->url = name;
	else if (strcmp(name, "-")) {
		s->fd = open(name, O_RDONLY);
		s->size = s->fd < 0 ? 0 : lseek(s->fd, 0, SEEK_END);
		if (s->fd < 0 || lseek(s->fd, 0, SEEK_SET) < 0)
			why = strerror(errno);
	} else {
		int terminal = open("/dev/tty", O_RDWR);
		s->fd = dup(0);
		dup2(terminal, 0);
		close(terminal);
	}
	if (!why && appear() < 0)
		why = "out of memory";
	if (!why && s->url && (tube(name, id) ? youtube(id) : reach()))
		why = *problem ? problem : "no answer";
	if (!why && !(why = prepare(name))) {
		play();
		if (!tracks[SOUND].codec)
			fprintf(stderr, "catnip: %s: it has no sound\n", name);
	}
	hangup(sources);
	hangup(sources + 1);
	if (why && !leaving)
		fprintf(stderr, "catnip: %s: %s\n", name, why);
	return why && !leaving;
}
