#include <errno.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static volatile int hits;
static void hit(int sig) { hits += sig == SIGUSR1; }

int main(void)
{
	int ask[2], answer[2], full[2], n = 0, sum = 0;
	double x = 1;
	char line[32], *heap = malloc(300000), text[8] = "";
	FILE *lines = fopen("lines", "r"), *log = fopen("log", "a");
	struct timespec was, now;
	pipe(ask); pipe(answer); pipe(full);
	write(full[1], "waiting", 8);
	pid_t kid = fork();
	if (!kid) {
		int total = 0, value;
		close(ask[1]);
		while (read(ask[0], &value, sizeof(value)) == sizeof(value)) {
			total += value;
			write(answer[1], &total, sizeof(total));
		}
		_exit(7);
	}
	close(ask[0]);
	signal(SIGUSR1, hit);
	memset(heap, 'h', 300000);
	clock_gettime(CLOCK_MONOTONIC, &was);
	for (;;) {
		int ok = 1;
		n++;
		x = sqrt(x + n);
		for (int i = 0; i < 300000; i++) ok &= heap[i] == 'h';
		write(ask[1], &n, sizeof(n));
		while (read(answer[0], &sum, sizeof(sum)) < 0 && errno == EINTR);
		if (!fgets(line, sizeof(line), lines)) break;
		clock_gettime(CLOCK_MONOTONIC, &now);
		ok &= now.tv_sec - was.tv_sec >= 0 && now.tv_sec - was.tv_sec < 5;
		was = now;
		fprintf(log, "%d %d %.9f %d %d %s", n, sum, x, hits, ok, line);
		fflush(log);
		usleep(50000);
	}
	read(full[0], text, 8);
	close(ask[1]);
	int status;
	pid_t got = waitpid(kid, &status, 0);
	fprintf(log, "end %s %d %d\n", text, got == kid, WEXITSTATUS(status));
	return 0;
}
