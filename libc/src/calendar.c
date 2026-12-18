#include <time.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
/* Proleptic Gregorian calendar, UTC only. No external timezone database. */
static const char *wd[]={"Sunday","Monday","Tuesday","Wednesday","Thursday","Friday","Saturday"};
static const char *mo[]={"January","February","March","April","May","June","July","August","September","October","November","December"};
static long long fdiv(long long a,long long b){long long q=a/b;if(a%b<0)q--;return q;}
static long long days(long long y,int m,int d){
 y-=m<=2;long long era=fdiv(y,400),yoe=y-era*400;
 int mp=m+(m>2?-3:9);long long doy=(153*mp+2)/5+d-1;
 return era*146097+yoe*365+yoe/4-yoe/100+doy-719468;
}
struct tm *gmtime_r(const time_t *t,struct tm *p){
 if(!t||!p){errno=EINVAL;return NULL;}
 long long day=fdiv(*t,86400),sec=*t%86400;if(sec<0)sec+=86400;
 if(day<days(0,1,1)||day>days(9999,12,31)){errno=EOVERFLOW;return NULL;}
 long long z=day+719468,era=fdiv(z,146097),doe=z-era*146097;
 long long yoe=(doe-doe/1460+doe/36524-doe/146096)/365,y=yoe+era*400;
 long long doy=doe-(365*yoe+yoe/4-yoe/100),mp=(5*doy+2)/153;
 int d=(int)(doy-(153*mp+2)/5+1),m=(int)(mp+(mp<10?3:-9));y+=m<=2;
 p->tm_year=(int)y-1900;p->tm_mon=m-1;p->tm_mday=d;
 p->tm_hour=(int)(sec/3600);p->tm_min=(int)((sec/60)%60);p->tm_sec=(int)(sec%60);
 p->tm_wday=(int)((day+4)%7);if(p->tm_wday<0)p->tm_wday+=7;
 p->tm_yday=(int)(day-days(y,1,1));p->tm_isdst=0;return p;
}
static struct tm shared;
struct tm *gmtime(const time_t*t){return gmtime_r(t,&shared);}
struct tm *localtime_r(const time_t*t,struct tm*p){return gmtime_r(t,p);}
struct tm *localtime(const time_t*t){return gmtime(t);}
time_t timegm(struct tm*p){
 if(!p){errno=EINVAL;return -1;}
 long long y=(long long)p->tm_year+1900,mon=p->tm_mon;
 y+=fdiv(mon,12);int m=(int)(mon%12);if(m<0)m+=12;
 long long t=(days(y,m+1,1)+(long long)p->tm_mday-1)*86400LL;
 t+=(long long)p->tm_hour*3600+(long long)p->tm_min*60+p->tm_sec;
 struct tm norm;if(!gmtime_r(&t,&norm))return -1;*p=norm;return t;
}
time_t mktime(struct tm*p){return timegm(p);}
static char asc[26];
char *asctime_r(const struct tm*p,char*b){
 if(!p||!b||p->tm_wday<0||p->tm_wday>6||p->tm_mon<0||p->tm_mon>11||p->tm_year< -1900||p->tm_year>8099||p->tm_mday<1||p->tm_mday>31||p->tm_hour<0||p->tm_hour>23||p->tm_min<0||p->tm_min>59||p->tm_sec<0||p->tm_sec>60){errno=EINVAL;return NULL;}
 if(snprintf(b,26,"%.3s %.3s %2d %02d:%02d:%02d %04d\n",wd[p->tm_wday],mo[p->tm_mon],p->tm_mday,p->tm_hour,p->tm_min,p->tm_sec,p->tm_year+1900)!=25){errno=EOVERFLOW;return NULL;}return b;
}
char *asctime(const struct tm*p){return asctime_r(p,asc);}
char *ctime_r(const time_t*t,char*b){struct tm p;if(!localtime_r(t,&p))return NULL;return asctime_r(&p,b);}
char *ctime(const time_t*t){return ctime_r(t,asc);}
struct writer {char *p;size_t cap,n;int bad;};
static void put(struct writer*w,const char*s,size_t n){if(w->bad)return;if(n>=w->cap-w->n){w->bad=1;return;}memcpy(w->p+w->n,s,n);w->n+=n;}
static void num(struct writer*w,int value,int width,int space){char b[32];int n=snprintf(b,sizeof(b),space?"%*d":"%0*d",width,value);if(n<0||n>=32){w->bad=1;return;}put(w,b,n);}
static void fmt(struct writer*w,const char*f,const struct tm*p){
 while(*f&&!w->bad){if(*f!='%'){put(w,f++,1);continue;}f++;if(*f=='E'||*f=='O')f++;int c=*f;if(!c){w->bad=1;break;}f++;
  int year=p->tm_year+1900;
  switch(c){
   case '%':put(w,"%",1);break;case 'n':put(w,"\n",1);break;case 't':put(w,"\t",1);break;
   case 'Y':num(w,year,4,0);break;case 'C':num(w,year/100,2,0);break;case 'y':num(w,year%100,2,0);break;
   case 'm':num(w,p->tm_mon+1,2,0);break;case 'd':num(w,p->tm_mday,2,0);break;case 'e':num(w,p->tm_mday,2,1);break;
   case 'H':num(w,p->tm_hour,2,0);break;case 'I':num(w,p->tm_hour%12?p->tm_hour%12:12,2,0);break;
   case 'M':num(w,p->tm_min,2,0);break;case 'S':num(w,p->tm_sec,2,0);break;
   case 'p':put(w,p->tm_hour<12?"AM":"PM",2);break;
   case 'j':num(w,p->tm_yday+1,3,0);break;case 'w':num(w,p->tm_wday,1,0);break;case 'u':num(w,p->tm_wday?p->tm_wday:7,1,0);break;
   case 'a':case 'A':put(w,wd[p->tm_wday],c=='a'?3:strlen(wd[p->tm_wday]));break;
   case 'b':case 'B':case 'h':put(w,mo[p->tm_mon],c=='B'?strlen(mo[p->tm_mon]):3);break;
   case 'F':fmt(w,"%Y-%m-%d",p);break;case 'T':case 'X':fmt(w,"%H:%M:%S",p);break;
   case 'R':fmt(w,"%H:%M",p);break;case 'D':case 'x':fmt(w,"%m/%d/%y",p);break;
   case 'r':fmt(w,"%I:%M:%S %p",p);break;case 'c':fmt(w,"%a %b %e %T %Y",p);break;
   case 'z':put(w,"+0000",5);break;case 'Z':put(w,"UTC",3);break;
   case 'U':num(w,(p->tm_yday+7-p->tm_wday)/7,2,0);break;
   case 'W':num(w,(p->tm_yday+7-(p->tm_wday+6)%7)/7,2,0);break;
   case 'V':case 'G':case 'g':{
    long long day=days(year,1,1)+p->tm_yday,thursday=day+3-(p->tm_wday+6)%7;
    time_t stamp=thursday*86400;struct tm t;
    if(!gmtime_r(&stamp,&t)){w->bad=1;break;}int y=t.tm_year+1900;
    if(c=='V')num(w,t.tm_yday/7+1,2,0);else num(w,c=='g'?y%100:y,c=='g'?2:4,0);break;
   }
   default:errno=EINVAL;w->bad=1;break;
  }
 }
}
size_t strftime(char*b,size_t n,const char*f,const struct tm*p){
 if(!n)return 0;if(!b||!f||!p||p->tm_wday<0||p->tm_wday>6||p->tm_mon<0||p->tm_mon>11||p->tm_year< -1900||p->tm_year>8099){errno=EINVAL;return 0;}
 struct writer w={b,n,0,0};fmt(&w,f,p);if(w.bad){b[0]=0;return 0;}b[w.n]=0;return w.n;
}
