#ifndef MX_WCHAR_H
#define MX_WCHAR_H
#include <stddef.h>
typedef unsigned int wint_t;
typedef struct { unsigned int code, minimum, need; } mbstate_t;
#define WEOF ((wint_t)-1)
#define WCHAR_MIN (-2147483647-1)
#define WCHAR_MAX 2147483647
int mbsinit(const mbstate_t *);
size_t mbrtowc(wchar_t *,const char *,size_t,mbstate_t *);
size_t mbrlen(const char *,size_t,mbstate_t *);
size_t wcrtomb(char *,wchar_t,mbstate_t *);
size_t mbsrtowcs(wchar_t *,const char **,size_t,mbstate_t *);
size_t wcsrtombs(char *,const wchar_t **,size_t,mbstate_t *);
size_t wcslen(const wchar_t *);
wchar_t *wcscpy(wchar_t *,const wchar_t *);wchar_t *wcsncpy(wchar_t *,const wchar_t *,size_t);
wchar_t *wcscat(wchar_t *,const wchar_t *);wchar_t *wcsncat(wchar_t *,const wchar_t *,size_t);
int wcscmp(const wchar_t *,const wchar_t *);int wcsncmp(const wchar_t *,const wchar_t *,size_t);
wchar_t *wcschr(const wchar_t *,wchar_t);wchar_t *wcsrchr(const wchar_t *,wchar_t);
wchar_t *wcsstr(const wchar_t *,const wchar_t *);wchar_t *wcspbrk(const wchar_t *,const wchar_t *);
size_t wcsspn(const wchar_t *,const wchar_t *);size_t wcscspn(const wchar_t *,const wchar_t *);
wchar_t *wcstok(wchar_t *,const wchar_t *,wchar_t **);
wchar_t *wmemcpy(wchar_t *,const wchar_t *,size_t);wchar_t *wmemmove(wchar_t *,const wchar_t *,size_t);
wchar_t *wmemset(wchar_t *,wchar_t,size_t);wchar_t *wmemchr(const wchar_t *,wchar_t,size_t);
int wmemcmp(const wchar_t *,const wchar_t *,size_t);
size_t wcsnlen(const wchar_t *,size_t);wchar_t *wcsdup(const wchar_t *);
#endif
