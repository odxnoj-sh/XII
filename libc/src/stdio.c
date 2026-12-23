#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <errno.h>
#include <limits.h>


struct mx_file {
 int fd,mode,err,eof,owned,pushed,pushbyte;
 int started,chosen,policy,bufowned,dir;
 size_t cap,at,used;
 unsigned char *buf;
 struct mx_file *next;
 int memkind,memowned,append;
 size_t mempos,memlen,memcap;
 unsigned char *membuf;
 char **publishbuf;
 size_t *publishlen;
};
static FILE in={0,1},out={1,2},error={2,2};
FILE *stdin=&in; FILE *stdout=&out; FILE *stderr=&error;
static FILE *streams;
static int usable(FILE*f){return f&&(f->memkind||f->fd>=0);}
static int mempublish(FILE*f){
 if(f->memkind==2){f->membuf[f->memlen]=0;*f->publishbuf=(char*)f->membuf;*f->publishlen=f->memlen;}
 else if(f->mode&2){if(f->memlen<f->memcap)f->membuf[f->memlen]=0;}
 return 0;
}
static int parse(const char*m,int*flags,int*mode){
 if(!m||!*m){errno=EINVAL;return -1;}
 switch(*m++){case 'r':*mode=1;*flags=O_RDONLY;break;case 'w':*mode=2;*flags=O_WRONLY|O_CREAT|O_TRUNC;break;case 'a':*mode=2;*flags=O_WRONLY|O_CREAT|O_APPEND;break;default:errno=EINVAL;return -1;}
 int plus=0,binary=0,exclusive=0;
 while(*m){if(*m=='+'&&!plus)plus=1;else if(*m=='b'&&!binary)binary=1;else if(*m=='x'&&!exclusive&&(*flags&O_TRUNC))exclusive=1;else{errno=EINVAL;return -1;}m++;}
 if(plus){*mode=3;*flags=(*flags&~3)|O_RDWR;}if(exclusive)*flags|=O_EXCL;return 0;
}
static void enlist(FILE*f,int fd,int mode){f->fd=fd;f->mode=mode;f->owned=1;f->next=streams;streams=f;}
FILE *fopen(const char*p,const char*m){int flags,mode;if(!p){errno=EINVAL;return NULL;}if(parse(m,&flags,&mode)<0)return NULL;FILE*f=calloc(1,sizeof(FILE));if(!f)return NULL;int fd=open(p,flags,0666);if(fd<0){free(f);return NULL;}enlist(f,fd,mode);return f;}
FILE *fdopen(int fd,const char*m){int flags,mode;if(parse(m,&flags,&mode)<0)return NULL;if(flags&O_EXCL){errno=EINVAL;return NULL;}int old=fcntl(fd,F_GETFL);if(old<0)return NULL;
 if(((mode&1)&&(old&3)==O_WRONLY)||((mode&2)&&(old&3)==O_RDONLY)){errno=EINVAL;return NULL;}
 FILE*f=calloc(1,sizeof(FILE));if(!f)return NULL;if((flags&O_APPEND)&&!(old&O_APPEND)&&fcntl(fd,F_SETFL,old|O_APPEND)<0){free(f);return NULL;}enlist(f,fd,mode);return f;
}
FILE *fmemopen(void *buf,size_t size,const char *m){
 int flags,mode;if(!size||size>2147483647U||parse(m,&flags,&mode)<0||(flags&O_EXCL)){errno=EINVAL;return NULL;}
 FILE*f=calloc(1,sizeof(FILE));if(!f)return NULL;
 if(!buf){buf=calloc(1,size);if(!buf){free(f);return NULL;}f->memowned=1;}
 enlist(f,-1,mode);f->memkind=1;f->membuf=buf;f->memcap=size;f->append=!!(flags&O_APPEND);
 if(flags&O_TRUNC){f->membuf[0]=0;f->memlen=0;}
 else if(f->append){f->memlen=strnlen((char*)buf,size);f->mempos=f->memlen;}
 else f->memlen=size;
 return f;
}
FILE *open_memstream(char **buf,size_t *len){
 if(!buf||!len){errno=EINVAL;return NULL;}FILE*f=calloc(1,sizeof(FILE));if(!f)return NULL;
 f->membuf=malloc(64);if(!f->membuf){free(f);return NULL;}
 enlist(f,-1,2);f->memkind=2;f->memcap=64;f->publishbuf=buf;f->publishlen=len;f->membuf[0]=0;return f;
}
static size_t memread(FILE*f,char*b,size_t total){size_t i=0;if(f->pushed){b[i++]=f->pushbyte;f->pushed=0;}
 size_t n=f->mempos<f->memlen?f->memlen-f->mempos:0;if(n>total-i)n=total-i;
 if(n){memcpy(b+i,f->membuf+f->mempos,n);f->mempos+=n;i+=n;}
 if(i<total)f->eof=1;return i;}
