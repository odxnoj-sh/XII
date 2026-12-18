#include <glob.h>
#include <fnmatch.h>
#include <dirent.h>
#include <sys/stat.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <errno.h>
#define MAXMATCH 512
#define MAXDEPTH 16
struct walk {glob_t *g;int flags;int (*err)(const char*,int);};
static int save(struct walk*w,const char*p,int isdir){
 glob_t*g=w->g;if(g->gl_pathc==MAXMATCH)return GLOB_NOSPACE;
 size_t n=strlen(p);int mark=(w->flags&GLOB_MARK)&&isdir&&n&&p[n-1]!='/';
 char *s=malloc(n+mark+1);if(!s)return GLOB_NOSPACE;memcpy(s,p,n);if(mark)s[n++]='/';s[n]=0;
 char **v=realloc(g->gl_pathv,(g->gl_offs+g->gl_pathc+2)*sizeof(char*));if(!v){free(s);return GLOB_NOSPACE;}
 g->gl_pathv=v;v[g->gl_offs+g->gl_pathc++]=s;v[g->gl_offs+g->gl_pathc]=0;return 0;
}
static int join(char*out,const char*prefix,const char*name){size_t a=strlen(prefix),b=strlen(name);int sep=a&&prefix[a-1]!='/';if(a+b+sep>=PATH_MAX)return -1;memcpy(out,prefix,a);if(sep)out[a++]='/';memcpy(out+a,name,b+1);return 0;}
static int expand(struct walk*w,const char*prefix,const char*p,int depth){
 if(depth>MAXDEPTH)return GLOB_NOSPACE;
 if(!*p){struct stat st;if(stat(*prefix?prefix:".",&st))return 0;return save(w,*prefix?prefix:".",S_ISDIR(st.st_mode));}
 char pat[PATH_MAX];size_t n=strcspn(p,"/");if(n>=sizeof(pat))return GLOB_NOSPACE;memcpy(pat,p,n);pat[n]=0;
 const char*next=p+n;int trailing=*next!=0;while(*next=='/')next++;
 /* Literal components, including . and .., are resolved by the kernel. */
 char literal[PATH_MAX];int meta=0,k=0;for(size_t i=0;i<n;i++){char c=pat[i];if(c=='\\'&&!(w->flags&GLOB_NOESCAPE)&&i+1<n)c=pat[++i];else if(c=='*'||c=='?'||c=='[')meta=1;literal[k++]=c;}literal[k]=0;
 char path[PATH_MAX];struct stat st;
 if(!meta){if(join(path,prefix,literal))return GLOB_NOSPACE;if(stat(path,&st))return 0;if(trailing&&!S_ISDIR(st.st_mode))return 0;if(*next)return expand(w,path,next,depth+1);if(trailing&&path[strlen(path)-1]!='/'){if(strlen(path)+1>=PATH_MAX)return GLOB_NOSPACE;strcat(path,"/");}return save(w,path,S_ISDIR(st.st_mode));}
 DIR*d=opendir(*prefix?prefix:".");if(!d){int e=errno;return ((w->err&&w->err(*prefix?prefix:".",e))||(w->flags&GLOB_ERR))?GLOB_ABORTED:0;}
 int ret=0;for(;;){errno=0;struct dirent*ent=readdir(d);if(!ent){if(errno&&((w->err&&w->err(*prefix?prefix:".",errno))||(w->flags&GLOB_ERR)))ret=GLOB_ABORTED;break;}
 if(!strcmp(ent->d_name,".")||!strcmp(ent->d_name,".."))continue;
 if(fnmatch(pat,ent->d_name,FNM_PERIOD|((w->flags&GLOB_NOESCAPE)?FNM_NOESCAPE:0)))continue;
 if(join(path,prefix,ent->d_name)){ret=GLOB_NOSPACE;break;}
 if(stat(path,&st))continue;if(trailing&&!S_ISDIR(st.st_mode))continue;
 if(*next)ret=expand(w,path,next,depth+1);else{if(trailing){if(strlen(path)+1>=PATH_MAX){ret=GLOB_NOSPACE;break;}strcat(path,"/");}ret=save(w,path,S_ISDIR(st.st_mode));}if(ret)break;
 }
 closedir(d);return ret;
}
static int compare(const void*a,const void*b){return strcmp(*(char*const*)a,*(char*const*)b);}
void globfree(glob_t*g){if(g->gl_pathv){for(size_t i=0;i<g->gl_pathc;i++)free(g->gl_pathv[g->gl_offs+i]);free(g->gl_pathv);}g->gl_pathv=0;g->gl_pathc=0;}
int glob(const char*p,int flags,int (*err)(const char*,int),glob_t*g){
 if(!g||!p||flags&~127)return GLOB_ABORTED;
 int append=flags&GLOB_APPEND;
 if(append&&!g->gl_pathv)return GLOB_ABORTED;
 if(!append){g->gl_pathc=0;g->gl_pathv=0;if(!(flags&GLOB_DOOFFS))g->gl_offs=0;}
 if(g->gl_offs>MAXMATCH||g->gl_pathc>MAXMATCH)return GLOB_NOSPACE;
 if(!*p)return GLOB_NOMATCH;
 glob_t part;part.gl_pathc=0;part.gl_offs=0;part.gl_pathv=calloc(1,sizeof(char*));if(!part.gl_pathv)return GLOB_NOSPACE;
 struct walk w={&part,flags,err};const char *q=p;while(*q=='/')q++;int ret=expand(&w,q!=p?"/":"",q,0);
 if(!ret&&!part.gl_pathc){if(flags&GLOB_NOCHECK)ret=save(&w,p,0);else ret=GLOB_NOMATCH;}
 if(ret){globfree(&part);return ret;}
 if(part.gl_pathc>MAXMATCH-g->gl_pathc){globfree(&part);return GLOB_NOSPACE;}
 if(!(flags&GLOB_NOSORT))qsort(part.gl_pathv,part.gl_pathc,sizeof(char*),compare);
 size_t old=g->gl_pathc, count=old+part.gl_pathc;
 char **v=calloc(g->gl_offs+count+1,sizeof(char*));if(!v){globfree(&part);return GLOB_NOSPACE;}
 if(old)memcpy(v+g->gl_offs,g->gl_pathv+g->gl_offs,old*sizeof(char*));
 memcpy(v+g->gl_offs+old,part.gl_pathv,part.gl_pathc*sizeof(char*));
 free(part.gl_pathv);free(g->gl_pathv);g->gl_pathv=v;g->gl_pathc=count;return 0;
}
