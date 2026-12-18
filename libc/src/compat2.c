/* MINIXEL POSIX compatibility glue not covered by the core libc sources.
 * These are original MINIXEL implementations; they do not claim to be
 * upstream Picolibc. Functions with no kernel backend fail explicitly with
 * ENOSYS instead of pretending success. */
#include <sys/utsname.h>
#include <sys/time.h>
#include <sys/times.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <utime.h>
#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <errno.h>
#include <limits.h>
#include <minixel.h>
#include <mxabi.h>
#include <search.h>
#define SYSLOG_NAMES
#include <syslog.h>
#include <stdarg.h>
#include <ctype.h>
#include <pwd.h>

static int copyfield(char *dst,size_t cap,const char *path,const char *fallback)
{
    FILE *f=fopen(path,"r");
    size_t n=0;
    if(!f){snprintf(dst,cap,"%s",fallback);return 0;}
    int c;
    while((c=fgetc(f))!=EOF&&c!='\n'&&n+1<cap)dst[n++]=(char)c;
    fclose(f);
    dst[n]=0;
    if(!n)snprintf(dst,cap,"%s",fallback);
    return 0;
}
int uname(struct utsname *u)
{
    if(!u){errno=EINVAL;return -1;}
    memset(u,0,sizeof(*u));
    copyfield(u->sysname,sizeof(u->sysname),"/kern/version","MINIXEL");
    /* /kern/version begins with "MINIXEL 0.4"; keep the product name only. */
    for(char *p=u->sysname;*p;p++)if(*p==' '){*p=0;break;}
    if(gethostname(u->nodename,sizeof(u->nodename))<0)return -1;
    snprintf(u->release,sizeof(u->release),"0.4");
    snprintf(u->version,sizeof(u->version),"MINIXEL ABI 84");
    copyfield(u->machine,sizeof(u->machine),"/kern/arch","i686");
    return 0;
}

