#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define RING 6

int main(int argc, char **argv)
{
	int pipes[RING][2], me = 0, rounds = atoi(argv[1]);
	for (int i = 0; i < RING; i++) pipe(pipes[i]);
	for (int i = 1; i < RING; i++) if (!fork()) { me = i; break; }
	int in = pipes[me][0], out = pipes[(me + 1) % RING][1];
	unsigned long token = 1, seen = 0;
	unsigned long *heap = malloc(1 << 15);
	memset(heap, 0, 1 << 15);
	if (!me) write(out, &token, sizeof(token));
	for (int i = 0; i < rounds; i++) {
		if (read(in, &token, sizeof(token)) != sizeof(token)) return 1;
		seen += token;
		heap[i * 577 % (1 << 12)] += token;
		for (int j = 0; j < 4000; j++) token = token * 6364136223846793005ul + 1442695040888963407ul;
		if (i < rounds - 1 || me) write(out, &token, sizeof(token));
	}
	for (int i = 0; i < 1 << 12; i++) seen = seen * 31 + heap[i];
	int bad = 0, status;
	if (me) return write(out, &seen, 0) != 0;
	while (wait(&status) > 0) bad |= status;
	printf("sum %lx %lx bad %d\n", token, seen, bad);
	return 0;
}