static int memreserve(FILE*f,size_t need){if(need<=f->memcap)return 0;if(f->memkind!=2||need>2147483647U){errno=ENOSPC;f->err=1;return -1;}size_t n=f->memcap;
 while(n<need){if(n>1073741823U){n=need;break;}n*=2;}
 unsigned char*p=realloc(f->membuf,n);if(!p){f->err=1;return -1;}f->membuf=p;f->memcap=n;return 0;}
static size_t memwrite(FILE*f,const char*b,size_t total){
 if(f->append)f->mempos=f->memlen;else if(f->pushed&&f->mempos)f->mempos--;f->pushed=0;
 if(total>2147483647U-f->mempos){errno=EOVERFLOW;f->err=1;return 0;}
 if(f->memkind==2){if(memreserve(f,f->mempos+total+1)<0)return 0;}
 else if(total>f->memcap-f->mempos){total=f->memcap-f->mempos;errno=ENOSPC;f->err=1;}
 if(!total)return 0;if(f->mempos>f->memlen)memset(f->membuf+f->memlen,0,f->mempos-f->memlen);
 memcpy(f->membuf+f->mempos,b,total);f->mempos+=total;if(f->mempos>f->memlen)f->memlen=f->mempos;
 if(f->memkind==2||f->memlen<f->memcap)f->membuf[f->memlen]=0;
 return total;
}
static int flushout(FILE*f){size_t i=0;while(i<f->used){int r=write(f->fd,f->buf+i,f->used-i);if(r<=0){if(!r)errno=EIO;f->err=1;if(i){memmove(f->buf,f->buf+i,f->used-i);f->used-=i;}return EOF;}i+=r;}f->at=f->used=0;return 0;}
static size_t unread(FILE*f){return (f->dir==1?f->used-f->at:0)+f->pushed;}
static int syncin(FILE*f){size_t n=unread(f);if(n&&lseek(f->fd,-(long)n,SEEK_CUR)<0&&errno!=ESPIPE){f->err=1;return EOF;}f->at=f->used=0;f->pushed=0;return 0;}
static int flushone(FILE*f){if(!usable(f)){errno=EINVAL;return EOF;}if(f->memkind)return mempublish(f);if(f->dir==2)return flushout(f);if(f->dir==1)return lseek(f->fd,0,SEEK_CUR)<0&&errno==ESPIPE?0:syncin(f);return 0;}
int fflush(FILE*f){if(f)return flushone(f);int err=0,saved=0;FILE*a[3]={stdin,stdout,stderr};for(int i=0;i<3;i++)if(a[i]->fd>=0&&a[i]->dir==2&&flushout(a[i])<0){err=EOF;saved=errno;}for(FILE*p=streams;p;p=p->next)if((p->memkind==2?mempublish(p):p->dir==2?flushone(p):0)<0){err=EOF;saved=errno;}if(err)errno=saved;return err;}
int setvbuf(FILE*f,char*b,int mode,size_t n){if(!usable(f)||f->started||(mode!=_IONBF&&mode!=_IOFBF&&mode!=_IOLBF)||((mode!=_IONBF)&&(!n||n>1048576U))){errno=EINVAL;return -1;}
 f->chosen=1;if(f->memkind){f->policy=mode;return 0;}unsigned char*p=0;int own=0;if(mode!=_IONBF){p=(unsigned char*)b;if(!p){p=malloc(n);if(!p)return -1;own=1;}}
 if(f->bufowned)free(f->buf);f->buf=p;f->bufowned=own;f->cap=mode==_IONBF?0:n;f->policy=mode;return 0;
}
void setbuf(FILE*f,char*b){setvbuf(f,b,b?_IOFBF:_IONBF,BUFSIZ);}
static int closefd(FILE*f){int r=0,saved=0;if(f->dir==2&&flushout(f)<0){r=EOF;saved=errno;}if(close(f->fd)<0&&!r){r=EOF;saved=errno;}f->fd=-1;if(f->bufowned)free(f->buf);f->buf=0;f->bufowned=0;f->cap=f->at=f->used=0;if(r)errno=saved;return r;}
static void delist(FILE*f){FILE **p=&streams;while(*p&&*p!=f)p=&(*p)->next;if(*p)*p=f->next;}
int fclose(FILE*f){if(!usable(f)){errno=EINVAL;return EOF;}int r;if(f->memkind){r=mempublish(f);if(f->memowned)free(f->membuf);f->memkind=0;}else r=closefd(f);if(f->owned){delist(f);free(f);}return r;}
FILE *freopen(const char*p,const char*m,FILE*f){if(!usable(f)||f->memkind){errno=EINVAL;return NULL;}int flags,mode;if(!p||parse(m,&flags,&mode)<0){fclose(f);return NULL;}int old=f->fd;closefd(f);int fd=open(p,flags,0666);if(fd<0){if(f->owned){delist(f);free(f);}return NULL;}

 if(fd!=old){if(dup2(fd,old)<0){int e=errno;close(fd);if(f->owned){delist(f);free(f);}errno=e;return NULL;}close(fd);fd=old;}
 int own=f->owned;FILE*next=f->next;memset(f,0,sizeof(*f));f->owned=own;f->next=next;f->fd=fd;f->mode=mode;return f;
}
static void start(FILE*f){
 if(f->started)return;
 f->started=1;if(f->chosen||f->memkind||f==stderr)return;
 int saved=errno;f->buf=malloc(BUFSIZ);
 if(f->buf){f->cap=BUFSIZ;f->bufowned=1;f->policy=isatty(f->fd)?_IOLBF:_IOFBF;}
 errno=saved;
}
size_t fread(void*p,size_t z,size_t n,FILE*f){if(!z||!n)return 0;if(!usable(f)||!(f->mode&1)||n>2147483647U/z){errno=EINVAL;if(f)f->err=1;return 0;}
 start(f);if(f->memkind){f->dir=1;return memread(f,p,z*n)/z;}if(f->dir==2&&flushout(f)<0)return 0;f->dir=1;size_t total=z*n,i=0;char*b=p;if(f->pushed){b[i++]=f->pushbyte;f->pushed=0;}
 while(i<total){if(f->at<f->used){size_t m=f->used-f->at;if(m>total-i)m=total-i;memcpy(b+i,f->buf+f->at,m);f->at+=m;i+=m;continue;}
  f->at=f->used=0;if(f->eof)break;int r;if(f->policy==_IOLBF&&stdout->dir==2&&stdout->policy==_IOLBF)flushout(stdout);if(total-i<f->cap){r=read(f->fd,f->buf,f->cap);if(r>0){f->used=r;continue;}}else{r=read(f->fd,b+i,total-i);if(r>0){i+=r;continue;}}
  if(r<0)f->err=1;else f->eof=1;break;
 }return i/z;
}
size_t fwrite(const void*p,size_t z,size_t n,FILE*f){if(!z||!n)return 0;if(!usable(f)||!(f->mode&2)||n>2147483647U/z){errno=EINVAL;if(f)f->err=1;return 0;}
 start(f);if(f->memkind){f->dir=2;f->eof=0;return memwrite(f,p,z*n)/z;}if(f->dir==1&&syncin(f)<0)return 0;f->dir=2;f->eof=0;size_t total=z*n,i=0;const char*b=p;
 while(i<total){if(!f->cap||(!f->used&&f->policy==_IOFBF&&total-i>=f->cap)){int r=write(f->fd,b+i,total-i);if(r<=0){if(!r)errno=EIO;f->err=1;break;}i+=r;continue;}
  if(f->used==f->cap&&flushout(f)<0)break;size_t m=f->cap-f->used;if(m>total-i)m=total-i;int line=0;
  if(f->policy==_IOLBF){const char*q=memchr(b+i,'\n',m);if(q){m=q-(b+i)+1;line=1;}}
  memcpy(f->buf+f->used,b+i,m);f->used+=m;i+=m;if((line||f->used==f->cap)&&flushout(f)<0)break;
 }return i/z;
}
int fgetc(FILE*f){unsigned char c;if(f&&f->dir==1&&f->at<f->used&&!f->pushed)return f->buf[f->at++];return fread(&c,1,1,f)==1?c:EOF;}
int fputc(int c,FILE*f){unsigned char b=c;if(f&&f->dir==2&&f->policy==_IOFBF&&f->used+1<f->cap)return f->buf[f->used++]=b;return fwrite(&b,1,1,f)==1?b:EOF;}
char *fgets(char*s,int n,FILE*f){if(n<=0)return NULL;int i=0;while(i<n-1){int c=fgetc(f);if(c==EOF){if(!i||ferror(f))return NULL;break;}s[i++]=c;if(c=='\n')break;}s[i]=0;return s;}
int fputs(const char*s,FILE*f){size_t n=strlen(s);return fwrite(s,1,n,f)==n?0:EOF;}
int getchar(void){return fgetc(stdin);}int putchar(int c){return fputc(c,stdout);}int puts(const char*s){if(fputs(s,stdout)<0||fputc('\n',stdout)<0)return EOF;return 0;}
int feof(FILE*f){return f->eof;}int ferror(FILE*f){return f->err;}void clearerr(FILE*f){f->eof=f->err=0;}int fileno(FILE*f){if(!f||f->fd<0){errno=EBADF;return -1;}return f->fd;}
long ftell(FILE*f){if(!usable(f)){errno=EINVAL;return -1;}if(f->memkind){if(f->pushed&&!f->mempos){errno=EINVAL;return -1;}return f->mempos-f->pushed;}long p=lseek(f->fd,0,SEEK_CUR);if(p<0)return -1;if(f->dir==2&&f->used){int flags=fcntl(f->fd,F_GETFL);if(flags<0)return -1;if(flags&O_APPEND){struct stat st;if(fstat(f->fd,&st)<0)return -1;p=st.st_size;}if(f->used>(unsigned)(LONG_MAX-p)){errno=EOVERFLOW;return -1;}return p+f->used;}size_t n=unread(f);if(n>(unsigned)p){errno=EINVAL;return -1;}return p-n;}
int fseek(FILE*f,long off,int whence){if(!usable(f)){errno=EINVAL;return -1;}if(f->memkind){long base=whence==SEEK_SET?0:whence==SEEK_END?(long)f->memlen:whence==SEEK_CUR?ftell(f):-1;
 if(base<0||off< -base||off>LONG_MAX-base){errno=EINVAL;return -1;}long pos=base+off;if(f->memkind==1&&(unsigned)pos>f->memcap){errno=EINVAL;return -1;}
 f->mempos=pos;f->pushed=f->eof=f->dir=0;return 0;}if(f->dir==2&&flushout(f)<0)return -1;if(whence==SEEK_CUR){long n=unread(f);if(off<LONG_MIN+n){errno=EOVERFLOW;return -1;}off-=n;}if(lseek(f->fd,off,whence)<0)return -1;f->dir=0;f->at=f->used=0;f->eof=f->pushed=0;return 0;}
