#include <inner.h>
#include <arpa/inet.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <netdb.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define PORT "1212"
#define LETTERS "abcdefghijklmnopqrstuvwxyz234567"
#define KEY 20
#define CHUNK 65536
#define MANY 1024

enum { HELLO = 'h', FILE_HEAD = 'f', IMAGE = 'i', DATA = 'd', WANTED = 'w', GOOD = 'g', BAD = 'b' };
struct head {
	uint64_t size;
	uint32_t mode;
	unsigned char sum[32];
	char path[PATH_MAX];
};
static const char hello[8] = "catflap1";
static char key[KEY + 1], keyfile[PATH_MAX];
static int line = -1, patience = 10000, sent;
static struct way {
	unsigned char key[32];
	uint64_t count;
} in, out;
static unsigned char frame[5 + CHUNK + 16], *const body = frame + 5;
static int family[MANY], members;
static char temp[PATH_MAX + 32];

static int fail(const char *what)
{
	fprintf(stderr, "catflap: %s: %s\n", what, strerror(errno));
	return 1;
}

static void quit(int sig)
{
	unlink(temp);
	_exit(128 + sig);
}

static int all(int writing, void *data, size_t len)
{
	struct pollfd p = {line, writing ? POLLOUT : POLLIN, 0};
	for (size_t done = 0; done < len;) {
		int ready = poll(&p, 1, patience);
		if (ready <= 0) {
			if (!ready)
				errno = ETIMEDOUT;
			return -1;
		}
		ssize_t n = writing ? write(line, (char *)data + done, len - done) : read(line, (char *)data + done, len - done);
		if (n <= 0) {
			if (!n)
				errno = ECONNRESET;
			return -1;
		}
		done += n;
	}
	return 0;
}

static void crypt(struct way *w, size_t len, unsigned char *tag, int encrypt)
{
	unsigned char iv[12] = {0};
	br_chacha20_run chacha = br_chacha20_sse2_get();
	br_enc64le(iv + 4, w->count++);
	br_poly1305_ctmulq_run(w->key, iv, frame + 4, len, frame, 4, tag, chacha ? chacha : br_chacha20_ct_run, encrypt);
}

static int say(int type, size_t n)
{
	br_enc32le(frame, n + 1);
	frame[4] = type;
	crypt(&out, n + 1, body + n, 1);
	return all(1, frame, 5 + n + 16);
}

static int hear(size_t *n)
{
	unsigned char tag[16], diff = 0;
	if (all(0, frame, 4))
		return -1;
	uint32_t len = br_dec32le(frame);
	if (!len || len > CHUNK + 1) {
		errno = EPROTO;
		return -1;
	}
	if (all(0, frame + 4, len + 16))
		return -1;
	crypt(&in, len, tag, 0);
	for (int i = 0; i < 16; i++)
		diff |= tag[i] ^ frame[4 + len + i];
	*n = len - 1;
	if (diff || (frame[4] == BAD && *n != 4)) {
		errno = EACCES;
		return -1;
	}
	if (frame[4] == BAD) {
		errno = br_dec32le(body);
		sent = 0;
		return -1;
	}
	return frame[4];
}

static int expect(int type)
{
	size_t n;
	int got = hear(&n);
	if (got >= 0 && got != type)
		errno = EPROTO;
	return got == type ? 0 : -1;
}

static int refuse(int error)
{
	br_enc32le(body, error);
	say(BAD, 4);
	errno = error;
	return -1;
}

static int greet(int opening)
{
	const br_ec_impl *curve = br_ec_get_default();
	unsigned char secret[32], mine[40], theirs[40], point[32];
	br_hkdf_context kdf;
	in.count = out.count = 0;
	memcpy(mine, hello, 8);
	if (getentropy(secret, sizeof(secret)))
		return -1;
	curve->mulgen(mine + 8, secret, sizeof(secret), BR_EC_curve25519);
	if (all(1, mine, sizeof(mine)) || all(0, theirs, sizeof(theirs)))
		return -1;
	memcpy(point, theirs + 8, 32);
	if (memcmp(theirs, hello, 8) || !curve->mul(point, 32, secret, sizeof(secret), BR_EC_curve25519)) {
		errno = EPROTO;
		return -1;
	}
	br_hkdf_init(&kdf, &br_sha256_vtable, key, KEY);
	br_hkdf_inject(&kdf, point, 32);
	br_hkdf_inject(&kdf, opening ? mine : theirs, 40);
	br_hkdf_inject(&kdf, opening ? theirs : mine, 40);
	br_hkdf_flip(&kdf);
	br_hkdf_produce(&kdf, 0, 0, opening ? out.key : in.key, 32);
	br_hkdf_produce(&kdf, 0, 0, opening ? in.key : out.key, 32);
	return say(HELLO, 0) || expect(HELLO) ? -1 : 0;
}

