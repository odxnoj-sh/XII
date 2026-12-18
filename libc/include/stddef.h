#ifndef MX_STDDEF_H
#define MX_STDDEF_H
typedef unsigned int size_t;
typedef int ptrdiff_t;
typedef int wchar_t;
#define NULL ((void *)0)
#define offsetof(T,m) __builtin_offsetof(T,m)
#endif
