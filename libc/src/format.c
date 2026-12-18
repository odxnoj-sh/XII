#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <limits.h>
#include <errno.h>
#include <ctype.h>
#include <unistd.h>
struct sink{char *buf;size_t cap;FILE *file;int n,bad;char pending[256];int used;};
static void flushsink(struct sink*s){if(s->used){if(fwrite(s->pending,1,s->used,s->file)!=(size_t)s->used)s->bad=1;s->used=0;}}
static void emit(struct sink*s,int c){if(s->bad)return;if(s->n==INT_MAX){s->bad=1;errno=EOVERFLOW;return;}if(s->file){s->pending[s->used++]=c;if(s->used==256)flushsink(s);if(s->bad)return;}else if(s->cap&&(unsigned)s->n<s->cap-1)s->buf[s->n]=c;s->n++;}
static void repeat(struct sink*s,int c,int n){if(n<0||s->bad)return;if(n>INT_MAX-s->n){s->bad=1;errno=EOVERFLOW;return;}if(!s->file){int avail=s->cap&&s->cap-1>(unsigned)s->n?(int)(s->cap-1-(unsigned)s->n):0;int w=avail<n?avail:n;for(int i=0;i<w;i++)s->buf[s->n+i]=c;s->n+=n;}else while(n--&&!s->bad)emit(s,c);}
static void text(struct sink*s,const char*p,int n){while(n--&&!s->bad)emit(s,*p++);}
static int decimal(const char **p){int n=0;while(isdigit(**p)){int d=*(*p)++-'0';if(n>(INT_MAX-d)/10)return -1;n=n*10+d;}return n;}
/* Exact binary64-to-decimal conversion. Base 10^8 limbs keep all finite
 * IEEE double values within bounded stack space, without host libm. */
