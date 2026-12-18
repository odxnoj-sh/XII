#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <string.h>
#include <errno.h>
#include <limits.h>
#include <minixel.h>
static unsigned seq;
static int make(char *p,int dir){
 size_t n,z;unsigned seed,v;int rc;
 if(!p){errno=EINVAL;return -1;}n=strlen(p);z=n;
 while(z&&p[z-1]=='X')z--;
 if(n-z<6||n>=PATH_MAX){errno=EINVAL;return -1;}
 seed=(unsigned)getpid()*2654435761U+mx_monoticks();
 for(int i=0;i<256;i++){
  v=seed+seq++*1664525U;
  for(size_t j=z;j<n;j++){v=v*1664525U+1013904223U;p[j]="abcdefghijklmnopqrstuvwxyz0123456789"[(v>>16)%36];}
  rc=dir?mkdir(p,0700):open(p,O_CREAT|O_EXCL|O_RDWR,0600);
  if(rc>=0)return rc;
  if(errno!=EEXIST)break;
 }
 memset(p+z,'X',n-z);return -1;
}
int mkstemp(char*p){return make(p,0);}
char *mkdtemp(char*p){return make(p,1)<0?NULL:p;}
void *reallocarray(void*p,size_t n,size_t s){if(s&&n>UINT_MAX/s){errno=ENOMEM;return NULL;}return realloc(p,n*s);}