int gettimeofday(struct timeval *tv,void *tz)
{
    (void)tz;
    if(!tv){errno=EINVAL;return -1;}
    time_t t=time(0);
    if(t<0)return -1;
    tv->tv_sec=t;
    tv->tv_usec=0;
    return 0;
}
int settimeofday(const struct timeval *tv,const void *tz)
{
    (void)tv;(void)tz;
    errno=ENOSYS;
    return -1;
}
int clock_gettime(int id,struct timespec *ts)
{
    if(!ts){errno=EINVAL;return -1;}
    if(id==CLOCK_REALTIME){time_t t=time(0);if(t<0)return -1;ts->tv_sec=t;ts->tv_nsec=0;return 0;}
    if(id==CLOCK_MONOTONIC){unsigned int t=mx_monoticks();ts->tv_sec=t/100;ts->tv_nsec=(long)(t%100)*10000000L;return 0;}
    if(id==CLOCK_PROCESS_CPUTIME_ID){clock_t t=clock();if(t==(clock_t)-1)return -1;ts->tv_sec=t/CLOCKS_PER_SEC;ts->tv_nsec=(long)(t%CLOCKS_PER_SEC)*(1000000000L/CLOCKS_PER_SEC);return 0;}
    errno=EINVAL;
    return -1;
}
int clock_getres(int id,struct timespec *ts)
{
    if(!ts){errno=EINVAL;return -1;}
    if(id==CLOCK_REALTIME){ts->tv_sec=1;ts->tv_nsec=0;return 0;}
    if(id==CLOCK_MONOTONIC){ts->tv_sec=0;ts->tv_nsec=10000000L;return 0;}
    if(id==CLOCK_PROCESS_CPUTIME_ID){ts->tv_sec=0;ts->tv_nsec=1000000000L/CLOCKS_PER_SEC;return 0;}
    errno=EINVAL;
    return -1;
}
int timespec_get(struct timespec *ts,int base)
{
    if(!ts||base!=TIME_UTC){errno=EINVAL;return 0;}
    if(clock_gettime(CLOCK_REALTIME,ts)<0)return 0;
    return TIME_UTC;
}
int nanosleep(const struct timespec *req,struct timespec *rem)
{
    if(!req||req->tv_sec<0||req->tv_nsec<0||req->tv_nsec>=1000000000L){errno=EINVAL;return -1;}
    /* Check the bound before scaling or narrowing to the 32-bit ABI. */
    long long frac=(req->tv_nsec+9999999L)/10000000L;
    if(req->tv_sec>21474836LL){errno=EINVAL;return -1;}
    unsigned long long total=(unsigned long long)req->tv_sec*100ULL+frac;
    if(total>2147483647ULL){errno=EINVAL;return -1;}
    if(!total)return 0;
    unsigned int start=mx_monoticks(), requested=(unsigned int)total;
    if(mx_result(mx_call(MX_SYS_SLEEP,requested,0,0))<0){
        if(errno==EINTR&&rem){
            unsigned int elapsed=mx_monoticks()-start;
            unsigned int left=elapsed<requested?requested-elapsed:0;
            rem->tv_sec=left/100;rem->tv_nsec=(long)(left%100)*10000000L;
        }
        return -1;
    }
    return 0;
}
static unsigned long long full_ticks(unsigned int lo,unsigned int hi)
{
    return ((unsigned long long)hi << 32) | lo;
}
static int read_cpu_time(struct mx_cpu_time *t)
{
    return mx_result(mx_call(MX_SYS_CPUTIME,(unsigned)t,0,0));
}
clock_t times(struct tms *t)
{
    if(t){
        struct mx_cpu_time q;
        if(read_cpu_time(&q)<0)return (clock_t)-1;
        t->tms_utime=q.self_lo;t->tms_stime=0;
        t->tms_cutime=q.child_lo;t->tms_cstime=0;
    }
    return (clock_t)mx_monoticks();
}
int getrlimit(int resource,struct rlimit *r)
{
    if(!r){errno=EINVAL;return -1;}
    rlim_t v=RLIM_INFINITY;
    switch(resource){
    case RLIMIT_NOFILE:v=32;break;
    case RLIMIT_NPROC:v=48;break;
    case RLIMIT_STACK:v=65536;break;
    case RLIMIT_DATA:v=64UL*1024*1024;break;
    case RLIMIT_AS:v=64UL*1024*1024;break;
    case RLIMIT_CORE:v=0;break;
    case RLIMIT_FSIZE:v=32UL*1024*1024;break;
    case RLIMIT_CPU:case RLIMIT_RSS:case RLIMIT_MEMLOCK:break;
    default:errno=EINVAL;return -1;
    }
    r->rlim_cur=r->rlim_max=v;
    return 0;
}
int setrlimit(int resource,const struct rlimit *r)
{
    struct rlimit old;
    if(!r){errno=EINVAL;return -1;}
    if(getrlimit(resource,&old)<0)return -1;
    /* This kernel has fixed bounded resources; only accepting the current
     * limit is truthful. Lowering a resource is not implemented. */
    if(r->rlim_cur==old.rlim_cur&&r->rlim_max==old.rlim_max)return 0;
    errno=ENOSYS;
    return -1;
}
int getrusage(int who,struct rusage *u)
{
    struct mx_cpu_time q;
    if(!u||(who!=RUSAGE_SELF&&who!=RUSAGE_CHILDREN)){errno=EINVAL;return -1;}
    if(read_cpu_time(&q)<0)return -1;
    unsigned long long t=who==RUSAGE_SELF?full_ticks(q.self_lo,q.self_hi):full_ticks(q.child_lo,q.child_hi);
    memset(u,0,sizeof(*u));
    u->ru_utime.tv_sec=t/100ULL;u->ru_utime.tv_usec=(long)(t%100ULL)*10000L;
    return 0;
}
int getpriority(int which,int who)
{
    int r=mx_call(MX_SYS_GETPRIO,which,who,0);
    if(r<0)return mx_result(r);
    return r-20;
}
int setpriority(int which,int who,int prio)
{
    int r=mx_call(MX_SYS_SETPRIO,which,who,prio);
    /* The generic legacy result decoder treats -1 as unspecified I/O error. */
    if(r==-EPERM){errno=EPERM;return -1;}
    return mx_result(r);
}
int futimens(int fd,const struct timespec times[2]){
    int r=mx_call(MX_SYS_FUTIMENS,fd,(unsigned)times,0);
    if(r==-EPERM){errno=EPERM;return -1;}return mx_result(r);
}
static int timeval_times(const struct timeval *v,struct timespec *t){
    for(int i=0;i<2;i++){
        if(v[i].tv_usec<0||v[i].tv_usec>=1000000){errno=EINVAL;return -1;}
        t[i].tv_sec=v[i].tv_sec;t[i].tv_nsec=v[i].tv_usec*1000;
    }return 0;
}
int utimes(const char *path,const struct timeval times[2]){
    struct timespec t[2];if(!times)return utimensat(AT_FDCWD,path,0,0);
    if(timeval_times(times,t)<0)return -1;return utimensat(AT_FDCWD,path,t,0);
}
int futimes(int fd,const struct timeval times[2]){
    struct timespec t[2];if(!times)return futimens(fd,0);
    if(timeval_times(times,t)<0)return -1;return futimens(fd,t);
}
int utime(const char *path,const struct utimbuf *v){
    struct timespec t[2];if(!v)return utimensat(AT_FDCWD,path,0,0);
    t[0].tv_sec=v->actime;t[1].tv_sec=v->modtime;t[0].tv_nsec=t[1].tv_nsec=0;
    return utimensat(AT_FDCWD,path,t,0);
}
int chmodat(int fd,const char *path,int mode,int flags){return fchmodat(fd,path,mode,flags);}
int mknod(const char *path,int mode,unsigned int dev){if(!S_ISFIFO(mode)){errno=ENOSYS;return -1;}if(dev){errno=EINVAL;return -1;}return mkfifo(path,mode&0777);}
int mkfifo(const char *path,int mode){return mx_result(mx_call(MX_SYS_MKFIFO,(unsigned)path,mode&0777,0));}

