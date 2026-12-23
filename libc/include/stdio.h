#ifndef MX_STDIO_H
#define MX_STDIO_H
#include <stddef.h>
#include <stdarg.h>
#define EOF (-1)
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#define BUFSIZ 4096
#define FILENAME_MAX 192
typedef struct mx_file FILE;
extern FILE *stdin; extern FILE *stdout; extern FILE *stderr;
FILE *fopen(const char *,const char *); int fclose(FILE *);
FILE *fmemopen(void *,size_t,const char *); FILE *open_memstream(char **,size_t *);
FILE *freopen(const char *,const char *,FILE *); FILE *tmpfile(void);
#define _IONBF 0
#define _IOFBF 1
#define _IOLBF 2
int setvbuf(FILE *,char *,int,size_t); void setbuf(FILE *,char *);
size_t fread(void *,size_t,size_t,FILE *); size_t fwrite(const void *,size_t,size_t,FILE *);
int fgetc(FILE *); int fputc(int,FILE *); char *fgets(char *,int,FILE *); int fputs(const char *,FILE *);
int getchar(void); int putchar(int); int puts(const char *);
int fflush(FILE *); int feof(FILE *); int ferror(FILE *); void clearerr(FILE *); int fileno(FILE *);
long ftell(FILE *); int fseek(FILE *,long,int); void rewind(FILE *);
typedef long fpos_t; int fgetpos(FILE *,fpos_t *); int fsetpos(FILE *,const fpos_t *);
int snprintf(char *,size_t,const char *,...); int vsnprintf(char *,size_t,const char *,va_list);
int sprintf(char *,const char *,...); int vsprintf(char *,const char *,va_list);
int printf(const char *,...); int fprintf(FILE *,const char *,...); int vprintf(const char *,va_list); int vfprintf(FILE *,const char *,va_list);
int remove(const char *); int rename(const char *,const char *); void perror(const char *);
int ungetc(int,FILE *);
#include <unistd.h>
ssize_t getline(char **,size_t *,FILE *);
ssize_t getdelim(char **,size_t *,int,FILE *);
FILE *fdopen(int,const char *);
#define getc(f) fgetc(f)
#define putc(c,f) fputc(c,f)
int renameat(int,const char*,int,const char*);
int scanf(const char*,...);int fscanf(FILE*,const char*,...);int sscanf(const char*,const char*,...);
int vscanf(const char*,va_list);int vfscanf(FILE*,const char*,va_list);int vsscanf(const char*,const char*,va_list);
int asprintf(char**,const char*,...);int vasprintf(char**,const char*,va_list);
int dprintf(int,const char*,...);int vdprintf(int,const char*,va_list);
FILE *popen(const char *,const char *);
int pclose(FILE *);
#endif
