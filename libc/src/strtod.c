#include <stdlib.h>
#include <stdint.h>
#include <ctype.h>
#include <errno.h>
/* Bounded exact rational conversion, round-to-nearest-even. Keeping 800
 * significant decimal digits (or 300 hex digits) exceeds the precision
 * needed to distinguish every binary64 rounding midpoint. Sticky bits
 * retain the effect of discarded digits in a midpoint comparison. */
#define WORDS 160
struct big {uint32_t w[WORDS];int n;};
static void trim(struct big*a){while(a->n&&!a->w[a->n-1])a->n--;}
static int mul(struct big*a,unsigned m,unsigned d){uint64_t c=d;for(int i=0;i<a->n;i++){uint64_t v=(uint64_t)a->w[i]*m+c;a->w[i]=(uint32_t)v;c=v>>32;}if(c){if(a->n==WORDS)return -1;a->w[a->n++]=(uint32_t)c;}return 0;}
static int bits(struct big*a){if(!a->n)return 0;unsigned v=a->w[a->n-1];int n=0;while(v){n++;v>>=1;}return (a->n-1)*32+n;}
static int cmp(struct big*a,struct big*b){if(a->n!=b->n)return a->n>b->n?1:-1;for(int i=a->n;i>0;i--)if(a->w[i-1]!=b->w[i-1])return a->w[i-1]>b->w[i-1]?1:-1;return 0;}
static int shift(struct big*a,int k){if(k<0||k>=WORDS*32)return -1;if(!a->n||!k)return 0;int w=k/32,b=k%32;if(a->n+w+(b!=0)>WORDS)return -1;if(w){for(int i=a->n-1;i>=0;i--)a->w[i+w]=a->w[i];for(int i=0;i<w;i++)a->w[i]=0;a->n+=w;}if(b){unsigned carry=0;for(int i=0;i<a->n;i++){unsigned x=a->w[i];a->w[i]=(x<<b)|carry;carry=x>>(32-b);}if(carry)a->w[a->n++]=carry;}return 0;}
static void sub(struct big*a,struct big*b){unsigned carry=0;for(int i=0;i<a->n;i++){uint64_t d=(i<b->n?b->w[i]:0)+(uint64_t)carry;unsigned x=a->w[i];a->w[i]=x-(unsigned)d;carry=(uint64_t)x<d;}trim(a);}
static uint64_t infinity(int single){return single?0x7f800000ULL:0x7ff0000000000000ULL;}
static uint64_t roundnum(struct big*n,struct big*d,int single,int sticky){
    int p=single?24:53,emin=single?-126:-1022,emax=single?127:1023,bias=single?127:1023;
    int e=bits(n)-bits(d);struct big tmp;
    if(e>=0){tmp=*d;if(shift(&tmp,e)<0)goto overflow;if(cmp(n,&tmp)<0)e--;}
    else{tmp=*n;if(shift(&tmp,-e)<0)goto overflow;if(cmp(&tmp,d)<0)e--;}
    if(e>emax)goto overflow;if(e<emin-p-1){errno=ERANGE;return 0;}
    int subnormal=e<emin,actual=subnormal?emin:e,scale=p-1-actual;
    if(scale>=0){if(shift(n,scale)<0)goto overflow;}else if(shift(d,-scale)<0)goto overflow;
    uint64_t q=0;int k=bits(n)-bits(d);if(k>63)goto overflow;
    for(;k>=0;k--){tmp=*d;if(shift(&tmp,k)<0)goto overflow;if(cmp(n,&tmp)>=0){sub(n,&tmp);q|=1ULL<<k;}}
    int inexact=n->n||sticky;if(shift(n,1)<0)goto overflow;int c=cmp(n,d);
    if(c>0||(c==0&&(sticky||(q&1))))q++;
    if(q==(1ULL<<p)){q>>=1;actual++;subnormal=0;}
    if(actual>emax)goto overflow;
    if(subnormal&&q<(1ULL<<(p-1))){if(inexact)errno=ERANGE;return q;}
    return ((uint64_t)(actual+bias)<<(p-1))|(q&((1ULL<<(p-1))-1));
    overflow:errno=ERANGE;return infinity(single);
}
static int dig(int c){if(c>='0'&&c<='9')return c-'0';c=tolower(c);if(c>='a'&&c<='f')return c-'a'+10;return -1;}
static int prefix(const char*s,const char*t){while(*t){if(!*s||tolower((unsigned char)*s)!=*t)return 0;s++;t++;}return 1;}
static uint64_t parse(const char*s,char**end,int single){
    const char*start=s;while(isspace((unsigned char)*s))s++;int neg=*s=='-';if(*s=='+'||*s=='-')s++;
    uint64_t sign=neg?(single?0x80000000ULL:0x8000000000000000ULL):0;
    if(prefix(s,"inf")){s+=3;if(prefix(s,"inity"))s+=5;if(end)*end=(char*)s;return sign|infinity(single);}
    if(prefix(s,"nan")){s+=3;if(*s=='('){const char*t=s+1;while(isalnum((unsigned char)*t)||*t=='_')t++;if(*t==')')s=t+1;}if(end)*end=(char*)s;return sign|infinity(single)|(single?0x400000ULL:0x8000000000000ULL);}
    int hex=0;if(s[0]=='0'&&(s[1]=='x'||s[1]=='X')){const char*t=s+2;if(*t=='.')t++;if(dig(*t)>=0){hex=1;s+=2;}}
    int base=hex?16:10,cap=hex?300:800,seen=0,point=0,frac=0,kept=0,dropped=0,sticky=0;
    struct big n,d;n.n=0;d.n=1;d.w[0]=1;
    for(;;){int a=dig(*s);if(a>=0&&a<base){seen=1;if(point)frac++;if(kept||a){if(kept<cap){if(mul(&n,base,a)<0)goto overflow;kept++;}else{dropped++;if(a)sticky=1;}}s++;}
        else if(!point&&*s=='.'){point=1;s++;}else break;}
    if(!seen){if(end)*end=(char*)start;return 0;}
    int e=0;if(hex?(*s=='p'||*s=='P'):(*s=='e'||*s=='E')){const char*t=s+1;int minus=*t=='-';if(*t=='+'||*t=='-')t++;if(isdigit((unsigned char)*t)){while(isdigit((unsigned char)*t)){if(e<100000000)e=e*10+*t-'0';t++;}if(minus)e=-e;s=t;}}
    if(end)*end=(char*)s;if(!n.n)return sign;
    /* Input objects are capped at 32 MiB on MINIXEL. Counts fit signed int. */
    e+=(dropped-frac)*(hex?4:1);
    int top=hex?bits(&n)+e:kept+e;
    if(top>(hex?1100:310))goto overflow;
    if(top<(hex?-1200:-350)){errno=ERANGE;return sign;}
    if(hex){if(e>=0){if(shift(&n,e)<0)goto overflow;}else if(shift(&d,-e)<0)goto overflow;}
    else if(e>=0){for(int i=0;i<e;i++)if(mul(&n,10,0)<0)goto overflow;}
    else for(int i=0;i< -e;i++)if(mul(&d,10,0)<0)goto overflow;
    return sign|roundnum(&n,&d,single,sticky);
    overflow:if(end)*end=(char*)s;errno=ERANGE;return sign|infinity(single);
}
double strtod(const char*s,char**end){union {double d;uint64_t u;} b;b.u=parse(s,end,0);return b.d;}
float strtof(const char*s,char**end){union {float f;uint32_t u;} b;b.u=(uint32_t)parse(s,end,1);return b.f;}
double atof(const char*s){return strtod(s,NULL);}
