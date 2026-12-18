#include <stdlib.h>
#include <ctype.h>
#include <limits.h>
#include <errno.h>
#include <string.h>
static int digit(int c){if(isdigit(c))return c-'0';c=tolower(c);return c>='a'&&c<='z'?c-'a'+10:-1;}
static unsigned long parse(const char*s,char**end,int base,int sign){const char*start=s;while(isspace(*s))s++;int neg=*s=='-';if(*s=='-'||*s=='+')s++;if(base!=0&&(base<2||base>36)){errno=EINVAL;if(end)*end=(char*)start;return 0;}if((base==0||base==16)&&s[0]=='0'&&(s[1]=='x'||s[1]=='X')&&digit(s[2])>=0&&digit(s[2])<16){s+=2;base=16;}if(!base)base=*s=='0'?8:10;unsigned long max=sign?(neg?2147483648UL:2147483647UL):ULONG_MAX;unsigned long v=0;int d,any=0,overflow=0;while((d=digit(*s))>=0&&d<base){any=1;if(v>(max-(unsigned)d)/(unsigned)base)overflow=1;else if(!overflow)v=v*base+d;s++;}if(end)*end=(char*)(any?s:start);if(overflow){errno=ERANGE;return neg&&sign?2147483648UL:max;}return neg?0UL-v:v;}
long strtol(const char*s,char**e,int b){return (long)parse(s,e,b,1);}
unsigned long strtoul(const char*s,char**e,int b){return parse(s,e,b,0);}
int atoi(const char*s){return (int)strtol(s,NULL,10);}long atol(const char*s){return strtol(s,NULL,10);}
int abs(int x){return x<0?-x:x;}long labs(long x){return x<0?-x:x;}
static unsigned int seed=1;void srand(unsigned int n){seed=n;}int rand(void){seed=seed*1103515245U+12345U;return (int)(seed&2147483647U);}
static void swap(unsigned char*a,unsigned char*b,size_t n){while(n--){unsigned char c=*a;*a++=*b;*b++=c;}}
static void sift(unsigned char*b,size_t n,size_t z,size_t root,int (*cmp)(const void*,const void*)){while(root<n/2){size_t c=root*2+1;if(c+1<n&&cmp(b+c*z,b+(c+1)*z)<0)c++;if(cmp(b+root*z,b+c*z)>=0)return;swap(b+root*z,b+c*z,z);root=c;}}
void qsort(void*p,size_t n,size_t z,int (*cmp)(const void*,const void*)){if(!z||n<2||n>4294967295U/z)return;unsigned char*b=p;size_t k=n/2;while(k)sift(b,n,z,--k,cmp);while(n>1){n--;swap(b,b+n*z,z);sift(b,n,z,0,cmp);}}
void *bsearch(const void*k,const void*p,size_t n,size_t z,int (*cmp)(const void*,const void*)){if(!z||n>4294967295U/z)return NULL;const char*b=p;size_t l=0,r=n;while(l<r){size_t m=l+(r-l)/2;int c=cmp(k,b+m*z);if(!c)return (void*)(b+m*z);if(c<0)r=m;else l=m+1;}return NULL;}

static unsigned long long parsewide(const char*s,char**end,int base,int sign){
 const char*start=s;while(isspace(*s))s++;int neg=*s=='-';if(*s=='-'||*s=='+')s++;
 if(base!=0&&(base<2||base>36)){errno=EINVAL;if(end)*end=(char*)start;return 0;}
 if((base==0||base==16)&&s[0]=='0'&&(s[1]=='x'||s[1]=='X')&&digit(s[2])>=0&&digit(s[2])<16){s+=2;base=16;}
 if(!base)base=*s=='0'?8:10;
 unsigned long long max=sign?(neg?9223372036854775808ULL:9223372036854775807ULL):ULLONG_MAX;
 unsigned long long v=0;int d,any=0,overflow=0;
 while((d=digit(*s))>=0&&d<base){any=1;if(v>(max-(unsigned)d)/(unsigned)base)overflow=1;else if(!overflow)v=v*base+d;s++;}
 if(end)*end=(char*)(any?s:start);if(overflow){errno=ERANGE;return max;}return neg?0ULL-v:v;
}
long long strtoll(const char*s,char**e,int b){return (long long)parsewide(s,e,b,1);}
unsigned long long strtoull(const char*s,char**e,int b){return parsewide(s,e,b,0);}
long long atoll(const char*s){return strtoll(s,NULL,10);}
long long llabs(long long x){return x<0?-x:x;}
