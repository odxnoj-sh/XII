#include <pwd.h>
#include <grp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
/* Standard flat-file account lookup. Results survive until the next call
 * to the same database. No password verification or supplementary groups. */
#define LINE 1024
#define MEMBERS 64
static FILE *pwfile,*grfile;
static char pwline[LINE],grline[LINE];
static struct passwd pw;
static struct group gr;
static char *members[MEMBERS+1];
static int line(FILE*f,char*b){while(fgets(b,LINE,f)){size_t n=strlen(b);if(n&&b[n-1]=='\n')b[--n]=0;else if(!feof(f)){int c;while((c=fgetc(f))!=EOF&&c!='\n');continue;}if(n&&b[n-1]=='\r')b[--n]=0;if(n&&b[0]!='#')return 1;}return 0;}
static int split(char*b,char**v,int n){for(int i=0;i<n;i++){v[i]=b;char*p=strchr(b,':');if(i==n-1)return !p;if(!p)return 0;*p=0;b=p+1;}return 0;}
static int id(const char*s,unsigned int*out){if(!*s)return 0;unsigned int n=0;while(*s){if(*s<'0'||*s>'9'||n>(2147483647U-(unsigned int)(*s-'0'))/10)return 0;n=n*10+*s++-'0';}*out=n;return 1;}
static struct passwd *readpw(FILE*f){char*v[7];while(line(f,pwline)){if(!split(pwline,v,7)||!*v[0]||!id(v[2],&pw.pw_uid)||!id(v[3],&pw.pw_gid))continue;pw.pw_name=v[0];pw.pw_passwd=v[1];pw.pw_gecos=v[4];pw.pw_dir=v[5];pw.pw_shell=v[6];return &pw;}return 0;}
static struct group *readgr(FILE*f){char*v[4];while(line(f,grline)){if(!split(grline,v,4)||!*v[0]||!id(v[2],&gr.gr_gid))continue;int n=0;char*p=v[3];while(*p&&n<MEMBERS){members[n++]=p;char*q=strchr(p,',');if(!q){p+=strlen(p);break;}*q=0;p=q+1;}if(*p)continue;members[n]=0;gr.gr_name=v[0];gr.gr_passwd=v[1];gr.gr_mem=members;return &gr;}return 0;}
void endpwent(void){if(pwfile)fclose(pwfile);pwfile=0;}
void setpwent(void){endpwent();pwfile=fopen("/etc/passwd","r");}
struct passwd *getpwent(void){if(!pwfile)setpwent();return pwfile?readpw(pwfile):0;}
void endgrent(void){if(grfile)fclose(grfile);grfile=0;}
void setgrent(void){endgrent();grfile=fopen("/etc/group","r");}
struct group *getgrent(void){if(!grfile)setgrent();return grfile?readgr(grfile):0;}
static struct passwd *findpw(const char*name,uid_t uid){FILE*f=fopen("/etc/passwd","r");if(!f)return 0;struct passwd*p;while((p=readpw(f))){if(name?!strcmp(name,p->pw_name):uid==p->pw_uid)break;}fclose(f);return p;}
static struct group *findgr(const char*name,gid_t gid){FILE*f=fopen("/etc/group","r");if(!f)return 0;struct group*p;while((p=readgr(f))){if(name?!strcmp(name,p->gr_name):gid==p->gr_gid)break;}fclose(f);return p;}
struct passwd *getpwnam(const char*n){return n?findpw(n,0):0;}
struct passwd *getpwuid(uid_t u){return findpw(0,u);}
struct group *getgrnam(const char*n){return n?findgr(n,0):0;}
struct group *getgrgid(gid_t g){return findgr(0,g);}

int initgroups(const char *name,gid_t primary){
    if(!name){errno=EINVAL;return -1;}
    FILE *f=fopen("/etc/group","r");if(!f)return -1;
    gid_t ids[16];int n=1;ids[0]=primary;struct group *g;
    while((g=readgr(f))){
        int found=0;for(int i=0;g->gr_mem[i];i++)if(!strcmp(name,g->gr_mem[i]))found=1;
        if(!found)continue;
        for(int i=0;i<n;i++)if(ids[i]==g->gr_gid)found=0;
        if(found){if(n==16){fclose(f);errno=E2BIG;return -1;}ids[n++]=g->gr_gid;}
    }
    if(ferror(f)){fclose(f);errno=EIO;return -1;}
    if(fclose(f))return -1;
    return setgroups(n,ids);
}
