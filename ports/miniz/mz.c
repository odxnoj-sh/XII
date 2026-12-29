/* Bounded zlib-stream command-line frontend for upstream miniz. */
#include <miniz.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#ifndef MAX_RAW
#define MAX_RAW (256U*1024U*1024U-1U)
#endif
#ifndef MAX_INPUT
#define MAX_INPUT (9U*1024U*1024U)
#endif
static int error(const char *s){fprintf(stderr,"mz: %s\n",s);return 1;}
static int inflate_stream(FILE *in,int fd,unsigned limit){
 static unsigned char src[4096],dict[TINFL_LZ_DICT_SIZE];static tinfl_decompressor d;
 size_t have=0,at=0,pos=0;unsigned total=0;int end=0,status;tinfl_init(&d);
 do{
  if(!have&&!end){at=0;have=fread(src,1,sizeof(src),in);if(ferror(in))return error("read input failed");end=have<sizeof(src);}
  size_t n=have,m=sizeof(dict)-pos;
  status=tinfl_decompress(&d,src+at,&n,dict,dict+pos,&m,TINFL_FLAG_PARSE_ZLIB_HEADER|(end?0:TINFL_FLAG_HAS_MORE_INPUT));
  at+=n;have-=n;if(m>limit-total)return error("output limit");
  for(size_t off=0;off<m;){ssize_t w=write(fd,dict+pos+off,m-off);if(w<=0)return error("write failed");off+=w;}
  total+=m;pos=(pos+m)&(sizeof(dict)-1);
 }while(status>TINFL_STATUS_DONE);
 if(status<0||have||(!end&&fgetc(in)!=EOF))return error("invalid stream or trailing data");
 return 0;
}
int main(int argc,char **argv){
 if(argc<4||argc>5||(strcmp(argv[1],"c")&&strcmp(argv[1],"d"))||(argc==5&&strcmp(argv[1],"d")))
  return error("usage: mz c|d input output [inflate-limit]");
 int comp=!strcmp(argv[1],"c"),rc=1,fd=-1,created=0,pipe=!comp&&!strcmp(argv[3],"-");
 struct stat st;unsigned char *src=NULL,*dst=NULL;FILE *in=NULL;
 if(stat(argv[2],&st)||!S_ISREG(st.st_mode)||st.st_size<0||(comp&&(unsigned)st.st_size>MAX_INPUT))return error("invalid input or size");
 mz_ulong n=(mz_ulong)st.st_size,cap=comp?mz_compressBound(n):MAX_RAW;
 if(argc==5){
  cap=0;
  for(const char *p=argv[4];*p;p++){
   if(*p<'0'||*p>'9'||cap>(MAX_RAW-(unsigned)(*p-'0'))/10)return error("invalid inflate limit");
   cap=cap*10+(*p-'0');
  }
  if(!cap)return error("output limit");
 }
 in=fopen(argv[2],"rb");if(!in)return error("open input failed");
 if(comp){
  src=malloc(n?n:1);dst=malloc(cap);if(!src||!dst){error("out of memory");goto done;}
  if(fread(src,1,n,in)!=n||fgetc(in)!=EOF||ferror(in)){error("read input failed or size changed");goto done;}
  if(mz_compress2(dst,&cap,src,n,6)!=MZ_OK){error("compression failed");goto done;}
 }
 if(pipe)fd=1;
 else{fd=open(argv[3],O_WRONLY|O_CREAT|O_EXCL,0644);if(fd<0){error("cannot create output (existing files are protected)");goto done;}created=1;}
 if(!comp){if(inflate_stream(in,fd,cap))goto done;}
 else for(mz_ulong off=0;off<cap;){ssize_t w=write(fd,dst+off,cap-off);if(w<=0){error("write failed");goto done;}off+=w;}
 if(close(fd)){fd=-1;error("close output failed");goto done;}fd=-1;rc=0;
 done:fclose(in);if(fd>=0)close(fd);if(rc&&created)unlink(argv[3]);free(src);free(dst);return rc;
}