/* Binary search tree implementation of the POSIX search.h subset. */
static void *tree_find(const void *key,void *root,int (*cmp)(const void *,const void *),posix_tnode **parent,int *dir)
{
    posix_tnode *n=(posix_tnode *)root,*p=0;
    int d=0;
    while(n){int c=cmp(key,n->key);if(!c){if(parent)*parent=p;if(dir)*dir=d;return n;}p=n;d=c<0?0:1;n=c<0?n->left:n->right;}
    if(parent)*parent=p;if(dir)*dir=d;
    return 0;
}
void *tsearch(const void *key,void **rootp,int (*cmp)(const void *,const void *))
{
    if(!rootp){errno=EINVAL;return 0;}
    posix_tnode *p=0;int d=0;
    void *found=tree_find(key,*rootp,cmp,&p,&d);
    if(found)return found;
    posix_tnode *n=calloc(1,sizeof(*n));
    if(!n)return 0;
    n->key=(void *)key;
    if(!p){*rootp=n;return n;}
    if(d)p->right=n;else p->left=n;
    return n;
}
void *tfind(const void *key,void *const *rootp,int (*cmp)(const void *,const void *))
{
    if(!rootp){errno=EINVAL;return 0;}
    return tree_find(key,(void *)*rootp,cmp,0,0);
}
void *tdelete(const void *key,void **rootp,int (*cmp)(const void *,const void *))
{
    if(!rootp){errno=EINVAL;return 0;}
    posix_tnode **link=(posix_tnode **)rootp,*node;
    while((node=*link)!=0){
        int c=cmp(key,node->key);
        if(!c)break;
        link=c<0?&node->left:&node->right;
    }
    if(!node)return 0;
    posix_tnode *old=node;
    if(!node->left)*link=node->right;
    else if(!node->right)*link=node->left;
    else{
        posix_tnode **sp=&node->right;
        while((*sp)->left)sp=&(*sp)->left;
        posix_tnode *s=*sp;
        *sp=s->right;
        s->left=node->left;
        s->right=node->right;
        *link=s;
    }
    free(old);
    return (void *)1;
}
static void walk(const posix_tnode *n,void (*action)(const void *,int,int),int depth)
{
    if(!n)return;
    action(n,depth,0);
    walk(n->left,action,depth+1);
    action(n,depth,1);
    walk(n->right,action,depth+1);
    action(n,depth,2);
}
void twalk(const void *root,void (*action)(const void *,int,int))
{
    if(action)walk((const posix_tnode *)root,action,0);
}
static void destroy(posix_tnode *n,void (*freefn)(void *))
{
    if(!n)return;
    destroy(n->left,freefn);destroy(n->right,freefn);
    if(freefn)freefn(n->key);
    free(n);
}
void tdestroy(void *root,void (*freefn)(void *)){destroy((posix_tnode *)root,freefn);}