static void fpdecimal(double x,char *digits,int *count,int *point){
    union {double d;unsigned long long u;} raw;raw.d=x;
    unsigned long long m=raw.u&0xfffffffffffffULL;
    int e=(int)((raw.u>>52)&2047);if(e)m|=1ULL<<52;
    e=(e?e-1023:1-1023)-52;
    if(!m){digits[0]='0';*count=*point=1;return;}
    unsigned int a[100];int n=0;
    while(m){a[n++]=(unsigned int)(m%100000000ULL);m/=100000000ULL;}
    int steps=e<0?-e:e,mul=e<0?5:2;
    for(int j=0;j<steps;j++){unsigned int carry=0;for(int i=0;i<n;i++){unsigned int v=a[i]*mul+carry;a[i]=v%100000000U;carry=v/100000000U;}if(carry)a[n++]=carry;}
    int z=(n-1)*8;unsigned int h=a[n-1];do{z++;h/=10;}while(h);
    int p=z;for(int i=0;i<n;i++){unsigned int v=a[i];int k=i==n-1?p:8;while(k--){digits[--p]='0'+v%10;v/=10;}}
    *count=z;*point=z+(e<0?e:0);
}
static void fpround(char*d,int*n,int*p,int keep){
    if(keep>=*n)return;
    if(keep<0){d[0]='0';*n=*p=1;return;}
    int up=d[keep]>'5';if(d[keep]=='5'){up=keep>0&&((d[keep-1]-'0')&1);for(int i=keep+1;i<*n&&!up;i++)if(d[i]!='0')up=1;}
    if(!keep){d[0]=up?'1':'0';*n=1;*p=up?*p+1:1;return;}
    *n=keep;if(up){int i=keep-1;while(i>=0&&d[i]=='9')d[i--]='0';if(i>=0)d[i]++;else{d[0]='1';*n=1;(*p)++;}}
}
static int fpchar(const char*d,int n,int i){return i>=0&&i<n?d[i]:'0';}
static void fpformat(struct sink*s,double x,int c,int left,int zero,int plus,int space,int alt,int width,int prec){
    union {double d;unsigned long long u;} raw;raw.d=x;
    int neg=(int)(raw.u>>63),exp=(int)((raw.u>>52)&2047),upper=c=='F'||c=='E'||c=='G'||c=='A';
    int ch=neg?'-':plus?'+':space?' ':0;
    if(exp==2047){const char*t=(raw.u&0xfffffffffffffULL)?(upper?"NAN":"nan"):(upper?"INF":"inf");int pad=width-3-(ch!=0);if(!left)repeat(s,' ',pad);if(ch)emit(s,ch);text(s,t,3);if(left)repeat(s,' ',pad);return;}
    if(prec<0)prec=6;if(prec>4096){s->bad=1;errno=EOVERFLOW;return;}
    char d[810];int n,p;fpdecimal(x,d,&n,&p);
    int g=c=='g'||c=='G',sci=c=='e'||c=='E';
    if(g){if(!prec)prec=1;fpround(d,&n,&p,prec);sci=p-1< -4||p-1>=prec;if(!alt)while(n>1&&d[n-1]=='0')n--;prec=sci?(alt?prec-1:n-1):(alt?prec-p:n-p);if(prec<0)prec=0;}
    else fpround(d,&n,&p,sci?prec+1:p+prec);
    int ex=p-1,eabs=ex<0?-ex:ex,ed=2;if(eabs>=100)ed=3;
    int integer=sci?1:p>0?p:1,point=prec>0||alt;
    int used=integer+point+prec+(sci?2+ed:0)+(ch!=0),pad=width>used?width-used:0;
    if(!left&&!zero)repeat(s,' ',pad);if(ch)emit(s,ch);if(!left&&zero)repeat(s,'0',pad);
    if(sci)emit(s,fpchar(d,n,0));else for(int i=0;i<integer;i++)emit(s,p<=0?'0':fpchar(d,n,i));
    if(point)emit(s,'.');for(int i=0;i<prec;i++)emit(s,fpchar(d,n,(sci?1:p)+i));
    if(sci){emit(s,upper?'E':'e');emit(s,ex<0?'-':'+');if(ed==3)emit(s,'0'+eabs/100);emit(s,'0'+(eabs/10)%10);emit(s,'0'+eabs%10);}
    if(left)repeat(s,' ',pad);
}
/* Exact hexadecimal binary64 output. Round discarded bits to even. */
static void fphex(struct sink*s,double x,int c,int left,int zero,int plus,int space,int alt,int width,int prec){
 union {double d;unsigned long long u;} b;b.d=x;int exp=(int)((b.u>>52)&2047),neg=(int)(b.u>>63),upper=c=='A';
 if(exp==2047){fpformat(s,x,c,left,zero,plus,space,alt,width,prec);return;}
 unsigned long long m=(b.u&0xfffffffffffffULL)|(exp?1ULL<<52:0);
 int e=exp?exp-1023:m?-1022:0;
 if(prec<0){prec=13;while(prec&&!(m&((1ULL<<(4*(14-prec)))-1)))prec--;}
 if(prec>4096){errno=EOVERFLOW;s->bad=1;return;}
 if(prec<13){int sh=52-prec*4;unsigned long long mask=(1ULL<<sh)-1,rem=m&mask,half=1ULL<<(sh-1),q=m>>sh;
  if(rem>half||(rem==half&&(q&1)))q++;m=q<<sh;}
 const char *hex=upper?"0123456789ABCDEF":"0123456789abcdef";
 char ed[5];int en=0,v=e<0?-e:e;do{ed[en++]='0'+v%10;v/=10;}while(v);
 int ch=neg?'-':plus?'+':space?' ':0,dot=prec||alt;
 int used=2+1+dot+prec+2+en+(ch!=0),pad=width>used?width-used:0;
 if(!left&&!zero)repeat(s,' ',pad);if(ch)emit(s,ch);emit(s,'0');emit(s,upper?'X':'x');if(!left&&zero)repeat(s,'0',pad);
 emit(s,hex[(unsigned)(m>>52)]);if(dot)emit(s,'.');
 for(int i=0;i<prec;i++)emit(s,i<13?hex[(unsigned)((m>>(48-4*i))&15)]:'0');
 emit(s,upper?'P':'p');emit(s,e<0?'-':'+');while(en)emit(s,ed[--en]);if(left)repeat(s,' ',pad);
}
static int format(struct sink*s,const char*p,va_list ap){while(*p&&!s->bad){if(*p!='%'){emit(s,*p++);continue;}p++;int left=0,zero=0,plus=0,space=0,alt=0;for(;;){if(*p=='-')left=1;else if(*p=='0')zero=1;else if(*p=='+')plus=1;else if(*p==' ')space=1;else if(*p=='#')alt=1;else break;p++;}int width=0,prec=-1;if(*p=='*'){p++;width=va_arg(ap,int);if(width==INT_MIN){s->bad=1;errno=EOVERFLOW;break;}if(width<0){left=1;width=-width;}}else{width=decimal(&p);if(width<0){s->bad=1;errno=EOVERFLOW;break;}}if(*p=='.'){p++;if(*p=='*'){p++;prec=va_arg(ap,int);if(prec<0)prec=-1;}else{prec=decimal(&p);if(prec<0){s->bad=1;errno=EOVERFLOW;break;}}}int len=0;if(*p=='h'){p++;len=-1;if(*p=='h'){p++;len=-2;}}else if(*p=='l'){p++;len=1;if(*p=='l'){p++;len=2;}}else if(*p=='z'||*p=='t'){p++;len=3;}else if(*p=='j'){p++;len=2;}int c=*p;if(c)p++;if(c=='%'){emit(s,'%');continue;}if(c=='n'){if(len==-2)*va_arg(ap,signed char*)=s->n;else if(len==-1)*va_arg(ap,short*)=s->n;else if(len==1)*va_arg(ap,long*)=s->n;else if(len==2)*va_arg(ap,long long*)=s->n;else *va_arg(ap,int*)=s->n;continue;}if(c=='a'||c=='A'){if(len!=0&&len!=1){s->bad=1;errno=EINVAL;break;}fphex(s,va_arg(ap,double),c,left,zero,plus,space,alt,width,prec);continue;}if(c=='f'||c=='F'||c=='e'||c=='E'||c=='g'||c=='G'){if(len!=0&&len!=1){s->bad=1;errno=EINVAL;break;}fpformat(s,va_arg(ap,double),c,left,zero,plus,space,alt,width,prec);continue;}if(c=='s'||c=='c'){const char*t;char one[1];int n;if(c=='c'){one[0]=va_arg(ap,int);t=one;n=1;}else{t=va_arg(ap,const char*);if(!t)t="(null)";n=prec<0?(int)strlen(t):(int)strnlen(t,prec);}if(!left)repeat(s,' ',width-n);text(s,t,n);if(left)repeat(s,' ',width-n);continue;}int sign=c=='d'||c=='i',base=c=='o'?8:c=='x'||c=='X'||c=='p'?16:10;if(!sign&&c!='u'&&c!='o'&&c!='x'&&c!='X'&&c!='p'){s->bad=1;errno=EINVAL;break;}unsigned long long v;int neg=0;if(c=='p'){v=(uintptr_t)va_arg(ap,void*);alt=1;}else if(sign){long long n;if(len==2)n=va_arg(ap,long long);else if(len==1)n=va_arg(ap,long);else{int q=va_arg(ap,int);if(len==-1)q=(short)q;if(len==-2)q=(signed char)q;n=q;}neg=n<0;v=neg?0ULL-(unsigned long long)n:(unsigned long long)n;}else{if(len==2)v=va_arg(ap,unsigned long long);else if(len==1)v=va_arg(ap,unsigned long);else{unsigned int q=va_arg(ap,unsigned int);if(len==-1)q=(unsigned short)q;if(len==-2)q=(unsigned char)q;v=q;}}char digits[64];int n=0;unsigned long long initial=v;const char*alphabet=c=='X'?"0123456789ABCDEF":"0123456789abcdef";if(v||prec!=0){do{digits[n++]=alphabet[(unsigned)(v%(unsigned)base)];v/=(unsigned)base;}while(v);}int prefix=c=='p'||(alt&&initial&&base==16)?2:0;int ch=neg?'-':sign&&plus?'+':sign&&space?' ':0;if(alt&&base==8&&(n==0||digits[n-1]!='0')&&prec<=n)prec=n+1;int zeros=prec>n?prec-n:0;if(zeros>INT_MAX-n-prefix-(ch!=0)){s->bad=1;errno=EOVERFLOW;break;}int used=n+zeros+prefix+(ch!=0);int padding=width>used?width-used:0;if(!left&&zero&&prec<0&&padding>0){zeros+=padding;padding=0;}if(!left)repeat(s,' ',padding);if(ch)emit(s,ch);if(prefix){emit(s,'0');emit(s,c=='X'?'X':'x');}repeat(s,'0',zeros);while(n)emit(s,digits[--n]);if(left)repeat(s,' ',padding);}if(!s->file&&s->cap)s->buf[(unsigned)s->n<s->cap?(unsigned)s->n:s->cap-1]=0;if(s->file)flushsink(s);return s->bad?-1:s->n;}
int vsnprintf(char*b,size_t n,const char*f,va_list ap){if(n>INT_MAX||(!b&&n)){errno=EINVAL;return -1;}struct sink s={b,n,0,0,0};return format(&s,f,ap);}
int snprintf(char*b,size_t n,const char*f,...){va_list ap;va_start(ap,f);int r=vsnprintf(b,n,f,ap);va_end(ap);return r;}
int vsprintf(char*b,const char*f,va_list ap){return vsnprintf(b,INT_MAX,f,ap);}
int sprintf(char*b,const char*f,...){va_list ap;va_start(ap,f);int r=vsprintf(b,f,ap);va_end(ap);return r;}
int vfprintf(FILE*f,const char*p,va_list ap){struct sink s={0,0,f,0,0};return format(&s,p,ap);}
int fprintf(FILE*f,const char*p,...){va_list ap;va_start(ap,p);int r=vfprintf(f,p,ap);va_end(ap);return r;}
int vprintf(const char*p,va_list ap){return vfprintf(stdout,p,ap);}
int printf(const char*p,...){va_list ap;va_start(ap,p);int r=vprintf(p,ap);va_end(ap);return r;}
void __mx_assert(const char*e,const char*f,int l){fprintf(stderr,"%s:%d: assertion failed: %s\n",f,l,e);abort();}

