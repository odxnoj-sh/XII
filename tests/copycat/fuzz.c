#include <dirent.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

#define PHDRS 64
#define PHDR 56
#define NOTE 4

static unsigned long seed;
static unsigned char whole[4 << 20];

static unsigned long next(void)
{
	seed ^= seed << 13;
	seed ^= seed >> 7;
	return seed ^= seed << 17;
}

static void reap(void)
{
	DIR *d = opendir("/proc");
	for (struct dirent *e; (e = readdir(d));) {
		int pid = atoi(e->d_name);
		if (pid > 1 && pid != getpid() && pid != getppid())
			kill(pid, SIGKILL);
	}
	closedir(d);
}

int main(int argc, char **argv)
{
	static const unsigned long odd[] = {0, 1, 2, 3, 7, 255, 4096, 0x3fffffff, 0x40000000, 0x7fffffff, 0x80000000, 0xffffffff, 0x7fffffffe000, 1ul << 63, ~0ul};
	int fd = open(argv[1], O_RDWR), rounds = atoi(argv[2]), ran = 0, count, status;
	long size = read(fd, whole, sizeof(whole));
	seed = strtoul(argv[3], 0, 10) | 1;
	count = *(unsigned short *)(whole + 56);
	for (int i = 0; i < rounds; i++) {
		long spot[3];
		int many = next() % 3 + 1;
		for (int k = 0; k < many; k++) {
			long n = 1 << next() % 4, at;
			int what = next() % 8;
			unsigned long value = next() % 2 ? odd[next() % (sizeof(odd) / sizeof(*odd))] : next();
			if (what == 0) at = next() % PHDRS;
			else if (what < 3) at = PHDRS + next() % (count * PHDR);
			else {
				unsigned char *p;
				do p = whole + PHDRS + next() % count * PHDR; while (*(unsigned *)p != NOTE);
				at = *(unsigned long *)(p + 8) + next() % (what < 6 ? 1200 : *(unsigned long *)(p + 32));
			}
			at &= -n;
			spot[k] = at & -8;
			pwrite(fd, &value, n, at);
		}
		pid_t kid = fork();
		if (!kid) {
			int null = open("/dev/null", O_RDWR);
			for (int j = 0; j < 3; j++) dup2(null, j);
			setpgid(0, 0);
			execl(argv[1], argv[1], (char *)0);
			_exit(99);
		}
		usleep(4000);
		pid_t got = waitpid(kid, &status, WNOHANG);
		reap();
		if (got != kid) {
			ran++;
			waitpid(kid, &status, 0);
		}
		while (many--) pwrite(fd, whole + spot[many], 8, spot[many]);
	}
	printf("%d of %d ran\n", ran, rounds);
	return size < 0;
}
