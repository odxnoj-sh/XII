#include "k.h"

void cpubrand(char *s)
{
	uint r[4], first = 0, n = 0;
	asm volatile ("cpuid":"=a"(r[0]), "=b"(r[1]), "=c"(r[2]), "=d"(r[3]):"a"(0x80000000u));
	*s = 0;
	if (r[0] < 0x80000004u)
		return;
	for (uint i = 0; i < 3; i++) {
		asm volatile ("cpuid":"=a"(r[0]), "=b"(r[1]), "=c"(r[2]), "=d"(r[3]):"a"(0x80000002u + i));
		memcpy(s + i * 16, r, 16);
	}
	s[48] = 0;
	while (s[first] == ' ')
		first++;
	for (uint i = first; s[i]; i++)
		if (s[i] != ' ' || (s[i + 1] && s[i + 1] != ' '))
			s[n++] = s[i];
	s[n] = 0;
}
