/* MINIXEL portable binary64 helpers. No host libm or target assembly.
 * Approximation routines are tested against independent references; they
 * do not promise correct rounding or a complete floating-point environment. */
#include <math.h>
#include <errno.h>
static double qnan(void){union {double d;unsigned long long u;} b;b.u=0x7ff8000000000000ULL;return b.d;}
static double inf(void){union {double d;unsigned long long u;} b;b.u=0x7ff0000000000000ULL;return b.d;}
double hypot(double x,double y){
 double a=fabs(x),b=fabs(y),t;int e,f;
 if(isinf(a)||isinf(b))return inf();
 if(isnan(a)||isnan(b))return a+b;
 if(b>a){t=a;a=b;b=t;}if(!a)return 0.0;
 t=frexp(a,&e);if(!b)return a;frexp(b,&f);if(e-f>54)return a;b=scalbn(b,-e);
 return scalbn(sqrt(t*t+b*b),e);
}
double cbrt(double x){
 if(!isfinite(x)||x==0)return x;
 int e,r;double a=frexp(fabs(x),&e),v;
 r=e%3;if(r<0)r+=3;e=(e-r)/3;a=scalbn(a,r);
 v=1.0;for(int i=0;i<12;i++)v=(2.0*v+a/(v*v))/3.0;
 return copysign(scalbn(v,e),x);
}
/* Split ln(2) avoids cancellation in exponent range reduction. */
static double expsmall(double x){double t=x,s=x;for(int i=2;i<=18;i++){t*=x/i;s+=t;}return s;}
double exp(double x){
 if(isnan(x))return x;if(isinf(x))return x<0?0.0:x;
 if(x>709.782712893384){errno=ERANGE;return inf();}
 if(x< -745.1332191019412){errno=ERANGE;return 0.0;}
 int k=(int)round(x*1.4426950408889634074);
 double r=(x-k*0.69314718036912381649)-k*1.9082149292705877000e-10;
 double y=scalbn(1.0+expsmall(r),k);if(y==0||isinf(y))errno=ERANGE;return y;
}
double expm1(double x){if(x==0)return x;if(x< -38.0)return -1.0;if(fabs(x)<0.5)return expsmall(x);return exp(x)-1.0;}
static double lognear(double m){
 double z=(m-1.0)/(m+1.0),z2=z*z,t=z,s=z;
 for(int i=3;i<=39;i+=2){t*=z2;s+=t/i;}return 2.0*s;
}
double log(double x){
 if(isnan(x))return x;if(x==0){errno=ERANGE;return -inf();}
 if(x<0){errno=EDOM;return qnan();}if(isinf(x))return x;
 int e;double m=frexp(x,&e);if(m<0.7071067811865475244){m*=2.0;e--;}
 return e*0.69314718036912381649+(lognear(m)+e*1.9082149292705877000e-10);
}
double log1p(double x){
 if(x==0||isnan(x))return x;
 if(x== -1.0){errno=ERANGE;return -inf();}if(x< -1.0){errno=EDOM;return qnan();}
 if(isinf(x))return x;
 if(fabs(x)<1.1102230246251565e-16)return x;
 if(fabs(x)<0.25){double z=x/(2.0+x),t=z,s=z,z2=z*z;for(int i=3;i<=39;i+=2){t*=z2;s+=t/i;}return 2.0*s;}
 double u=1.0+x;return log(u)+(x-(u-1.0))/u;
}
double log2(double x){return log(x)*1.4426950408889634074;}
double log10(double x){return log(x)*0.43429448190325182765;}
