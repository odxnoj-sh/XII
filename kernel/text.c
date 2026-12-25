#include "k.h"
int len(const char *s)
{
	int n = 0;
	while (s[n])
		n++;
	return n;
}

int eq(const char *a, const char *b)
{
	while (*a && *a == *b)
		a++, b++;
	return *a == *b;
}

void copy(char *d, const char *s, int n)
{
	if (n <= 0)
		return;
	while (n > 1 && *s)
		*d++ = *s++, n--;
	*d = 0;
}

void word(struct buf *b, const char *s)
{
	char *p = b->p;
	uint n = b->n, cap = b->cap;
	while (*s && n < cap)
		p[n++] = *s++;
	b->n = n;
}

void num(struct buf *b, uint v)
{
	char s[12];
	int n = 0;
	do {
		s[n++] = '0' + v % 10;
		v /= 10;
	} while (v);
	while (n && b->n < b->cap)
		b->p[b->n++] = s[--n];
}

void field(struct buf *b, const char *s, uint v)
{
	word(b, s);
	word(b, " ");
	num(b, v);
	word(b, "\n");
}