static int setkey(const char *text)
{
	int n = 0;
	for (; *text && *text != '\n'; text++) {
		if (*text == '-' || *text == ' ')
			continue;
		if (n == KEY || !strchr(LETTERS, tolower((unsigned char)*text)))
			return -1;
		key[n++] = tolower((unsigned char)*text);
	}
	return n == KEY ? 0 : -1;
}

static int readkey(void)
{
	char text[64];
	FILE *f = fopen(keyfile, "r");
	if (!f)
		return -1;
	char *got = fgets(text, sizeof(text), f);
	fclose(f);
	if (got && !setkey(text))
		return 0;
	errno = EINVAL;
	return -1;
}

static int keepkey(void)
{
	int fd = open(keyfile, O_WRONLY | O_CREAT | O_EXCL, 0600);
	if (fd < 0)
		return -1;
	int n = dprintf(fd, "%.5s-%.5s-%.5s-%.5s\n", key, key + 5, key + 10, key + 15);
	return close(fd) || n < 0 ? -1 : 0;
}

static int put(int fd, const unsigned char *data, size_t len)
{
	for (ssize_t n; len; data += n, len -= n)
		if ((n = write(fd, data, len)) < 0)
			return -1;
	return 0;
}

static int take(const char *path, int mode, uint64_t size)
{
	size_t n;
	int error = 0;
	snprintf(temp, sizeof(temp), "%s.%d", path, getpid());
	int fd = open(temp, O_WRONLY | O_CREAT | O_EXCL, 0600);
	if (fd < 0)
		error = errno;
	for (; size; size -= n) {
		int type = hear(&n);
		if (type != DATA || !n || n > size) {
			if (type >= 0)
				errno = EPROTO;
			error = errno;
			break;
		}
		if (!error && put(fd, body, n))
			error = errno;
	}
	if (!error && (fchmod(fd, mode) || link(temp, path)))
		error = errno;
	if (fd >= 0) {
		close(fd);
		unlink(temp);
	}
	*temp = 0;
	errno = error;
	return error ? -1 : 0;
}

static int sum(int fd, uint64_t *size, unsigned char *digest)
{
	static unsigned char part[CHUNK];
	br_sha256_context c;
	ssize_t n;
	*size = 0;
	br_sha256_init(&c);
	while ((n = read(fd, part, sizeof(part))) > 0) {
		br_sha256_update(&c, part, n);
		*size += n;
	}
	br_sha256_out(&c, digest);
	return n || lseek(fd, 0, SEEK_SET) ? -1 : 0;
}

static int takefile(const struct head *h)
{
	unsigned char digest[32];
	char path[PATH_MAX];
	uint64_t size;
	int fd = open(h->path, O_RDONLY | O_NONBLOCK);
	if (fd >= 0) {
		int rc = sum(fd, &size, digest);
		close(fd);
		if (rc)
			return refuse(errno);
		return size == h->size && !memcmp(digest, h->sum, 32) ? say(GOOD, 0) : refuse(EEXIST);
	}
	if (errno != ENOENT)
		return refuse(errno);
	strcpy(path, h->path);
	for (char *p = path + 1; (p = strchr(p, '/')); *p++ = '/') {
		*p = 0;
		mkdir(path, 0755);
	}
	if (say(WANTED, 0))
		return -1;
	return take(h->path, h->mode & 0777, h->size) ? refuse(errno) : say(GOOD, 0);
}

