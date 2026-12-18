/* Bounded zlib-stream command-line frontend for upstream miniz. */
#include <miniz.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#ifndef MAX_RAW
#define MAX_RAW (8U*1024U*1024U)
#endif
#ifndef MAX_INPUT
#define MAX_INPUT (9U*1024U*1024U)
#endif
static int error(const char *s){fprintf(stderr,"mz: %s\n",s);return 1;}
int main(int argc,char **argv){
 if(argc<4||argc>5||(strcmp(argv[1],"c")&&strcmp(argv[1],"d"))||(argc==5&&strcmp(argv[1],"d")))
  return error("usage: mz c|d input output [inflate-limit]");
 int comp=!strcmp(argv[1],"c"),rc=1,fd=-1,created=0;
 struct stat st;unsigned char *src=NULL,*dst=NULL;FILE *in=NULL;
 if(stat(argv[2],&st)||!S_ISREG(st.st_mode)||st.st_size<0||(unsigned)st.st_size>(comp?MAX_RAW:MAX_INPUT))return error("invalid input or size");
 mz_ulong n=(mz_ulong)st.st_size,cap=comp?mz_compressBound(n):MAX_RAW,used=n;
 if(argc==5){
  cap=0;
  for(const char *p=argv[4];*p;p++){
   if(*p<'0'||*p>'9'||cap>(MAX_RAW-(unsigned)(*p-'0'))/10)return error("invalid inflate limit");
   cap=cap*10+(*p-'0');
  }
 }
 if(!cap||cap>MAX_INPUT)return error("output limit");
 src=malloc(n?n:1);dst=malloc(cap);if(!src||!dst){error("out of memory");goto done;}
 in=fopen(argv[2],"rb");if(!in){error("open input failed");goto done;}
 if(fread(src,1,n,in)!=n||fgetc(in)!=EOF||ferror(in)){error("read input failed or size changed");goto done;}
 if(fclose(in)){in=NULL;error("close input failed");goto done;}in=NULL;
 int z;if(comp)z=mz_compress2(dst,&cap,src,n,6);else z=mz_uncompress2(dst,&cap,src,&used);
 if(z!=MZ_OK||(!comp&&used!=n)){error("invalid stream, trailing data or output limit");goto done;}
 fd=open(argv[3],O_WRONLY|O_CREAT|O_EXCL,0644);if(fd<0){error("cannot create output (existing files are protected)");goto done;}created=1;
 for(mz_ulong off=0;off<cap;){ssize_t w=write(fd,dst+off,cap-off);if(w<=0){error("write failed");goto done;}off+=w;}
 if(close(fd)){fd=-1;error("close output failed");goto done;}fd=-1;rc=0;
 done:if(in)fclose(in);if(fd>=0)close(fd);if(rc&&created)unlink(argv[3]);free(src);free(dst);return rc;
}