int vasprintf(char **out,const char*fmt,va_list ap){if(!out){errno=EINVAL;return -1;}*out=NULL;va_list aq;va_copy(aq,ap);int n=vsnprintf(NULL,0,fmt,aq);va_end(aq);if(n<0||n==INT_MAX){if(n==INT_MAX)errno=EOVERFLOW;return -1;}char*b=malloc((size_t)n+1);if(!b)return -1;int r=vsnprintf(b,(size_t)n+1,fmt,ap);if(r!=n){free(b);if(r>=0)errno=EIO;return -1;}*out=b;return n;}
int asprintf(char**out,const char*fmt,...){va_list ap;va_start(ap,fmt);int r=vasprintf(out,fmt,ap);va_end(ap);return r;}
int vdprintf(int fd,const char*fmt,va_list ap){int n=dup(fd);if(n<0)return -1;FILE*f=fdopen(n,"w");if(!f){int e=errno;close(n);errno=e;return -1;}int r=vfprintf(f,fmt,ap),e=errno;int rc=fclose(f);if(r<0){errno=e;return -1;}return rc<0?-1:r;}
int dprintf(int fd,const char*fmt,...){va_list ap;va_start(ap,fmt);int r=vdprintf(fd,fmt,ap);va_end(ap);return r;}