static int wake(const char *path, const char *name)
{
	int p[2], error = 0;
	if (pipe(p))
		return refuse(errno);
	fcntl(p[1], F_SETFD, FD_CLOEXEC);
	pid_t pid = fork();
	if (pid < 0)
		return refuse(errno);
	if (!pid) {
		if (fork())
			_exit(0);
		close(p[1]);
		read(p[0], &error, sizeof(error));
		unlink(path);
		if (error) {
			refuse(error);
		} else {
			kill(0, SIGCONT);
			say(GOOD, 0);
		}
		_exit(0);
	}
	waitpid(pid, 0, 0);
	close(p[0]);
	execl(path, name, (char *)0);
	error = errno;
	write(p[1], &error, sizeof(error));
	close(p[1]);
	errno = error;
	return -1;
}

static int visit(void)
{
	char path[PATH_MAX + 16];
	size_t n;
	int type;
	while ((type = hear(&n)) >= 0) {
		struct head h;
		if ((type != FILE_HEAD && type != IMAGE) || n <= offsetof(struct head, path) || n > sizeof(h) || body[n - 1]) {
			errno = EPROTO;
			return -1;
		}
		memcpy(&h, body, n);
		if (type == IMAGE) {
			snprintf(path, sizeof(path), "%s.%d", keyfile, getpid());
			if (take(path, 0700, h.size))
				return refuse(errno);
			strcpy(temp, path);
			return wake(path, h.path);
		}
		if (takefile(&h))
			return -1;
	}
	return -1;
}

static int opened(void)
{
	struct sockaddr_in at = {.sin_family = AF_INET, .sin_port = htons(atoi(PORT))}, from;
	char address[64] = "";
	int one = 1, door = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
	if (readkey()) {
		if (errno != ENOENT)
			return fail(keyfile);
		if (getentropy(key, KEY))
			return fail("random");
		for (int i = 0; i < KEY; i++)
			key[i] = LETTERS[key[i] & 31];
		if (keepkey())
			return fail(keyfile);
	}
	if (door < 0 || setsockopt(door, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one)) ||
	    bind(door, (struct sockaddr *)&at, sizeof(at)) || listen(door, 1))
		return fail("port " PORT);
	FILE *f = fopen("/net/ip", "r");
	if (f) {
		fscanf(f, "%63s", address);
		fclose(f);
	}
	printf("%s %.5s-%.5s-%.5s-%.5s\n", address, key, key + 5, key + 10, key + 15);
	fflush(stdout);
	for (;;) {
		socklen_t n = sizeof(from);
		if ((line = accept(door, (struct sockaddr *)&from, &n)) < 0)
			return fail("port " PORT);
		fcntl(line, F_SETFD, FD_CLOEXEC);
		patience = 10000;
		int rc = greet(1);
		patience = 60000;
		if (rc || visit())
			fail(inet_ntoa(from.sin_addr));
		close(line);
	}
}

static int number(int pid, const char *name)
{
	char path[64], text[128];
	int value = -1;
	size_t n = strlen(name);
	snprintf(path, sizeof(path), "/proc/%d/status", pid);
	FILE *f = fopen(path, "r");
	while (f && value < 0 && fgets(text, sizeof(text), f))
		if (!strncmp(text, name, n) && text[n] == ' ')
			value = atoi(text + n);
	if (f)
		fclose(f);
	return value;
}

static void gather(int root)
{
	struct dirent *e;
	family[0] = root;
	members = 1;
	for (int i = 0; i < members; i++) {
		DIR *d = opendir("/proc");
		while (d && (e = readdir(d))) {
			int pid = atoi(e->d_name);
			if (pid > 0 && pid != getpid() && members < MANY && number(pid, "ppid") == family[i])
				family[members++] = pid;
		}
		if (d)
			closedir(d);
	}
}

static int sendhead(int type, const struct head *h)
{
	size_t n = offsetof(struct head, path) + strlen(h->path) + 1;
	memcpy(body, h, n);
	return say(type, n);
}

static int sendbody(int fd, uint64_t size)
{
	for (ssize_t n; size; size -= n) {
		if ((n = read(fd, body, size < CHUNK ? size : CHUNK)) <= 0) {
			if (!n)
				errno = EIO;
			return -1;
		}
		if (say(DATA, n))
			return -1;
	}
	return 0;
}