/* Local syslog sink. There is no Unix-domain socket layer in MINIXEL, so
 * messages are appended to /var/log/messages. Failures leave errno set and
 * never pretend the message was delivered. */
static int logmask=0xff;
static int logfd=-1,logoption,logfacility=LOG_USER;
static char logident[64];
static int logopen(void){if(logfd<0)logfd=open("/var/log/messages",O_WRONLY|O_CREAT|O_APPEND,0644);return logfd;}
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

long long strtoimax(const char *s,char **e,int b){return strtoll(s,e,b);}
unsigned long long strtoumax(const char *s,char **e,int b){return strtoull(s,e,b);}
intmax_t imaxabs(intmax_t v){return v<0?-v:v;}
imaxdiv_t imaxdiv(intmax_t a,intmax_t b){imaxdiv_t r;r.quot=a/b;r.rem=a%b;return r;}
int fchown(int fd,uid_t u,gid_t g){
    struct mxat_request a;a.op=MX_SYS_CHOWN;a.dirfd=fd;a.dirfd2=0;
    a.path=(unsigned)"";a.b=u;a.c=g;a.flags=MX_AT_EMPTY;
    return mx_result(mx_call(MX_SYS_ATOP,(unsigned)&a,0,0));
}

long sysconf(int name)
{
    switch(name){
    case _SC_ARG_MAX:return 1536;
    case _SC_CHILD_MAX:return 48;
    case _SC_CLK_TCK:return 100;
    case _SC_NGROUPS_MAX:return 16;
    case _SC_OPEN_MAX:return 32;
    case _SC_PAGESIZE:return 4096;
    case _SC_NPROCESSORS_CONF:case _SC_NPROCESSORS_ONLN:return 1;
    case _SC_HOST_NAME_MAX:return 64;
    case _SC_LOGIN_NAME_MAX:return 32;
    case _SC_PATH_MAX:return 192;
    case _SC_NAME_MAX:return 60;
    case _SC_2_VERSION:return 200809L;
    case _SC_VERSION:return 200809L;
    case _SC_LINE_MAX:return 2048;
    case _SC_TTY_NAME_MAX:return 32;
    default:errno=EINVAL;return -1;
    }
}
long pathconf(const char *path,int name)
{
    struct stat st;
    if(!path||stat(path,&st)<0)return -1;
    switch(name){
    case _PC_LINK_MAX:return 1024;
    case _PC_MAX_CANON:case _PC_MAX_INPUT:return 255;
    case _PC_NAME_MAX:return 60;
    case _PC_PATH_MAX:return 192;
    case _PC_PIPE_BUF:return 4096;
    case _PC_CHOWN_RESTRICTED:return 1;
    case _PC_NO_TRUNC:return 1;
    case _PC_VDISABLE:return 0;
    default:errno=EINVAL;return -1;
    }
}
size_t confstr(int name,char *buf,size_t len)
{
    const char *s=name==_CS_PATH?"/bin:/usr/bin":
                  name==_SC_VERSION?"200809":
                  name==_SC_2_VERSION?"200809":0;
    if(!s){errno=EINVAL;return 0;}
    size_t n=strlen(s)+1;
    if(buf&&len){size_t c=n<len?n:len;memcpy(buf,s,c);buf[c-1]=0;}
    return n;
}
char *getlogin(void)
{
    char *n=getenv("USER");
    if(n&&*n)return n;
    struct passwd *p=getpwuid(getuid());
    return p?p->pw_name:0;
}
int gethostname(char *name,size_t len)
{
    if(!name||!len){errno=EINVAL;return -1;}
    return mx_result(mx_call(MX_SYS_HOSTNAME,(unsigned)name,len,0));
}
int sethostname(const char *name,size_t len){int r=mx_call(MX_SYS_HOSTNAME,(unsigned)name,len,1);if(r==-1){errno=EPERM;return -1;}return mx_result(r);}

