#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
static int leap(int y){return y%4==0&&(y%100!=0||y%400==0);}
static int number(const char*p,int n){int v=0;while(n--){if(*p<'0'||*p>'9')return -1;v=v*10+*p++-'0';}return v;}
time_t time(time_t*out){char b[32];FILE*f=fopen("/kern/rtc","r");time_t t=-1;if(f){char*r=fgets(b,sizeof(b),f);fclose(f);if(r&&strlen(b)>=19&&b[4]=='-'&&b[7]=='-'&&b[10]==' '&&b[13]==':'&&b[16]==':'){int y=number(b,4),m=number(b+5,2),d=number(b+8,2),h=number(b+11,2),min=number(b+14,2),s=number(b+17,2);int days[12]={31,28,31,30,31,30,31,31,30,31,30,31};if(y>=1970&&y<=9999&&m>=1&&m<=12&&d>=1&&d<=days[m-1]+(m==2&&leap(y))&&h>=0&&h<24&&min>=0&&min<60&&s>=0&&s<60){long long n=d-1;for(int i=1970;i<y;i++)n+=365+leap(i);for(int i=1;i<m;i++)n+=days[i-1]+(i==2&&leap(y));t=n*86400LL+h*3600+min*60+s;}}}if(t<0)errno=EIO;if(out)*out=t;return t;}
clock_t clock(void){FILE*f=fopen("/proc/self/stat","r");char b[128];if(!f)return (clock_t)-1;while(fgets(b,sizeof(b),f)){if(!strncmp(b,"cpu_ticks ",10)){clock_t t=strtoul(b+10,0,10);fclose(f);return t;}}fclose(f);errno=EIO;return (clock_t)-1;}
double difftime(time_t a,time_t b){return (double)a-(double)b;}
