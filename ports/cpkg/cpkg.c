#include <bearssl.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <sys/wait.h>
#include <dirent.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#define DB "/var/db/cpkg/"
#define CACHE "/var/cache/cpkg/"
#define BIN "/usr/local/bin/"
#define LIMIT 1048576
#define LINE 512
struct pkg {char line[LINE],fields[LINE],*v[12];int version[4],visit,color;char address[16];};
static struct pkg *catalog,*installed;
static int nc,ni,catalogcap,installedcap,envcap;
static unsigned char *archive,*envelope;
static char cache[192],path[192],record[192],owner[192],license[96];
static char staged[96],metadata[96],notice[96];
static void fail(const char *s){fprintf(stderr,"cpkg: %s\n",s);exit(1);}
static void namecheck(const char *p){
    if(*p<'a'||*p>'z'||strlen(p)>24)fail("invalid name");
    for(;*p;p++)if(!((*p>='a'&&*p<='z')||(*p>='0'&&*p<='9')||*p=='-'))fail("invalid name");
}
static int numeric(const char *s){
    int n=0;if(!*s)fail("missing number");
    for(;*s;s++){int k=*s-'0';if(k<0||k>9||n>(2147483647-k)/10)fail("invalid number");n=n*10+k;}return n;
}
static void version(const char *s,int *v){
    char b[40];if(strlen(s)>=sizeof(b))fail("version too long");strcpy(b,s);
    char *p=b;for(int i=0;i<3;i++){char *q=strchr(p,'.');if((i<2)!=!!q)fail("expected major.minor.patch");if(q)*q=0;v[i]=numeric(p);if(q)p=q+1;}
}
static int compare(int *a,int *b,int count){for(int i=0;i<count;i++)if(a[i]!=b[i])return a[i]<b[i]?-1:1;return 0;}
static int split(char *s,char **v,int n){
    for(int i=0;i<n;i++){v[i]=s;char *q=strchr(s,'|');if((i+1<n)!=!!q)return -1;if(q)*q=0;if(!*s)return -1;if(q)s=q+1;}return 0;
}
static int load(const char *p,void *buf,int cap){
    int fd=open(p,O_RDONLY);if(fd<0)fail(p);int off=0,n;
    while(off<cap&&(n=read(fd,(char*)buf+off,cap-off))>0)off+=n;
    char c;if(off==cap)n=read(fd,&c,1);if(n!=0||close(fd))fail(p);return off;
}
static void growpkg(struct pkg **p,int *cap,int need){
    if(need<=*cap)return;
    int n=*cap?*cap*2:16;
    while(n<need)n*=2;
    *p=realloc(*p,n*sizeof(**p));
    if(!*p)fail("out of memory");
    *cap=n;
}
static int loadindex(const char *file){
    struct stat st;
    if(lstat(file,&st)||!S_ISREG(st.st_mode)||st.st_size<257||st.st_size>LIMIT)fail("invalid index size");
    if(st.st_size+1>envcap){envcap=(int)st.st_size+1;envelope=realloc(envelope,envcap);if(!envelope)fail("out of memory");}
    return load(file,envelope,envcap);
}
static void save(const char *p,void *buf,int len,int mode){
    int fd=open(p,O_CREAT|O_EXCL|O_WRONLY,mode);if(fd<0)fail(p);
    for(int off=0;off<len;){int n=write(fd,(char*)buf+off,len-off);if(n<=0){close(fd);unlink(p);fail(p);}off+=n;}
    if(fchmod(fd,mode)||close(fd))fail(p);
}
static void drop(const char *p){if(unlink(p)&&errno!=ENOENT)fail(p);}
static void hash(void *buf,int n,unsigned char *sum){
    br_sha256_context c;br_sha256_init(&c);br_sha256_update(&c,buf,n);br_sha256_out(&c,sum);
}
static int matches(void *buf,int n,const char *hex){
    unsigned char h[32];char out[65];hash(buf,n,h);
    for(int i=0;i<32;i++)sprintf(out+2*i,"%02x",(unsigned)h[i]);return !strcmp(out,hex);
}
static void inflate(void){
    int pid=fork(),st;if(pid==0){execl("/bin/mz","mz","d",DB".packed",DB".tar","2097152",(char*)0);_exit(127);}
    if(pid<0||waitpid(pid,&st,0)!=pid||st)fail("package inflation failed");
}
static void fetch(const char *url,const char *dest,const char *address,int limit){
    int in[2],out[2];
    if(pipe(in)||pipe(out))fail("download pipe");
    int fd=open(dest,O_CREAT|O_EXCL|O_WRONLY,0600);
    if(fd<0)fail(dest);
    int pid=fork(),status;
    if(!pid){
        close(in[1]);close(out[0]);close(fd);
        if(dup2(in[0],0)<0||dup2(out[1],1)<0)_exit(126);
        close(in[0]);close(out[1]);
        if(*address)execl("/bin/httpsget","httpsget","-a",address,"-",(char*)0);
        else execl("/bin/httpsget","httpsget","-",(char*)0);
        _exit(127);
    }
    close(in[0]);close(out[1]);
    int sent=0;
    while(pid>0&&url[sent]){
        int n=write(in[1],url+sent,strlen(url+sent));
        if(n<=0)break;
        sent+=n;
    }
    close(in[1]);
    int failed=pid<0||url[sent],total=0;
    char buf[1024];
    while(!failed){
        int n=read(out[0],buf,sizeof(buf));
        if(!n)break;
        if(n<0||n>limit-total){failed=1;break;}
        for(int off=0;off<n;){
            int w=write(fd,buf+off,n-off);if(w<=0){failed=1;break;}off+=w;
        }
        total+=n;
    }
    close(out[0]);if(close(fd))failed=1;
    if(pid>0&&(waitpid(pid,&status,0)!=pid||status))failed=1;
    if(failed){drop(dest);fail("download failed");}
}
static void trusted(const char *path,int directory){
    struct stat st;if(lstat(path,&st)||st.st_uid||(st.st_mode&022)||
       (directory?!S_ISDIR(st.st_mode):!S_ISREG(st.st_mode)))fail(path);
}
static void parse(struct pkg *p,const char *line){
    for(const char *t=line;*t;t++)if((unsigned char)*t<32||(unsigned char)*t>126)fail("invalid record character");
    if(strlen(line)>=LINE)fail("record too long");
    strcpy(p->line,line);strcpy(p->fields,line);
    if(split(p->fields,p->v,12))fail("bad package record");
    char dependencies[LINE];strcpy(dependencies,p->v[5]);
    if(strcmp(dependencies,"-")){
        char *dep=dependencies;while(dep){
            char *next=strchr(dep,',');if(next)*next++=0;
            char *op=strstr(dep,">=");if(!op)fail("invalid dependency");
            *op=0;namecheck(dep);int min[3];version(op+2,min);dep=next;
        }
    }
    namecheck(p->v[0]);version(p->v[1],p->version);p->version[3]=numeric(p->v[2]);
    if(strcmp(p->v[3],"i686")||numeric(p->v[4])>84)fail("incompatible package");
    if(numeric(p->v[8])>LIMIT||strlen(p->v[9])!=64||strlen(p->v[10])!=64||strncmp(p->v[11],"https://",8))fail("invalid asset record");
    for(int j=9;j<=10;j++)if(strspn(p->v[j],"0123456789abcdef")!=64)fail("invalid hash");
}
static void names(const char *name){
    namecheck(name);sprintf(record,DB"%s",name);sprintf(owner,DB".own-%s",name);sprintf(path,BIN"%s",name);sprintf(license,DB".license-%s",name);
    sprintf(staged,DB".pkg-%s",name);sprintf(metadata,DB".rec-%s",name);sprintf(notice,DB".lic-%s",name);
}
static int exists(const char *p){struct stat st;if(!lstat(p,&st))return 1;if(errno!=ENOENT)fail(p);return 0;}
static int same(const char *a,const char *b){
    struct stat x,y;return !lstat(a,&x)&&!lstat(b,&y)&&S_ISREG(x.st_mode)&&S_ISREG(y.st_mode)&&x.st_ino==y.st_ino&&x.st_dev==y.st_dev;
}
static void move(const char *a,const char *b){if(rename(a,b))fail(b);}
static void recover(void){
    if(!exists(DB".journal"))return;
    char j[32];int n=load(DB".journal",j,31);if(n<2||memchr(j,0,n))fail("invalid transaction");j[n]=0;names(j+1);
    if(*j=='-'){
        if(exists(path)){if(!same(path,owner))fail("ownership changed during removal");drop(path);}
        drop(record);drop(owner);drop(license);
    }else if(*j=='+'){
        if(exists(staged)){
            if(!same(path,staged)){
                if(exists(path)&&!same(path,owner))fail("unmanaged destination");
                if(!exists(DB".link")&&link(staged,DB".link"))fail("cannot stage link");
                move(DB".link",path);
            }
            move(staged,owner);
        }
        if(exists(notice))move(notice,license);
        if(exists(metadata))move(metadata,record);
        if(!same(owner,path)||!exists(record))fail("inconsistent journal");
    }else fail("bad journal");
    drop(DB".journal");
}
static void journal(char op,const char *name){
    char j[32];sprintf(j,"%c%s",op,name);drop(DB".intent");save(DB".intent",j,strlen(j),0600);
    move(DB".intent",DB".journal");recover();
}
static int find(struct pkg *p,int count,const char *name){
    int best=-1;for(int i=0;i<count;i++)if(!strcmp(p[i].v[0],name)&&(best<0||compare(p[i].version,p[best].version,4)>0))best=i;return best;
}
static void inventory(void){
    DIR *d=opendir(DB);if(!d)fail(DB);struct dirent *e;ni=0;
    while((e=readdir(d))){if(e->d_name[0]=='.')continue;
        names(e->d_name);char b[514];int n=load(record,b,sizeof(b)-1);b[n]=0;
        if(n<3||(b[0]!='M'&&b[0]!='A')||b[1]!='|')fail("invalid inventory");
        growpkg(&installed,&installedcap,ni+1);
        parse(&installed[ni],b+2);if(strcmp(installed[ni].v[0],e->d_name))fail("inventory name mismatch");
        installed[ni++].visit=b[0];
    }closedir(d);
}
static int indexfile(const char *file,const char *repo,const char *key,int collect,int authenticate){
    int n=loadindex(file);
    if(n<=256)fail("short index");
    char kpath[96];sprintf(kpath,"/etc/cpkg/keys/%s",key);
    unsigned char modulus[256],exp[3]={1,0,1},got[32],want[32];
    trusted(kpath,0);if(load(kpath,modulus,256)!=256||!(modulus[0]&128))fail("invalid RSA modulus");
    br_rsa_public_key pub={modulus,256,exp,3};
    hash(envelope+256,n-256,want);
    if(authenticate&&(!br_rsa_i31_pkcs1_vrfy(envelope,256,BR_HASH_OID_SHA256,32,&pub,got)||memcmp(got,want,32)))fail("invalid index signature");
    envelope[n]=0;char *line=(char*)envelope+256,*q=strchr(line,'\n'),*v[3];
    if(strlen(line)!=(unsigned)n-256||!q)fail("invalid index");*q=0;
    if(split(line,v,3)||(strcmp(v[0],"CPKG1")&&strcmp(v[0],"MXP1"))||strcmp(v[1],repo))fail("wrong repository");
    int seq=numeric(v[2]);
    while(*(line=q+1)){
        q=strchr(line,'\n');if(!q)fail("unterminated index");*q=0;
        struct pkg tmp;
        if(collect)growpkg(&catalog,&catalogcap,nc+1);
        parse(collect?&catalog[nc++]:&tmp,line);
    }return seq;
}
static void repos(int update){
    FILE *f=fopen("/etc/cpkg/repos.conf","r");if(!f)fail("repos.conf");
    char line[LINE],seen[16][25];int count=0;
    while(fgets(line,sizeof(line),f)){
        char *end=strchr(line,'\n');if(!end)fail("invalid repos.conf");*end=0;
        if(!*line||*line=='#')continue;
        char *ip=strrchr(line,'|');int bars=0;
        for(char *s=line;*s;s++)if(*s=='|')bars++;
        if(bars==4){*ip++=0;if(!*ip||strlen(ip)>15||strspn(ip,"0123456789.")!=strlen(ip))fail("invalid address");}else ip="";
        int first=nc;char *v[4];if(split(line,v,4))fail("bad repository configuration");
        namecheck(v[1]);namecheck(v[3]);if(!strcmp(v[0],"off"))continue;
        if(strcmp(v[0],"on")||strncmp(v[2],"https://",8)||count==16)fail("bad repository");
        for(int i=0;i<count;i++)if(!strcmp(seen[i],v[1]))fail("duplicate repository");
        strcpy(seen[count++],v[1]);char file[96];sprintf(file,DB".idx-%s",v[1]);
        if(update){
            drop(DB".download");fetch(v[2],DB".download",ip,LIMIT);
            int next=indexfile(DB".download",v[1],v[3],1,1);
            if(exists(file)){
                int old=indexfile(file,v[1],v[3],0,0);
                if(next<old)fail("repository rollback");
                if(next==old){
                    int n=loadindex(file),m=load(DB".download",archive,LIMIT);
                    if(n!=m||memcmp(envelope,archive,n))fail("sequence reused");
                }
            }
            move(DB".download",file);
        }else if(exists(file))indexfile(file,v[1],v[3],1,1);
        for(int i=first;i<nc;i++)strcpy(catalog[i].address,ip);
    }
    if(ferror(f))fail("repos.conf read");fclose(f);
    if(update&&!count)fail("no enabled repositories");
}
static int octal(unsigned char *p,int n){
    int value=0,i=0;while(i<n&&p[i]==' ')i++;int start=i;
    while(i<n&&p[i]>='0'&&p[i]<='7'){if(value>2*LIMIT)fail("tar size overflow");value=value*8+p[i++]-'0';}
    if(i==start)fail("invalid tar number");while(i<n){if(p[i]&&p[i]!=' ')fail("invalid tar field");i++;}return value;
}
static int at,raw;
static unsigned char *member(const char *name,int *length){
    if(raw-at<512)fail("short tar");unsigned char *h=archive+at;
    int len=strlen(name);if(memcmp(h,name,len)||h[len]||h[345]||h[157]||h[156]!='0'||memcmp(h+257,"ustar\0",6))fail("unexpected tar member");
    int sum=0;for(int i=0;i<512;i++)sum+=i>=148&&i<156?32:h[i];
    if(octal(h+148,8)!=sum)fail("bad tar checksum");
    int n=octal(h+124,12);at+=512;if(n>raw-at)fail("truncated tar");
    unsigned char *data=archive+at;at+=(n+511)&~511;if(at>raw)fail("missing padding");
    *length=n;return data;
}
static void prepare(struct pkg *p,const char *local,int manual){
    char *name=p->v[0];names(name);char base[48];sprintf(base,"/bin/%s",name);if(exists(base))fail("base command conflict");
    if(exists(path)&&!same(owner,path))fail("unmanaged file conflict");
    int old=find(installed,ni,name);
    if(old>=0){
        if(!same(owner,path))fail("installed file missing");
        int size=load(path,archive,LIMIT);if(!matches(archive,size,installed[old].v[10]))fail("modified installed file");
        if(compare(p->version,installed[old].version,4)<0)fail("package downgrade");
        if(installed[old].visit=='M')manual=1;
    }else if(exists(owner))fail("inventory inconsistent");
    sprintf(cache,CACHE"%.32s",p->v[9]);
    if(!local&&exists(cache)){
        struct stat st;
        if(lstat(cache,&st)||!S_ISREG(st.st_mode))fail("invalid cache entry");
        if(st.st_size!=numeric(p->v[8])||!matches(archive,load(cache,archive,LIMIT),p->v[9]))drop(cache);
    }
    int download=!local&&!exists(cache);
    const char *source=local?local:cache;
    if(download){
        source=CACHE".partial";drop(source);
        fetch(p->v[11],source,p->address,numeric(p->v[8]));
    }
    int size=load(source,archive,LIMIT);
    if(size!=numeric(p->v[8])||!matches(archive,size,p->v[9]))fail("asset hash or size mismatch");
    if(download)move(source,cache);
    /* Inflate the bytes just authenticated, even for a caller-owned local file. */
    drop(DB".packed");save(DB".packed",archive,size,0600);
    drop(DB".tar");inflate();
    at=0;raw=load(DB".tar",archive,2097152);int n;
    unsigned char *meta=member("META",&n);
    const char *after=p->line;for(int i=0;i<8;i++)after=strchr(after,'|')+1;
    if(n!=after-p->line||meta[n-1]!='\n'||memcmp(meta,p->line,n-1))fail("metadata mismatch");
    unsigned char *lic=member("LICENSE",&n);int liclen=n;if(!n)fail("missing license");
    char rel[80],manifest[160];sprintf(rel,"usr/local/bin/%s",name);sprintf(manifest,"%s %s\n",p->v[10],rel);
    unsigned char *m=member("MANIFEST",&n);if((unsigned)n!=strlen(manifest)||memcmp(m,manifest,n))fail("invalid manifest");
    unsigned char *payload=member(rel,&n);
    if(n<52||memcmp(payload,"\177ELF\1\1\1",7)||payload[16]!=2||payload[17]||payload[18]!=3||payload[19])fail("invalid i386 executable");
    if(n>LIMIT||!matches(payload,n,p->v[10])||raw-at<1024)fail("invalid payload");
    for(int i=at;i<raw;i++)if(archive[i])fail("unexpected archive entries");
    drop(staged);drop(metadata);drop(DB".link");
    save(staged,payload,n,0755);drop(notice);save(notice,lic,liclen,0644);
    char text[514];sprintf(text,"%c|%s",manual?'M':'A',p->line);save(metadata,text,strlen(text),0644);
    drop(DB".tar");drop(DB".packed");
}
static void deps(struct pkg *p,int installing,const char *remove);
static void resolve(struct pkg *p,const char *file,int manual){
    if(p->visit==1)fail("dependency cycle");if(p->visit==2)return;
    p->visit=1;deps(p,0,0);prepare(p,file,manual);p->visit=2;
}
static void apply(struct pkg *p,const char *file,int manual){
    if(p->visit==3)return;p->visit=3;deps(p,1,0);journal('+',p->v[0]);inventory();
}
static void deps(struct pkg *p,int applying,const char *remove){
    char buf[LINE];strcpy(buf,p->v[5]);if(!strcmp(buf,"-"))return;
    char *s=buf;while(s){
        char *end=strchr(s,',');if(end)*end++=0;
        char *q=strstr(s,">=");if(!q)fail("expected dependency name>=version");
        *q=0;namecheck(s);int ver[4];version(q+2,ver);
        if(remove){if(!strcmp(remove,s))fail("package is required");}
        else{
            int i=find(installed,ni,s);
            if(i<0||compare(installed[i].version,ver,3)<0){
                int j=find(catalog,nc,s);if(j<0||compare(catalog[j].version,ver,3)<0)fail("unsatisfied dependency");
                if(applying)apply(&catalog[j],0,0);else resolve(&catalog[j],0,0);
            }
        }
        s=end;
    }
}
static void checkgraph(struct pkg *p){
    if(p->color==1)fail("dependency cycle");
    if(p->color==2)return;
    p->color=1;
    char buf[LINE];strcpy(buf,p->v[5]);
    char *s=strcmp(buf,"-")?buf:0;
    while(s){
        char *end=strchr(s,',');if(end)*end++=0;
        char *q=strstr(s,">=");*q=0;
        int min[3];version(q+2,min);
        struct pkg *target=0;
        for(int i=0;i<nc;i++)if(catalog[i].visit==2&&!strcmp(catalog[i].v[0],s))target=catalog+i;
        if(!target){int i=find(installed,ni,s);if(i>=0)target=installed+i;}
        if(!target||compare(target->version,min,3)<0)fail("unsatisfied dependency");
        checkgraph(target);s=end;
    }
    p->color=2;
}
static void install(struct pkg *p,const char *file,int manual){
    resolve(p,file,manual);
    for(int i=0;i<nc;i++)catalog[i].color=0;
    for(int i=0;i<ni;i++)installed[i].color=0;
    checkgraph(p);apply(p,file,manual);
}
static void migrate(const char *old,const char *new){
    struct stat a,b;
    if(lstat(new,&b)==0||lstat(old,&a))return;
    if(rename(old,new))fail("legacy package path migration failed");
}
int main(int argc,char **argv){
    const char *cmd=argc>1?argv[1]:"help";char *arg=argc>2?argv[2]:0;
    if(!strcmp(cmd,"help")){puts("cpkg update | search [text] | install NAME|FILE.cpkg | remove NAME | upgrade | list | info NAME | verify | clean");return 0;}
    int mutate=!strcmp(cmd,"update")||!strcmp(cmd,"install")||!strcmp(cmd,"remove")||!strcmp(cmd,"upgrade")||!strcmp(cmd,"clean");
    migrate("/etc/mxp","/etc/cpkg");migrate("/var/db/mxp","/var/db/cpkg");migrate("/var/cache/mxp","/var/cache/cpkg");
    const char *dirs[]={"/etc","/etc/cpkg","/etc/cpkg/keys","/var","/var/db","/var/db/cpkg","/var/cache","/var/cache/cpkg","/usr","/usr/local","/usr/local/bin",0};
    for(int i=0;dirs[i];i++)trusted(dirs[i],1);
    trusted("/etc/cpkg/repos.conf",0);
    if(mutate){
        if(geteuid())fail("root required");
        int lock=open(DB".lock",O_CREAT|O_RDWR,0600);if(lock<0||flock(lock,LOCK_EX|LOCK_NB))fail("database busy or unavailable");
        recover();
    }else if(exists(DB".journal"))fail("pending transaction");
    if(strcmp(cmd,"list")&&strcmp(cmd,"info")&&strcmp(cmd,"search")&&strcmp(cmd,"clean")){
        archive=malloc(2097152);if(!archive)fail("out of memory");
    }
    inventory();
    if(!strcmp(cmd,"update")&&!arg){repos(1);return 0;}
    if(!strcmp(cmd,"list")&&!arg){for(int i=0;i<ni;i++)printf("%s %s-%s %c\n",installed[i].v[0],installed[i].v[1],installed[i].v[2],installed[i].visit);return 0;}
    if(!strcmp(cmd,"verify")&&!arg){for(int i=0;i<ni;i++){names(installed[i].v[0]);if(!same(path,owner)||!matches(archive,load(path,archive,LIMIT),installed[i].v[10]))fail(path);}return 0;}
    if(!strcmp(cmd,"clean")&&!arg){
        DIR *d=opendir(CACHE);if(!d)fail(CACHE);struct dirent *e;
        while((e=readdir(d))){
            if(strlen(e->d_name)!=32||strspn(e->d_name,"0123456789abcdef")!=32)continue;
            sprintf(cache,CACHE"%s",e->d_name);drop(cache);
        }
        closedir(d);
        d=opendir(DB);if(!d)fail(DB);
        while((e=readdir(d))){
            if(strncmp(e->d_name,".pkg-",5)&&strncmp(e->d_name,".rec-",5)&&strncmp(e->d_name,".lic-",5))continue;
            sprintf(cache,DB"%s",e->d_name);drop(cache);
        }
        closedir(d);drop(CACHE".partial");drop(DB".intent");drop(DB".link");
        drop(DB".tar");drop(DB".packed");drop(DB".download");return 0;
    }
    if(!strcmp(cmd,"remove")&&arg&&argc==3){
        int i=find(installed,ni,arg);if(i<0)fail("package not installed");
        for(int j=0;j<ni;j++)deps(&installed[j],0,arg);
        names(arg);if(!same(owner,path)||!matches(archive,load(path,archive,LIMIT),installed[i].v[10]))fail("modified package");
        journal('-',arg);return 0;
    }
    repos(0);
    if(!strcmp(cmd,"search")&&argc<=3){for(int i=0;i<nc;i++)if(!arg||strstr(catalog[i].v[0],arg)||strstr(catalog[i].v[7],arg))printf("%s %s %s\n",catalog[i].v[0],catalog[i].v[1],catalog[i].v[7]);return 0;}
    if(!strcmp(cmd,"info")&&argc==3){int i=find(catalog,nc,arg);if(i>=0)puts(catalog[i].line);else{int j=find(installed,ni,arg);if(j<0)fail("unknown package");puts(installed[j].line);}return 0;}
    if(!strcmp(cmd,"install")&&argc==3){
        int i=find(catalog,nc,arg);char *file=0;
        if(i<0){int n=load(arg,archive,LIMIT);file=arg;for(i=0;i<nc;i++)if(matches(archive,n,catalog[i].v[9]))break;if(i==nc)fail("package absent from trusted catalog");}
        install(&catalog[i],file,1);return 0;
    }
    if(!strcmp(cmd,"upgrade")&&!arg){for(int i=0;i<nc;i++){
        int j=find(installed,ni,catalog[i].v[0]);if(j>=0&&find(catalog,nc,catalog[i].v[0])==i&&compare(catalog[i].version,installed[j].version,4)>0){install(&catalog[i],0,installed[j].visit=='M');}
    }return 0;}
    fail("invalid command; see cpkg help");return 1;
}
