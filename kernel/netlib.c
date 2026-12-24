#include "k.h"
__SIZE_TYPE__ strlen(const char *s)
{
	return len(s);
}

void *memmove(void *d, const void *s, __SIZE_TYPE__ n)
{
	if (d <= s)
		return memcpy(d, s, n);
	while (n) {
		--n;
		((char *) d)[n] = ((const char *) s)[n];
	} return d;
}

int strncmp(const char *a, const char *b, __SIZE_TYPE__ n)
{
	while (n--) {
		int c = (uchar) *a - (uchar) *b;
		if (c || !*a)
			return c;
		a++;
		b++;
	}
	return 0;
}

char *strncpy(char *d, const char *s, __SIZE_TYPE__ n)
{
	char *r = d;
	while (n--) {
		*d++ = *s;
		if (*s)
			s++;
	}
	return r;
}

int atoi(const char *s)
{
	int v = 0;
	while (*s >= '0' && *s <= '9') {
		if (v > (2147483647 - (*s - '0')) / 10)
			return -1;
		v = 10 * v + *s++ - '0';
	}
	return v;
}

uint sys_now(void)
{
	return ticks * 10;
}

uint netrand(void)
{
	static uint x;
	uint lo, hi;
	asm volatile ("rdtsc":"=a" (lo), "=d"(hi));
	x = (x ^ lo ^ hi) * 1664525 + 1013904223;
	return x;
}
int strcmp(const char *a,const char *b)
{
    while(*a && *a==*b){a++;b++;}
    return (uchar)*a-(uchar)*b;
}