int ungetc(int c,FILE*f){if(c==EOF||!usable(f)||!(f->mode&1)||f->pushed||f->dir==2)return EOF;f->dir=1;f->started=1;f->pushbyte=(unsigned char)c;f->pushed=1;f->eof=0;return f->pushbyte;}
void rewind(FILE*f){fseek(f,0,SEEK_SET);clearerr(f);}
void perror(const char*s){if(s&&*s){fputs(s,stderr);fputs(": ",stderr);}fputs(strerror(errno),stderr);fputc('\n',stderr);}
int fgetpos(FILE*f,fpos_t*p){if(!p){errno=EINVAL;return -1;}long x=ftell(f);if(x<0)return -1;*p=x;return 0;}
int fsetpos(FILE*f,const fpos_t*p){if(!p){errno=EINVAL;return -1;}return fseek(f,*p,SEEK_SET);}
FILE *tmpfile(void){static unsigned seq;char path[40];for(int i=0;i<64;i++){snprintf(path,sizeof(path),"/tmp/mx-%x-%x",(unsigned)getpid(),seq++);int fd=open(path,O_RDWR|O_CREAT|O_EXCL,0600);if(fd<0){if(errno==EEXIST||errno==EIO)continue;return NULL;}if(unlink(path)<0){int e=errno;close(fd);errno=e;return NULL;}FILE*f=fdopen(fd,"w+");if(!f)close(fd);return f;}return NULL;}
