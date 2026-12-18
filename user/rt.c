#include "u.h"
#ifndef MINIXEL_AMD64
char **env;
int sys(int n, uint a, uint b, uint c)
{
	asm volatile ("int $128":"+a" (n):"b"(a), "c"(b), "d"(c):"memory", "cc");
	return n;
}

void exit(int n)
{
	S(EXIT, n, 0, 0);
	for (;;);
}

void start(int ac, char **av, char **ev)
{
	env = ev;
	exit(main(ac, av));
}

#endif

int len(const char *s)
{
	int n = 0;
	while (s[n])
		n++;
	return n;
}

int cmp(const char *a, const char *b)
{
	while (*a && *a == *b)
		a++, b++;
	return (uchar)*a - (uchar)*b;
}

int eq(const char *a, const char *b)
{
	return !cmp(a, b);
}

int send(int f, const void *s, int n)
{
	if (n < 0)
		return -1;
	while (n) {
		int m = write(f, s, n);
		if (m <= 0 || m > n)
			return -1;
		s = (char *)s + m;
		n -= m;
	} return 0;
}

int put(int f, const char *s)
{
	return send(f, s, len(s));
}

void number(int f, uint v)
{
	char buf[16];
	int n = 16;
	do {
		buf[--n] = '0' + v % 10;
		v /= 10;
	} while (v);
	send(f, buf + n, 16 - n);
}

int integer(const char *s)
{
	int v = 0;
	if (!*s)
		return -1;
	while (*s) {
		int d = *s++ - '0';
		if (d < 0 || d > 9 || v > (2147483647 - d) / 10)
			return -1;
		v = v * 10 + d;
	}
	return v;
}

int stream(int in, int out)
{
	char b[512];
	int n;
	while ((n = read(in, b, sizeof(b))) > 0)
		if (send(out, b, n) < 0)
			return 1;
	return n < 0;
}

int show(const char *s)
{
	int f = open(s, RD);
	if (f < 0)
		return 1;
	int r = stream(f, 1);
	close(f);
	return r;
}

#ifndef MINIXEL_AMD64
char *getenv(const char *n)
{
	for (char **p = env; *p; p++) {
		int i = 0;
		while (n[i] && n[i] == (*p)[i])
			i++;
		if (!n[i] && (*p)[i] == '=')
			return *p + i + 1;
	}
	return 0;
}

#endif

int join(char *d, int cap, const char *a, const char *b)
{
	int n = len(a), m = len(b);
	if (n + m + 2 > cap)
		return -1;
	while (*a)
		*d++ = *a++;
	if (n && d[-1] != '/')
		*d++ = '/';
	while ((*d++ = *b++));
	return 0;
}

int run(char **av, char **ev)
{
	if (!av || !av[0] || !*av[0])
		return -1;
	for (char *s = av[0]; *s; s++)
		if (*s == '/')
			return exec(av[0], av, ev);
	char *path = getenv("PATH");
	if (!path)
		path = "/bin";
	while (1) {
		char dir[128], p[192];
		int n = 0;
		while (*path && *path != ':') {
			if (n == 127)
				return -1;
			dir[n++] = *path++;
		}
		dir[n] = 0;
		if (join(p, sizeof(p), *dir ? dir : ".", av[0]) == 0)
			exec(p, av, ev);
		if (!*path++)
			break;
	}
	return -1;
}
#ifndef MINIXEL_AMD64
struct chunk {uint bytes;int free;struct chunk*next;} __attribute__((aligned(8)));
static struct chunk*heap;
void *sbrk(int delta){return (void*)S(SBRK,delta,0,0);}
void *malloc(uint n){
 if(!n||n>0x3fffff0)return 0;n=(n+7)&~7u;struct chunk**link=&heap;
 while(*link){struct chunk*c=*link;if(c->free&&c->bytes>=n){if(c->bytes>=n+sizeof(*c)+8){struct chunk*t=(void*)((char*)(c+1)+n);*t=(struct chunk){c->bytes-n-sizeof(*c),1,c->next};c->next=t;c->bytes=n;}c->free=0;return c+1;}link=&c->next;}
 struct chunk*c=sbrk(n+sizeof(*c));if(c==(void*)-1)return 0;*c=(struct chunk){n,0,0};*link=c;return c+1;
}
void free(void*p){
 if(!p)return;struct chunk*c=(struct chunk*)p-1;c->free=1;
 for(struct chunk**link=&heap;*link;link=&(*link)->next){c=*link;if(!c->free)continue;
 while(c->next&&c->next->free&&(char*)(c+1)+c->bytes==(char*)c->next){c->bytes+=sizeof(*c)+c->next->bytes;c->next=c->next->next;}
 if(!c->next&&(char*)(c+1)+c->bytes==sbrk(0)){uint size=c->bytes+sizeof(*c);if(sbrk(-(int)size)!=(void*)-1)*link=0;break;}}
}
void *calloc(uint count,uint size){if(size&&count>0xffffffffu/size)return 0;uint n=count*size;char*p=malloc(n);if(p)for(uint i=0;i<n;i++)p[i]=0;return p;}
void *realloc(void*p,uint size){if(!p)return malloc(size);if(!size){free(p);return 0;}struct chunk*c=(struct chunk*)p-1;if(c->bytes>=size)return p;char*q=malloc(size);if(q){for(uint i=0;i<c->bytes;i++)q[i]=((char*)p)[i];free(p);}return q;}

#endif
