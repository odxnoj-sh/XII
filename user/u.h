#include "abi.h"
#ifdef XII_AMD64
#define env environ
#endif
extern char **env;
#ifdef XII_AMD64
typedef unsigned long syscall_arg;
#include <mxabi.h>
#define S(n,a,b,c) x_##n((long)(a),(long)(b),(long)(c))
#else
typedef uint syscall_arg;
int sys(int, syscall_arg, syscall_arg, syscall_arg);
#define S(n,a,b,c) sys(n,(syscall_arg)(a),(syscall_arg)(b),(syscall_arg)(c))
#endif
#define open(p,f) S(OPEN,p,f,0)
#define close(f) S(CLOSE,f,0,0)
#define read(f,b,n) S(READ,f,b,n)
#define write(f,b,n) S(WRITE,f,b,n)
#define fork() S(FORK,0,0,0)
#define vfork() S(FORK,1,0,0)
#define exec(p,a,e) S(EXEC,p,a,e)
#define wait(p,s) S(WAIT,p,s,0)
#define stat(p,s) S(STAT,p,s,0)
#define readdir(f,d) S(READDIR,f,d,1)
#define dup(f,d) S(DUP,f,d,0)
int len(const char *);
int eq(const char *, const char *);
int cmp(const char *, const char *);
int put(int, const char *);
int send(int, const void *, int);
void number(int, uint);
int integer(const char *);
int stream(int, int);
int show(const char *);
void exit(int) __attribute__((noreturn));
char *getenv(const char *);
int join(char *, int, const char *, const char *);
int starts(const char *, const char *);
int clamp(int, int, int);
int fmtint(char *, int);
int copystr(char *, int, const char *);
void copybytes(void *, const void *, int);
int readn(int, void *, int);
char *readfile(const char *, int *);
int reserve(void *, int *, int, int);
char *duplicate(const char *);
int readtext(const char *, char *, int);
int confline(char **, char **, char **);
void closerest(void);
int run(char **, char **);
int main(int, char **);
#ifdef XII_AMD64
void *sbrk(long);void *malloc(unsigned long);void *calloc(unsigned long,unsigned long);void *realloc(void*,unsigned long);void free(void*);
#else
void *sbrk(int);void *malloc(uint);void *calloc(uint,uint);void *realloc(void*,uint);void free(void*);

#endif
