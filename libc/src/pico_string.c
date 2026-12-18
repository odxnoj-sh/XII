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
#include <stdint.h>

void *memcpy(void *dst0, const void *src0, size_t len0)
{
    char *dst = dst0;
    const char *src = src0;
    while (len0--)
        *dst++ = *src++;
    return dst0;
}

void *memmove(void *dst_void, const void *src_void, size_t length)
{
    char *dst = dst_void;
    const char *src = src_void;
    /* MINIXEL: use flat-address integer comparisons for disjoint objects. */
    if ((uintptr_t)src < (uintptr_t)dst &&
        (uintptr_t)dst - (uintptr_t)src < length) {
        src += length;
        dst += length;
        if (length) {
            do {
                *--dst = *--src;
            } while (--length);
        }
    } else {
        if (length) {
            do {
                *dst++ = *src++;
            } while (--length);
        }
    }
    return dst_void;
}

void *memset(void *m, int c, size_t n)
{
    char *s = (char *)m;
    if (n) {
        do {
            *s++ = (char)c;
        } while (--n);
    }
    return m;
}

int memcmp(const void *m1, const void *m2, size_t n)
{
    const unsigned char *s1 = m1;
    const unsigned char *s2 = m2;
    while (n--) {
        if (*s1 != *s2)
            return *s1 - *s2;
        s1++;
        s2++;
    }
    return 0;
}

void *memchr(const void *src_void, int c, size_t length)
{
    const unsigned char *src = (const unsigned char *)src_void;
    unsigned char d = c;
    while (length--) {
        if (*src == d)
            return (void *)src;
        src++;
    }
    return NULL;
}

size_t strlen(const char *str)
{
    const char *start = str;
    while (*str)
        str++;
    return str - start;
}

char *strchr(const char *s1, int i)
{
    const unsigned char *s = (const unsigned char *)s1;
    unsigned char c = i;
    while (*s && *s != c)
        s++;
    if (*s == c)
        return (char *)s;
    return NULL;
}

char *strrchr(const char *s, int i)
{
    const char *last = NULL;
    char c = i;
    if (c) {
        while ((s = strchr(s, c))) {
            last = s;
            s++;
        }
    } else {
        last = strchr(s, c);
    }
    return (char *)last;
}

size_t strspn(const char *s1, const char *s2)
{
    const char *s = s1;
    const char *c;
    while (*s1) {
        for (c = s2; *c; c++) {
            if (*s1 == *c)
                goto found;
        }
        if (*c == '\0')
            break;
    found:
        s1++;
    }
    return s1 - s;
}

size_t strcspn(const char *s1, const char *s2)
{
    const char *s = s1;
    const char *c;
    while (*s1) {
        for (c = s2; *c; c++) {
            if (*s1 == *c)
                goto end;
        }
        s1++;
    }
end:
    return s1 - s;
}

char *strcpy(char *dst0, const char *src0)
{
    char *s = dst0;
    while ((*dst0++ = *src0++))
        ;
    return s;
}

int strcmp(const char *s1, const char *s2)
{
    while (*s1 != '\0' && *s1 == *s2) {
        s1++;
        s2++;
    }
    return (*(const unsigned char *)s1) - (*(const unsigned char *)s2);
}
