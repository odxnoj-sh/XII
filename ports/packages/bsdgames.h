#include <sys/cdefs.h>
#include <sys/types.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>
#include <endian.h>
#include <err.h>
#undef __RCSID
#define __RCSID(x)
#undef __COPYRIGHT
#define __COPYRIGHT(x)
#define HAVE_sig_t 1
#define OXTABS 0
#define INFTIM -1
#define BE32TOH(x) ((x)=be32toh(x))
#define BE64TOH(x) ((x)=be64toh(x))
#ifndef CTRL
#define CTRL(x) ((x)&31)
#endif
char *fgetln(FILE *,size_t *);
#define srandomdev() srandom(arc4random())
#define getline game_getline
static inline int getw(FILE *f) { int n; return fread(&n,sizeof(n),1,f)==1 ? n : EOF; }
static inline int putw(int n,FILE *f) { return fwrite(&n,sizeof(n),1,f)==1 ? 0 : EOF; }
