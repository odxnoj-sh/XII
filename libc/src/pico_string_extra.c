/* Portable size-oriented implementations from Picolibc libc/string.
 * Copyright (c) 1994 Cygnus Support. All rights reserved.
 * Redistribution and use in source and binary forms are permitted
 * provided that the above copyright notice and this paragraph are
 * duplicated in all such forms and that any documentation,
 * and/or other materials related to such distribution and use acknowledge
 * that the software was developed at Cygnus Support, Inc.
 * Cygnus Support, Inc. may not be used to endorse or promote products
 * derived from this software without specific prior written permission.
 * THIS SOFTWARE IS PROVIDED ``AS IS'' AND WITHOUT ANY EXPRESS OR
 * IMPLIED WARRANTIES, INCLUDING, WITHOUT LIMITATION, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE.
 * See libc/PICOLIBC-NOTICE for upstream blob identifiers and adaptations.
 */
#include <string.h>
char *strcat(char *restrict s1, const char *restrict s2)
{
    char *s = s1;
    while (*s1) s1++;
    while ((*s1++ = *s2++)) ;
    return s;
}
char *strncpy(char *restrict dst0, const char *restrict src0, size_t count)
{
    char *dscan = dst0;
    const char *sscan = src0;
    while (count > 0) {
        --count;
        if ((*dscan++ = *sscan++) == '\0') break;
    }
    while (count-- > 0) *dscan++ = '\0';
    return dst0;
}
int strncmp(const char *s1, const char *s2, size_t n)
{
    if (n == 0) return 0;
    while (n-- != 0 && *s1 == *s2) {
        if (n == 0 || *s1 == '\0') break;
        s1++; s2++;
    }
    return (*(unsigned char *)s1) - (*(unsigned char *)s2);
}
char *strpbrk(const char *s1, const char *s2)
{
    const char *c = s2;
    while (*s1) {
        for (c = s2; *c; c++) {
            if (*s1 == *c) return (char *)s1;
        }
        s1++;
    }
    return (char *)NULL;
}

char *strncat(char *restrict s1, const char *restrict s2, size_t n)
{
    char *s=s1;
    while(*s1) s1++;
    while(n--!=0 && (*s1++=*s2++)) {
        if(n==0) *s1='\0';
    }
    return s;
}
