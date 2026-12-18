#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>
#include <limits.h>
/* Kernel EXEC accepts at most 96 strings of at most 127 bytes. */
#define ENV_MAX 96
static char *owned[ENV_MAX+1];
static unsigned char allocated[ENV_MAX];
static int active;
static int nameok(const char*n){return n&&*n&&!strchr(n,'=');}
static int count(void){int n=0;if(environ)while(n<=ENV_MAX&&environ[n])n++;return n;}
static int activate(void){if(active&&environ==owned)return 0;int n=count();if(n>ENV_MAX){errno=E2BIG;return -1;}for(int i=0;i<n;i++){owned[i]=environ[i];allocated[i]=0;}owned[n]=0;environ=owned;active=1;return 0;}
static int match(const char*s,const char*n,size_t z){return !strncmp(s,n,z)&&s[z]=='=';}
int setenv(const char*n,const char*v,int overwrite){
 if(!nameok(n)||!v){errno=EINVAL;return -1;}
 size_t a=strlen(n),b=strlen(v);if(a>126||b>126-a){errno=E2BIG;return -1;}
 if(activate())return -1;int k=count(),i=0;while(i<k&&!match(owned[i],n,a))i++;
 if(i<k&&!overwrite)return 0;if(i==k&&k==ENV_MAX){errno=E2BIG;return -1;}
 char *s=malloc(a+b+2);if(!s)return -1;memcpy(s,n,a);s[a]='=';memcpy(s+a+1,v,b+1);
 if(i<k&&allocated[i])free(owned[i]);owned[i]=s;allocated[i]=1;if(i==k)owned[i+1]=0;return 0;
}
int unsetenv(const char*n){if(!nameok(n)){errno=EINVAL;return -1;}if(activate())return -1;size_t z=strlen(n);if(z>126)return 0;char key[128];memcpy(key,n,z+1);n=key;int k=count(),w=0;for(int i=0;i<k;i++){if(match(owned[i],n,z)){if(allocated[i])free(owned[i]);}else{owned[w]=owned[i];allocated[w++]=allocated[i];}}owned[w]=0;return 0;}
int clearenv(void){if(activate())return -1;int k=count();for(int i=0;i<k;i++)if(allocated[i])free(owned[i]);owned[0]=0;return 0;}
int putenv(char*s){
 if(!s){errno=EINVAL;return -1;}char*eq=strchr(s,'=');if(!eq)return unsetenv(s);
 size_t z=eq-s;if(!z){errno=EINVAL;return -1;}if(strlen(s)>127){errno=E2BIG;return -1;}
 if(activate())return -1;int k=count(),i=0;while(i<k&&!match(owned[i],s,z))i++;
 if(i==k&&k==ENV_MAX){errno=E2BIG;return -1;}if(i<k&&owned[i]==s)return 0;
 if(i<k&&allocated[i]){if((unsigned)s>=(unsigned)owned[i]&&(unsigned)s<(unsigned)owned[i]+strlen(owned[i])+1){errno=EINVAL;return -1;}free(owned[i]);}owned[i]=s;allocated[i]=0;if(i==k)owned[i+1]=0;return 0;
}
int execv(const char*p,char**a){return execve(p,a,environ);}
int execvp(const char*p,char**a){
 if(!p||!*p){errno=ENOENT;return -1;}if(strchr(p,'/'))return execv(p,a);
 const char *path=getenv("PATH");if(!path)path="/bin";size_t pn=strlen(p);int denied=0,too_long=0;
 for(;;){size_t z=strcspn(path,":");char buf[PATH_MAX];if(z<PATH_MAX&&pn<PATH_MAX&&z+pn+(z?2:1)<=PATH_MAX){
 if(z){memcpy(buf,path,z);buf[z++]='/';}memcpy(buf+z,p,pn+1);execv(buf,a);
 if(errno==EACCES)denied=1;else if(errno!=ENOENT&&errno!=ENOTDIR)return -1;
 }else too_long=1;
 path+=strcspn(path,":");if(!*path)break;path++;}
 errno=denied?EACCES:too_long?ENAMETOOLONG:ENOENT;return -1;
}