static int sendfile(const char *path)
{
	struct head h = {0};
	struct stat st;
	size_t n;
	if (stat(path, &st) || !S_ISREG(st.st_mode))
		return 0;
	int fd = open(path, O_RDONLY);
	if (fd < 0)
		return fail(path);
	h.mode = st.st_mode & 0777;
	strcpy(h.path, path);
	int rc = sum(fd, &h.size, h.sum) || sendhead(FILE_HEAD, &h), type = rc ? -1 : hear(&n);
	if (type == WANTED)
		type = sendbody(fd, h.size) || expect(GOOD) ? -1 : GOOD;
	if (type != GOOD)
		fail(path);
	close(fd);
	return type != GOOD;
}

static int sendfiles(void)
{
	static char *seen[MANY];
	char name[64], text[PATH_MAX + 64];
	int count = 0, rc = 0;
	for (int i = 0; i < members; i++) {
		snprintf(name, sizeof(name), "/proc/%d/fd", family[i]);
		FILE *f = fopen(name, "r");
		while (f && !rc && fgets(text, sizeof(text), f)) {
			char *path = strchr(text, '/');
			int k = 0;
			text[strcspn(text, "\n")] = 0;
			if (!path || !strncmp(path, "/dev/", 5) || !strncmp(path, "/proc/", 6) || !strncmp(path, "/kern/", 6) || !strncmp(path, "/net/", 5))
				continue;
			while (k < count && strcmp(seen[k], path))
				k++;
			if (k < count)
				continue;
			if (count < MANY && (seen[count] = strdup(path)))
				count++;
			rc = sendfile(path);
		}
		if (f)
			fclose(f);
	}
	return rc;
}

static int called(const char *host)
{
	struct addrinfo want = {.ai_family = AF_INET, .ai_socktype = SOCK_STREAM}, *found;
	int rc = getaddrinfo(host, PORT, &want, &found);
	if (rc) {
		fprintf(stderr, "catflap: %s: %s\n", host, gai_strerror(rc));
		return -1;
	}
	line = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
	rc = line < 0 || connect(line, found->ai_addr, found->ai_addrlen) || greet(0) ? -1 : 0;
	if (rc)
		fail(host);
	freeaddrinfo(found);
	return rc;
}

static int moved(const char *pid, const char *host)
{
	char text[64], path[64];
	struct head h = {0};
	if (kill(atoi(pid), 0))
		return fail(pid);
	int new = readkey();
	if (new) {
		if (errno != ENOENT)
			return fail(keyfile);
		fputs("key: ", stderr);
		if (!fgets(text, sizeof(text), stdin) || setkey(text)) {
			errno = EINVAL;
			return fail("key");
		}
	}
	if (called(host))
		return 1;
	if (new && keepkey())
		return fail(keyfile);
	patience = 60000;
	snprintf(path, sizeof(path), "/proc/%s/image", pid);
	int fd = open(path, O_RDWR);
	if (fd < 0)
		return fail(pid);
	gather(atoi(pid));
	h.size = lseek(fd, 0, SEEK_END);
	lseek(fd, 0, SEEK_SET);
	strcpy(h.path, pid);
	int rc = sendfiles();
	if (!rc) {
		rc = sendhead(IMAGE, &h) || sendbody(fd, h.size);
		sent = !rc;
		if ((rc = rc || expect(GOOD)))
			fail(host);
	}
	if (rc && sent)
		fprintf(stderr, "catflap: %s may be awake there. kill -CONT %s wakes it here\n", pid, pid);
	else
		for (int i = members; i--;)
			kill(family[i], rc ? SIGCONT : SIGKILL);
	return rc;
}

int main(int argc, char **argv)
{
	const char *home = getenv("HOME");
	if (argc != 1 && (argc != 3 || atoi(argv[1]) < 2)) {
		fputs("usage: catflap [pid host]\n", stderr);
		return 2;
	}
	snprintf(keyfile, sizeof(keyfile), "%s/.catflap", home ? home : "/home");
	signal(SIGPIPE, SIG_IGN);
	signal(SIGINT, quit);
	signal(SIGTERM, quit);
	signal(SIGHUP, quit);
	return argc == 1 ? opened() : moved(argv[1], argv[2]);
}
