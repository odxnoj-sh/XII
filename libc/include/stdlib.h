#ifndef MX_STDLIB_H
#define MX_STDLIB_H
#include <stddef.h>
#include <stdint.h>
#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1
size_t __mx_mb_cur_max(void);
#define MB_CUR_MAX (__mx_mb_cur_max())
#define RAND_MAX 2147483647
void *malloc(size_t); void *calloc(size_t,size_t); void *realloc(void *,size_t); void free(void *);
int system(const char *);
void exit(int); void _Exit(int); void abort(void); int atexit(void (*)(void));
char *getenv(const char *);
int atoi(const char *); long atol(const char *);
long strtol(const char *,char **,int); unsigned long strtoul(const char *,char **,int);
int abs(int); long labs(long);
void srand(unsigned int); int rand(void);
void qsort(void *,size_t,size_t,int (*)(const void *,const void *));
void *bsearch(const void *,const void *,size_t,size_t,int (*)(const void *,const void *));
long long strtoll(const char *,char **,int); unsigned long long strtoull(const char *,char **,int);
long long atoll(const char *); long long llabs(long long);
long strtol(const char *,char **,int);
long long strtoll(const char *,char **,int);
unsigned long strtoul(const char *,char **,int);
unsigned long long strtoull(const char *,char **,int);
long long strtoimax(const char *,char **,int);
unsigned long long strtoumax(const char *,char **,int);
intmax_t imaxabs(intmax_t);
typedef struct {long long quot,rem;} imaxdiv_t;
imaxdiv_t imaxdiv(intmax_t,intmax_t);
double strtod(const char *,char **); float strtof(const char *,char **); double atof(const char *);
typedef struct {int quot,rem;} div_t;
typedef struct {long quot,rem;} ldiv_t;
typedef struct {long long quot,rem;} lldiv_t;
div_t div(int,int); ldiv_t ldiv(long,long); lldiv_t lldiv(long long,long long);
int setenv(const char *,const char *,int); int unsetenv(const char *); int clearenv(void); int putenv(char *);
int mkstemp(char *); char *mkdtemp(char *);
void *reallocarray(void *,size_t,size_t);
char *realpath(const char*,char*);
#endif
