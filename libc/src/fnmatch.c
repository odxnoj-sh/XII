#include <fnmatch.h>
#include <string.h>
#include <ctype.h>
static int named(const char *s,size_t n,int c){
#define CLASS(x) if(n==sizeof(#x)-1&&!strncmp(s,#x,n))return is##x(c);
 CLASS(alnum) CLASS(alpha) CLASS(blank) CLASS(cntrl) CLASS(digit) CLASS(graph)
 CLASS(lower) CLASS(print) CLASS(punct) CLASS(space) CLASS(upper) CLASS(xdigit)
#undef CLASS
 return -1;
}
/* A single remembered star suffices for a component; a star never crosses '/'
 * in pathname mode. No recursion or pattern-size allocation. */
static int bracket(const char *p,unsigned char c,int flags,const char **end){
 int negate=*p=='!'||*p=='^';if(negate)p++;int hit=0,any=0;
 while(*p&&(*p!=']'||!any)){
  if(p[0]=='['&&p[1]==':'){
   const char *q=p+2;while(*q&&!(q[0]==':'&&q[1]==']'))q++;
   if(*q){int m=named(p+2,q-p-2,c);if(m<0)return -1;if(m)hit=1;any=1;p=q+2;continue;}
  }
  unsigned char lo=*p++;if(lo=='\\'&&!(flags&FNM_NOESCAPE)&&*p)lo=*p++;
  unsigned char hi=lo;
  if(*p=='-'&&p[1]&&p[1]!=']'){p++;hi=*p++;if(hi=='\\'&&!(flags&FNM_NOESCAPE)&&*p)hi=*p++;}
  if(c>=lo&&c<=hi)hit=1;any=1;
 }
 if(*p!=']')return -1;*end=p+1;return negate?!hit:hit;
}
int fnmatch(const char*p,const char*s,int flags){
 const char *start=s,*star=0,*retry=0;int path=flags&FNM_PATHNAME;
 for(;;){
  int leading=(flags&FNM_PERIOD)&&*s=='.'&&(s==start||(path&&s[-1]=='/'));
  if(*p=='*'&&!leading){while(*p=='*')p++;star=p;retry=s;continue;}
  if(!*p&&!*s)return 0;
  if(*s&&*p){
   const char *q=p+1;int match=0;
   if(*p=='?'&&!leading&&(!path||*s!='/'))match=1;
   else if(*p=='['&&!leading&&(!path||*s!='/')){int n=bracket(q,*s,flags,&q);match=n<0?*s=='[':n;if(n<0)q=p+1;}
   else if(*p=='\\'&&!(flags&FNM_NOESCAPE)){if(*q){match=*q==*s;q++;}}
   else if(*p!='*'&&*p!='?'&&*p!='[')match=*p==*s;
   if(match){if(path&&*s=='/'){star=0;retry=0;}p=q;s++;continue;}
  }
  if(star&&*retry&&(!path||*retry!='/')){s=++retry;p=star;continue;}
  return FNM_NOMATCH;
 }
}
