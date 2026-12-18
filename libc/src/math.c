#include <math.h>
#include <stdint.h>
#include <errno.h>
/* IEEE binary64 bit operations; no dependence on host libm. */
union bits { double d; unsigned long long u; };
double fabs(double x){union bits b;b.d=x;b.u&=0x7fffffffffffffffULL;return b.d;}
float fabsf(float x){union {float f; unsigned int u;} b;b.f=x;b.u&=0x7fffffffU;return b.f;}
double floor(double x){union bits b;b.d=x;int e=(int)((b.u>>52)&2047)-1023;if(e>=52||x==0)return x;if(e<0)return x<0?-1.0:copysign(0.0,x);unsigned long long mask=(1ULL<<(52-e))-1;if(!(b.u&mask))return x;b.u&=~mask;return x<0?b.d-1.0:b.d;}
double ceil(double x){return -floor(-x);}
double sqrt(double x){union bits b;b.d=x;if(x<0){errno=EDOM;b.u=0x7ff8000000000000ULL;return b.d;}if(x==0||((b.u>>52)&2047)==2047)return x;double v=x,scale=1.0;while(v>=4.0){v*=0.25;scale*=2.0;}while(v<1.0){v*=4.0;scale*=0.5;}double a=1.0;for(int i=0;i<10;i++)a=0.5*(a+v/a);return a*scale;}

int __mx_isnan(double x){union bits b;b.d=x;return (b.u&0x7fffffffffffffffULL)>0x7ff0000000000000ULL;}
int __mx_isinf(double x){union bits b;b.d=x;return (b.u&0x7fffffffffffffffULL)==0x7ff0000000000000ULL;}
int __mx_isfinite(double x){union bits b;b.d=x;return (b.u&0x7ff0000000000000ULL)!=0x7ff0000000000000ULL;}
int __mx_signbit(double x){union bits b;b.d=x;return (int)(b.u>>63);}
double copysign(double x,double y){union bits a,b;a.d=x;b.d=y;a.u=(a.u&0x7fffffffffffffffULL)|(b.u&0x8000000000000000ULL);return a.d;}
double trunc(double x){return copysign(floor(fabs(x)),x);}

/* Binary64 helpers; finite range reduction avoids unbounded loops on infinities. */
double frexp(double x,int *ep){union bits b;b.d=x;int e=(int)((b.u>>52)&2047);*ep=0;if(!e){if(x==0)return x;b.d=x*18014398509481984.0;e=(int)((b.u>>52)&2047)-54;}else if(e==2047)return x;*ep=e-1022;b.u=(b.u&0x800fffffffffffffULL)|0x3fe0000000000000ULL;return b.d;}
double scalbn(double x,int n){union bits b;b.d=x;int e=(int)((b.u>>52)&2047);if(e==2047||x==0)return x;if(!e){b.d=x*18014398509481984.0;e=(int)((b.u>>52)&2047)-54;}if(n>4096)n=4096;if(n< -4096)n=-4096;e+=n;if(e>=2047){errno=ERANGE;b.u=(b.u&0x8000000000000000ULL)|0x7ff0000000000000ULL;return b.d;}if(e<= -54){errno=ERANGE;return copysign(0.0,x);}if(e<=0){b.u=(b.u&0x800fffffffffffffULL)|((unsigned long long)(e+54)<<52);x=b.d*5.55111512312578270212e-17;if(x==0)errno=ERANGE;return x;}b.u=(b.u&0x800fffffffffffffULL)|((unsigned long long)e<<52);return b.d;}
double ldexp(double x,int n){return scalbn(x,n);}
double modf(double x,double *ip){if(isnan(x)){*ip=x;return x;}*ip=trunc(x);if(isinf(x)||x==*ip)return copysign(0.0,x);return x-*ip;}
double round(double x){if(!isfinite(x)||fabs(x)>=4503599627370496.0)return x;double a=fabs(x),i=floor(a);return copysign(i+(a-i>=0.5),x);}
long lround(double x){double y=round(x);if(!isfinite(y)||y>=2147483648.0||y< -2147483648.0){errno=ERANGE;return -2147483647L-1;}return (long)y;}
double fmod(double x,double y){union bits b;if(isnan(x)||isnan(y))return x+y;if(isinf(x)||y==0){errno=EDOM;b.u=0x7ff8000000000000ULL;return b.d;}double a=fabs(x),d=fabs(y);if(a<d)return x;if(a==d)return copysign(0.0,x);int ex,ey;frexp(a,&ex);frexp(d,&ey);int n=ex-ey;double v=scalbn(d,n);if(isinf(v)||v>a){n--;v=scalbn(d,n);}while(n>=0){if(a>=v)a-=v;if(a<d)break;n--;if(n>=0)v*=0.5;}return copysign(a,x);}
double fmin(double x,double y){if(isnan(x))return y;if(isnan(y))return x;if(x==y)return signbit(x)?x:y;return x<y?x:y;}
double fmax(double x,double y){if(isnan(x))return y;if(isnan(y))return x;if(x==y)return signbit(x)?y:x;return x>y?x:y;}
double fdim(double x,double y){if(isnan(x)||isnan(y))return x+y;return x>y?x-y:0.0;}

/* The next representable binary64 value, not arithmetic epsilon stepping. */
double nextafter(double x,double y){union bits b;b.d=x;if(isnan(x)||isnan(y))return x+y;if(x==y)return y;if(x==0){b.u=1ULL;if(signbit(y))b.u|=0x8000000000000000ULL;errno=ERANGE;return b.d;}if((x<y)==(x>0))b.u++;else b.u--;if((b.u&0x7ff0000000000000ULL)==0||(!isinf(x)&&isinf(b.d)))errno=ERANGE;return b.d;}
/* Reduce modulo 2*y where representable, then choose nearest even quotient.
 * Compare r to y-r to avoid underflow when computing y/2. */
double remainder(double x,double y){union bits b;if(isnan(x)||isnan(y))return x+y;if(isinf(x)||y==0){errno=EDOM;b.u=0x7ff8000000000000ULL;return b.d;}if(isinf(y))return x;double a=fabs(x),d=fabs(y),r;int odd=0;if(d<=8.9884656743115785e307){r=fmod(a,d*2.0);if(r>=d){r-=d;odd=1;}}else{r=a;if(r>=d){r-=d;odd=1;}}if(r>d-r||(r==d-r&&odd))r-=d;return signbit(x)?-r:r;}
