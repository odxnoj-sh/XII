#include <errno.h>
#include <fcntl.h>
#include <pty.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

static int lock(int fd, int type, int start, int len)
{
	struct flock l = {.l_type = type, .l_whence = SEEK_SET, .l_start = start, .l_len = len};
	return fcntl(fd, F_SETLK, &l);
}

static int locked(int start)
{
	int status, fd;
	if (!fork()) {
		fd = open("data", O_RDWR);
		_exit(lock(fd, F_WRLCK, start, 1) < 0 && (errno == EAGAIN || errno == EACCES));
	}
	wait(&status);
	return WEXITSTATUS(status);
}

int main(void)
{
	char text[64] = "", big[20000];
	int data = open("data", O_RDWR | O_CREAT, 0600), gone, twin, in, out, master, slave, status;
	struct termios raw;
	struct stat st;
	setvbuf(stdout, 0, _IONBF, 0);
	memset(big, 'g', sizeof(big));
	for (int i = 0; i < 700; i++) if (lock(data, F_WRLCK, i * 2, 1)) return 1;
	gone = open("gone", O_RDWR | O_CREAT, 0600);
	write(gone, big, sizeof(big));
	twin = open("gone", O_RDONLY);
	unlink("gone");
	lseek(twin, 19990, SEEK_SET);
	mkfifo("fifo", 0600);
	in = open("fifo", O_RDWR);
	out = open("fifo", O_WRONLY);
	write(out, "in the pipe", 12);
	openpty(&master, &slave, 0, 0, 0);
	if (!fork()) {
		close(master);
		login_tty(slave);
		execl("/bin/sh", "sh", (char *)0);
		_exit(9);
	}
	close(slave);
	tcgetattr(master, &raw);
	raw.c_lflag &= ~ECHO;
	tcsetattr(master, TCSANOW, &raw);
	write(master, "x=kept\n", 7);
	sleep(1);
	printf("ready\n");
	fflush(stdout);
	while (access("go", F_OK)) usleep(20000);
	printf("locks %d %d %d %d\n", locked(0), locked(1), locked(1398), locked(1399));
	write(gone, "end", 3);
	fstat(gone, &st);
	printf("gone %d links %d ", (int)st.st_size, (int)st.st_nlink);
	int n = read(twin, big, sizeof(big));
	printf("twin %d %.13s\n", n, big);
	read(in, text, 12);
	printf("fifo %s ", text);
	write(out, "again", 6);
	read(in, text, 6);
	printf("%s\n", text);
	while (read(master, text, sizeof(text)) == sizeof(text));
	write(master, "echo $x; tty >/dev/null && echo terminal; exit 5\n", 49);
	n = 0;
	for (int got; (got = read(master, big + n, sizeof(big) - 1 - n)) > 0;) n += got;
	wait(&status);
	big[n] = 0;
	printf("shell %d: %s %s\n", WEXITSTATUS(status), strstr(big, "kept") ? "kept" : "lost", strstr(big, "terminal") ? "terminal" : "none");
	return 0;
}
