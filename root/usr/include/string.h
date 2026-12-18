#ifndef MX_STRING_H
#define MX_STRING_H
#include <stddef.h>
void *memcpy(void *,const void *,size_t);
void *memmove(void *,const void *,size_t);
void *memset(void *,int,size_t);
int memcmp(const void *,const void *,size_t);
void *memchr(const void *,int,size_t);
size_t strlen(const char *);
size_t strnlen(const char *,size_t);
char *strcpy(char *,const char *);
char *strncpy(char *,const char *,size_t);
char *strcat(char *,const char *);
char *strncat(char *,const char *,size_t);
int strcmp(const char *,const char *);
int strncmp(const char *,const char *,size_t);
char *strchr(const char *,int);
char *strrchr(const char *,int);
char *strstr(const char *,const char *);
char *strdup(const char *);
char *strerror(int);
char *strsignal(int);
size_t strspn(const char *,const char *);
size_t strcspn(const char *,const char *);
char *strtok(char *,const char *);
int strcasecmp(const char *,const char *);
int strncasecmp(const char *,const char *,size_t);
char *strpbrk(const char *,const char *); char *strndup(const char *,size_t);
char *strtok_r(char *,const char *,char **); int strcoll(const char *,const char *);
size_t strxfrm(char *,const char *,size_t);
void *memccpy(void *,const void *,int,size_t);
void *mempcpy(void *,const void *,size_t);
size_t strlcpy(char *,const char *,size_t);
size_t strlcat(char *,const char *,size_t);
char *strchrnul(const char *,int);
char *stpcpy(char *,const char *);
char *stpncpy(char *,const char *,size_t);
#endif
