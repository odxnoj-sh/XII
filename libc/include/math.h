#ifndef MX_MATH_H
#define MX_MATH_H
double fabs(double); float fabsf(float); double floor(double); double ceil(double); double sqrt(double);
#define HUGE_VAL (1.0/0.0)
int __mx_isnan(double); int __mx_isinf(double); int __mx_isfinite(double); int __mx_signbit(double);
#define isnan(x) __mx_isnan(x)
#define isinf(x) __mx_isinf(x)
#define isfinite(x) __mx_isfinite(x)
#define signbit(x) __mx_signbit(x)
double copysign(double,double); double trunc(double);
double frexp(double,int *); double scalbn(double,int); double ldexp(double,int);
double modf(double,double *); double round(double); long lround(double);
double fmod(double,double); double fmin(double,double); double fmax(double,double); double fdim(double,double);
double nextafter(double,double);
double remainder(double,double);
double hypot(double,double); double cbrt(double);
double exp(double); double expm1(double); double log(double); double log1p(double);
double log2(double); double log10(double);
#endif