int execl(const char *path,const char *arg,...)
{
    char *v[96];int n=0;va_list ap;va_start(ap,arg);
    v[n++]=(char *)arg;
    while(n<95){char *p=va_arg(ap,char *);v[n++]=p;if(!p)break;}
    va_end(ap);
    if(n==95)v[94]=0;
    return execv(path,v);
}
int execlp(const char *path,const char *arg,...)
{
    char *v[96];int n=0;va_list ap;va_start(ap,arg);
    v[n++]=(char *)arg;
    while(n<95){char *p=va_arg(ap,char *);v[n++]=p;if(!p)break;}
    va_end(ap);
    if(n==95)v[94]=0;
    return execvp(path,v);
}
int execle(const char *path,const char *arg,...)
{
    char *v[96];int n=0;va_list ap;va_start(ap,arg);
    v[n++]=(char *)arg;
    while(n<95){char *p=va_arg(ap,char *);v[n++]=p;if(!p)break;}
    char **env=va_arg(ap,char **);
    va_end(ap);
    if(n==95)v[94]=0;
    return execve(path,v,env);
}
struct mx_popen { FILE *f; pid_t pid; };
static struct mx_popen popens[16];
FILE *popen(const char *cmd,const char *mode)
{
    int p[2],slot=-1;
    if(!cmd||!mode||(mode[0]!='r'&&mode[0]!='w')){errno=EINVAL;return 0;}
    for(int i=0;i<16;i++)if(!popens[i].f){slot=i;break;}
    if(slot<0){errno=EMFILE;return 0;}
    if(pipe(p)<0)return 0;
    pid_t pid=fork();
    if(pid<0){int e=errno;close(p[0]);close(p[1]);errno=e;return 0;}
    if(!pid){
        if(mode[0]=='r'){close(p[0]);if(dup2(p[1],1)<0)_exit(127);close(p[1]);}
        else{close(p[1]);if(dup2(p[0],0)<0)_exit(127);close(p[0]);}
        execl("/bin/sh","sh","-c",cmd,(char *)0);
        _exit(127);
    }
    FILE *f;
    if(mode[0]=='r'){close(p[1]);f=fdopen(p[0],mode);}
    else{close(p[0]);f=fdopen(p[1],mode);}
    if(!f){int e=errno;close(mode[0]=='r'?p[0]:p[1]);kill(pid,9);waitpid(pid,0,0);errno=e;return 0;}
    popens[slot].f=f;popens[slot].pid=pid;
    return f;
}
int pclose(FILE *f)
{
    int slot=-1,status=0;
    for(int i=0;i<16;i++)if(popens[i].f==f){slot=i;break;}
    if(slot<0){errno=EINVAL;return -1;}
    pid_t pid=popens[slot].pid;
    popens[slot].f=0;popens[slot].pid=0;
    if(fclose(f)<0){kill(pid,9);waitpid(pid,0,0);return -1;}
    while(waitpid(pid,&status,0)<0)if(errno!=EINTR)return -1;
    return status;
}
void sync(void)
{
    /* Writing "commit" to the storage control node requests a snapshot. */
    int f=open("/kern/storage",O_WRONLY);
    if(f>=0){ssize_t w=write(f,"commit",6);(void)w;close(f);}
}

int isascii(int c){return (unsigned)c<=0x7f;}
int toascii(int c){return c&0x7f;}

CODE prioritynames[]={
    {"alert",LOG_ALERT},{"crit",LOG_CRIT},{"debug",LOG_DEBUG},
    {"emerg",LOG_EMERG},{"err",LOG_ERR},{"error",LOG_ERR},
    {"info",LOG_INFO},{"none",-1},{"notice",LOG_NOTICE},
    {"panic",LOG_EMERG},{"warn",LOG_WARNING},{"warning",LOG_WARNING},
    {0,0}
};
CODE facilitynames[]={
    {"auth",LOG_AUTH},{"authpriv",LOG_AUTHPRIV},{"console",LOG_KERN},
    {"cron",LOG_CRON},{"daemon",LOG_DAEMON},{"ftp",LOG_FTP},
    {"kern",LOG_KERN},{"local0",LOG_LOCAL0},{"local1",LOG_LOCAL1},
    {"local2",LOG_LOCAL2},{"local3",LOG_LOCAL3},{"local4",LOG_LOCAL4},
    {"local5",LOG_LOCAL5},{"local6",LOG_LOCAL6},{"local7",LOG_LOCAL7},
    {"lpr",LOG_LPR},{"mail",LOG_MAIL},{"news",LOG_NEWS},
    {"ntp",LOG_LOCAL0},{"security",LOG_AUTH},{"syslog",LOG_SYSLOG},
    {"user",LOG_USER},{"uucp",LOG_UUCP},{0,0}
};

