#include <wchar.h>
#include <stdlib.h>
#include <stdint.h>
#include <errno.h>
size_t wcsnlen(const wchar_t*s,size_t n){size_t i=0;while(i<n&&s[i])i++;return i;}
wchar_t *wcscpy(wchar_t*d,const wchar_t*s){wchar_t*r=d;while((*d++=*s++));return r;}
wchar_t *wcsncpy(wchar_t*d,const wchar_t*s,size_t n){size_t i=0;while(i<n&&s[i]){d[i]=s[i];i++;}while(i<n)d[i++]=0;return d;}
wchar_t *wcscat(wchar_t*d,const wchar_t*s){wcscpy(d+wcslen(d),s);return d;}
wchar_t *wcsncat(wchar_t*d,const wchar_t*s,size_t n){wchar_t*p=d+wcslen(d);while(n&&*s){*p++=*s++;n--;}*p=0;return d;}
int wcscmp(const wchar_t*a,const wchar_t*b){while(*a&&*a==*b){a++;b++;}return *a<*b?-1:*a>*b;}
int wcsncmp(const wchar_t*a,const wchar_t*b,size_t n){while(n&&*a&&*a==*b){a++;b++;n--;}return n?(*a<*b?-1:*a>*b):0;}
wchar_t *wcschr(const wchar_t*s,wchar_t c){do{if(*s==c)return (wchar_t*)s;}while(*s++);return NULL;}
wchar_t *wcsrchr(const wchar_t*s,wchar_t c){const wchar_t*r=0;do{if(*s==c)r=s;}while(*s++);return (wchar_t*)r;}
wchar_t *wcsstr(const wchar_t*s,const wchar_t*p){size_t n=wcslen(p);if(!n)return (wchar_t*)s;while(*s){if(!wcsncmp(s,p,n))return (wchar_t*)s;s++;}return NULL;}
size_t wcsspn(const wchar_t*s,const wchar_t*p){size_t n=0;while(s[n]&&wcschr(p,s[n]))n++;return n;}
size_t wcscspn(const wchar_t*s,const wchar_t*p){size_t n=0;while(s[n]&&!wcschr(p,s[n]))n++;return n;}
wchar_t *wcspbrk(const wchar_t*s,const wchar_t*p){s+=wcscspn(s,p);return *s?(wchar_t*)s:NULL;}
wchar_t *wcstok(wchar_t*s,const wchar_t*p,wchar_t**save){if(!s)s=*save;if(!s)return NULL;s+=wcsspn(s,p);if(!*s){*save=NULL;return NULL;}wchar_t*q=s+wcscspn(s,p);if(*q){*q=0;*save=q+1;}else *save=NULL;return s;}
wchar_t *wmemcpy(wchar_t*d,const wchar_t*s,size_t n){for(size_t i=0;i<n;i++)d[i]=s[i];return d;}
wchar_t *wmemmove(wchar_t*d,const wchar_t*s,size_t n){if((uintptr_t)d>(uintptr_t)s){while(n){n--;d[n]=s[n];}}else wmemcpy(d,s,n);return d;}
wchar_t *wmemset(wchar_t*d,wchar_t c,size_t n){for(size_t i=0;i<n;i++)d[i]=c;return d;}
wchar_t *wmemchr(const wchar_t*s,wchar_t c,size_t n){for(size_t i=0;i<n;i++)if(s[i]==c)return (wchar_t*)(s+i);return NULL;}
int wmemcmp(const wchar_t*a,const wchar_t*b,size_t n){for(size_t i=0;i<n;i++)if(a[i]!=b[i])return a[i]<b[i]?-1:1;return 0;}
wchar_t *wcsdup(const wchar_t*s){size_t n=wcslen(s);if(n>=SIZE_MAX/sizeof(wchar_t)){errno=ENOMEM;return NULL;}wchar_t*d=malloc((n+1)*sizeof(wchar_t));if(d)wcscpy(d,s);return d;}
