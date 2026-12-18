#include <stdlib.h>
#include <unistd.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <limits.h>
#include <errno.h>
#include <string.h>
char *realpath(const char *path,char *resolved){
 char pending[PATH_MAX],out[PATH_MAX],target[PATH_MAX],work[PATH_MAX];
 size_t len,n;int hops=0;struct stat st;
 if(!path||!*path){errno=ENOENT;return NULL;}
 if(strlen(path)>=PATH_MAX){errno=ENAMETOOLONG;return NULL;}
 strcpy(pending,path);
 if(*path=='/')strcpy(out,"/");else if(!getcwd(out,sizeof(out)))return NULL;
 char *p=pending;
 while(*p){while(*p=='/')p++;if(!*p)break;
  char *q=p;while(*q&&*q!='/')q++;n=q-p;
  if(n>NAME_MAX){errno=ENAMETOOLONG;return NULL;}
  if(n==1&&p[0]=='.'){p=q;continue;}
  if(n==2&&p[0]=='.'&&p[1]=='.'){char *s=strrchr(out,'/');if(s==out)out[1]=0;else *s=0;p=q;continue;}
  len=strlen(out);size_t z=len+(len>1);if(z+n>=PATH_MAX){errno=ENAMETOOLONG;return NULL;}
  strcpy(work,out);if(len>1)work[len]='/';memcpy(work+z,p,n);work[z+n]=0;
  if(lstat(work,&st)<0)return NULL;
  if(S_ISLNK(st.st_mode)){
   if(++hops>16){errno=ELOOP;return NULL;}
   ssize_t k=readlink(work,target,sizeof(target)-1);if(k<0)return NULL;
   if(!k){errno=ENOENT;return NULL;}target[k]=0;
   size_t tail=strlen(q);if((size_t)k+tail>=PATH_MAX){errno=ENAMETOOLONG;return NULL;}
   memcpy(target+k,q,tail+1);strcpy(pending,target);p=pending;if(*p=='/')strcpy(out,"/");continue;
  }
  if(*q){if(!S_ISDIR(st.st_mode)){errno=ENOTDIR;return NULL;}if(faccessat(AT_FDCWD,work,X_OK,AT_EACCESS)<0)return NULL;}
  strcpy(out,work);p=q;
 }
 if(stat(out,&st)<0)return NULL;
 if(!resolved){resolved=malloc(strlen(out)+1);if(!resolved)return NULL;}
 strcpy(resolved,out);return resolved;
}