int clock_settime(int id,const struct timespec *ts)
{
    (void)id;(void)ts;
    /* The RTC is read-only in this ABI; never pretend the clock moved. */
    errno=ENOSYS;
    return -1;
}
char *strsignal(int sig)
{
    static char unknown[24];
    switch(sig){
    case 1:return "Hangup";
    case 2:return "Interrupt";
    case 3:return "Quit";
    case 4:return "Illegal instruction";
    case 5:return "Trace/breakpoint trap";
    case 6:return "Aborted";
    case 7:return "Bus error";
    case 8:return "Floating point exception";
    case 9:return "Killed";
    case 10:return "User defined signal 1";
    case 11:return "Segmentation fault";
    case 12:return "User defined signal 2";
    case 13:return "Broken pipe";
    case 14:return "Alarm clock";
    case 15:return "Terminated";
    case 16:return "Urgent I/O condition";
    case 17:return "Child exited";
    case 18:return "Continued";
    case 19:return "Stopped (signal)";
    case 20:return "Stopped";
    case 21:return "Stopped (tty input)";
    case 22:return "Stopped (tty output)";
    case 23:return "I/O possible";
    case 24:return "CPU time limit exceeded";
    case 25:return "File size limit exceeded";
    case 26:return "Virtual timer expired";
    case 27:return "Profiling timer expired";
    case 28:return "Window changed";
    case 29:return "I/O error";
    case 30:return "Power failure";
    case 31:return "Bad system call";
    default:snprintf(unknown,sizeof(unknown),"Unknown signal %d",sig);return unknown;
    }
}
int system(const char *cmd)
{
    if(!cmd)return 1;
    pid_t pid=fork();
    if(pid<0)return -1;
    if(!pid){
        execl("/bin/sh","sh","-c",cmd,(char *)0);
        _exit(127);
    }
    int st;
    while(waitpid(pid,&st,0)<0){
        if(errno!=EINTR)return -1;
    }
    return st;
}

int daemon(int nochdir,int noclose)
{
    pid_t pid=fork();
    if(pid<0)return -1;
    if(pid)_exit(0);
    if(setsid()<0)return -1;
    if(!nochdir&&chdir("/")<0)return -1;
    if(!noclose){
        int fd=open("/dev/null",O_RDWR);
        if(fd<0)return -1;
        if(dup2(fd,0)<0||dup2(fd,1)<0||dup2(fd,2)<0){if(fd>2)close(fd);return -1;}
        if(fd>2)close(fd);
    }
    return 0;
}

static const char *mx_months[]={"January","February","March","April","May","June",
    "July","August","September","October","November","December"};
static const char *mx_days[]={"Sunday","Monday","Tuesday","Wednesday","Thursday",
    "Friday","Saturday"};
