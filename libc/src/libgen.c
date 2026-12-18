/* MINIXEL path helpers; modify writable input in place. */
#include <libgen.h>
#include <string.h>
static char dot[] = ".";
static char slash[] = "/";
char *basename(char *s)
{
    if (!s || !*s) return dot;
    size_t n = strlen(s);
    while (n && s[n-1] == '/') n--;
    if (!n) return slash;
    s[n] = 0;
    while (n && s[n-1] != '/') n--;
    return s+n;
}
char *dirname(char *s)
{
    if (!s || !*s) return dot;
    size_t n = strlen(s);
    while (n && s[n-1] == '/') n--;
    if (!n) return slash;
    while (n && s[n-1] != '/') n--;
    if (!n) return dot;
    while (n && s[n-1] == '/') n--;
    if (!n) return slash;
    s[n] = 0;
    return s;
}
