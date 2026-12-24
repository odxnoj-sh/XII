#include <syslog.h>
#include <stdarg.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
static int logmask=0xff;
static int logfd=-1,logoption,logfacility=LOG_USER;
static char logident[64];
static int logopen(void){if(logfd<0)logfd=open("/var/log/messages",O_WRONLY|O_CREAT|O_APPEND|O_CLOEXEC,0644);return logfd;}
void openlog(const char *ident,int option,int facility){
    logoption=option;logfacility=facility&LOG_FACMASK;
    if(!logfacility)logfacility=LOG_USER;
    strlcpy(logident,ident?ident:"",sizeof(logident));
    if(option&LOG_NDELAY)logopen();
}
void closelog(void){if(logfd>=0){close(logfd);logfd=-1;}logident[0]=0;logoption=0;logfacility=LOG_USER;}
int setlogmask(int mask){int old=logmask;if(mask)logmask=mask;return old;}
static const char *levelname(int p){static const char *n[]={"emerg","alert","crit","err","warning","notice","info","debug"};return n[p&7];}
static int logwrite(int fd,const char *p,int n){
    while(n){ssize_t w=write(fd,p,n);if(w<0&&errno==EINTR)continue;if(w<=0){if(!w)errno=EIO;return -1;}p+=w;n-=w;}
    return 0;
}
void vsyslog(int priority,const char *fmt,va_list ap)
{
    if((1<<(priority&7))&~logmask)return;
    if(!(priority&LOG_FACMASK))priority|=logfacility;
    char msg[512],tag[100],line[700];
    int n=vsnprintf(msg,sizeof(msg),fmt,ap);if(n<0)return;
    if(n>=(int)sizeof(msg))n=sizeof(msg)-1;
    while(n>0&&msg[n-1]=='\n')msg[--n]=0;
    if(logoption&LOG_PID)snprintf(tag,sizeof(tag),"%s[%d]",logident,getpid());
    else strlcpy(tag,logident,sizeof(tag));
    int k=snprintf(line,sizeof(line),"<%d>%s%s%s: %s\n",priority,levelname(priority),tag[0]?" ":"",tag,msg);
    if(k<0)return;if(k>=(int)sizeof(line))k=sizeof(line)-1;
    int fd=logopen();int saved=errno;
    int bad=fd<0||logwrite(fd,line,k)<0;if(bad)saved=errno;
    if((logoption&LOG_PERROR)||(bad&&(logoption&LOG_CONS)))logwrite(STDERR_FILENO,line,k);
    if(bad)errno=saved;
}
void syslog(int priority,const char *fmt,...)
{
    va_list ap;va_start(ap,fmt);vsyslog(priority,fmt,ap);va_end(ap);
}