static int mx_prefix(const char *s,const char *word,int min)
{
    int n=0;
    while(word[n]){
        int a=s[n],b=word[n];
        if(!a)return 0;
        if(a>='A'&&a<='Z')a+='a'-'A';
        if(b>='A'&&b<='Z')b+='a'-'A';
        if(a!=b)return 0;
        n++;
    }
    return n>=min;
}
char *strptime(const char *s,const char *f,struct tm *tm)
{
    if(!s||!f||!tm){errno=EINVAL;return 0;}
    int pm=0,have_pm=0;
    while(*f){
        if(isspace((unsigned char)*f)){
            while(isspace((unsigned char)*f))f++;
            while(isspace((unsigned char)*s))s++;
            continue;
        }
        if(*f!='%'){
            if(*s!=*f)return 0;
            s++;f++;continue;
        }
        f++;
        if(*f=='E'||*f=='O')f++;
        int c=*f++;
        int v=0,got=0,max=2;
        switch(c){
        case '%':if(*s!='%')return 0;s++;break;
        case 'n':case 't':while(isspace((unsigned char)*s))s++;break;
        case 'Y':
            while(got<4&&isdigit((unsigned char)*s)){v=v*10+(*s++-'0');got++;}
            if(!got)return 0;tm->tm_year=v-1900;break;
        case 'C':
            while(got<2&&isdigit((unsigned char)*s)){v=v*10+(*s++-'0');got++;}
            if(!got)return 0;tm->tm_year=(tm->tm_year%100)+v*100-1900;break;
        case 'y':
            while(got<2&&isdigit((unsigned char)*s)){v=v*10+(*s++-'0');got++;}
            if(!got)return 0;tm->tm_year=(v<69?2000+v:1900+v)-1900;break;
        case 'j':
            while(got<3&&isdigit((unsigned char)*s)){v=v*10+(*s++-'0');got++;}
            if(!got||v<1||v>366)return 0;tm->tm_yday=v-1;break;
        case 'm':case 'd':case 'e':case 'H':case 'I':case 'M':case 'S':case 'w':case 'u':
            max=c=='j'?3:2;
            while(got<max&&isdigit((unsigned char)*s)){v=v*10+(*s++-'0');got++;}
            if(!got)return 0;
            if(c=='m'){if(v<1||v>12)return 0;tm->tm_mon=v-1;}
            else if(c=='d'||c=='e'){if(v<1||v>31)return 0;tm->tm_mday=v;}
            else if(c=='H'){if(v>23)return 0;tm->tm_hour=v;}
            else if(c=='I'){if(v<1||v>12)return 0;tm->tm_hour=v%12;}
            else if(c=='M'){if(v>59)return 0;tm->tm_min=v;}
            else if(c=='S'){if(v>60)return 0;tm->tm_sec=v;}
            else tm->tm_wday=v%7;
            break;
        case 'a':case 'A':
            for(v=0;v<7;v++)if(mx_prefix(s,mx_days[v],c=='a'?3:1)){
                int n=strlen(mx_days[v]);
                if(c=='a'&&n>3)n=3;
                /* Accept either the abbreviated or the full weekday. */
                if(mx_prefix(s,mx_days[v],3)){
                    int k=3;
                    while(mx_days[v][k]&&s[k]&&tolower((unsigned char)s[k])==tolower((unsigned char)mx_days[v][k]))k++;
                    if(!mx_days[v][k])n=k;
                }
                s+=n;goto nextfmt;
            }
            return 0;
        case 'b':case 'B':case 'h':
            for(v=0;v<12;v++)if(mx_prefix(s,mx_months[v],c=='B'?1:3)){
                int n=strlen(mx_months[v]);
                if(c!='B'){
                    int k=3;
                    while(mx_months[v][k]&&s[k]&&tolower((unsigned char)s[k])==tolower((unsigned char)mx_months[v][k]))k++;
                    if(!mx_months[v][k])n=k;
                }
                s+=n;tm->tm_mon=v;goto nextfmt;
            }
            return 0;
        case 'p':
            if(mx_prefix(s,"AM",2)){s+=2;pm=0;have_pm=1;}
            else if(mx_prefix(s,"PM",2)){s+=2;pm=1;have_pm=1;}
            else return 0;
            break;
        case 'Z':
            if(!*s)return 0;
            while(*s&&!isspace((unsigned char)*s))s++;
            break;
        case 'z':{
            int sign=1,hh=0,mm=0;
            if(*s=='+')s++;
            else if(*s=='-'){sign=-1;s++;}
            else return 0;
            for(got=0;got<2&&isdigit((unsigned char)*s);got++)hh=hh*10+(*s++-'0');
            if(*s==':')s++;
            for(got=0;got<2&&isdigit((unsigned char)*s);got++)mm=mm*10+(*s++-'0');
            tm->tm_gmtoff=sign*(hh*3600L+mm*60L);
            break;
        }
        default:return 0;
        }
nextfmt:
        ;
    }
    if(have_pm){if(pm&&tm->tm_hour<12)tm->tm_hour+=12;if(!pm&&tm->tm_hour==12)tm->tm_hour=0;}
    return (char *)s;
}

int chroot(const char *path){int r=mx_call(MX_SYS_CHROOT,(unsigned)path,0,0);if(r==-1){errno=EPERM;return -1;}return mx_result(r);}
