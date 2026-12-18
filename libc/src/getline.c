#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <errno.h>
#include <limits.h>
ssize_t getdelim(char **line,size_t *cap,int delim,FILE *f)
{
    if (!line || !cap || !f) { errno=EINVAL; return -1; }
    if (!*line) *cap=0;
    size_t n=0;
    int c;
    for (;;) {
        if (*cap<=n+1) {
            size_t z=*cap;
            if (z<128) z=128;
            else if (z>2147483647U/2) { errno=EOVERFLOW; return -1; }
            else z*=2;
            char *p=realloc(*line,z);
            if (!p) return -1;
            *line=p; *cap=z;
        }
        c=fgetc(f);
        if(c==EOF) {
            (*line)[n]=0;
            if(ferror(f) || !n) return -1;
            break;
        }
        (*line)[n++]=c;
        if(c==(unsigned char)delim) break;
    }
    (*line)[n]=0;
    return n;
}
ssize_t getline(char **line,size_t *cap,FILE *f) { return getdelim(line,cap,'\n',f); }
