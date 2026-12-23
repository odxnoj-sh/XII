#include <bearssl.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <poll.h>
#include <fcntl.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define CA_FILES 8
#define CA_BYTES 1048576
static br_ssl_client_context client;
static br_x509_minimal_context verifier;
static br_x509_decoder_context decoder;
static br_x509_trust_anchor *anchors;
static size_t anchor_count;
static unsigned char dn[1024],iobuf[BR_SSL_BUFSIZE_BIDI];
static size_t dn_len;
static int dn_error,include,anystatus;
static char response_header[16384],response_line[8192];
static char current_url[8192],current_host[256],current_authority[256],current_port[8],current_path[8192],current_location[8192],next_url[8192];

static void append_dn(void *ctx,const void *data,size_t n)
{
    (void)ctx;
    if(n>sizeof(dn)-dn_len){dn_error=1;return;}
    memcpy(dn+dn_len,data,n);dn_len+=n;
}
static unsigned char *keep(const void *data,size_t n)
{
    unsigned char *p=malloc(n);
    if(p)memcpy(p,data,n);
    return p;
}
static int anchor(const unsigned char *cert,size_t len)
{
    if(anchor_count%32==0){
        void *grown=realloc(anchors,(anchor_count+32)*sizeof(*anchors));
        if(!grown)return -1;
        anchors=grown;
    }
    dn_len=0;dn_error=0;
    br_x509_decoder_init(&decoder,append_dn,0);br_x509_decoder_push(&decoder,cert,len);
    br_x509_pkey *key=br_x509_decoder_get_pkey(&decoder);
    if(!key||!br_x509_decoder_isCA(&decoder)||dn_error||!dn_len)return -1;
    br_x509_trust_anchor *a=&anchors[anchor_count];
    a->flags=BR_X509_TA_CA;a->dn.data=keep(dn,dn_len);a->dn.len=dn_len;a->pkey=*key;
    if(key->key_type==BR_KEYTYPE_RSA){
        a->pkey.key.rsa.n=keep(key->key.rsa.n,key->key.rsa.nlen);
        a->pkey.key.rsa.e=keep(key->key.rsa.e,key->key.rsa.elen);
        if(!a->pkey.key.rsa.n||!a->pkey.key.rsa.e)return -1;
    }else{
        a->pkey.key.ec.q=keep(key->key.ec.q,key->key.ec.qlen);
        if(!a->pkey.key.ec.q)return -1;
    }
    if(!a->dn.data)return -1;
    anchor_count++;return 0;
}
static int trust(const char *path)
{
    int fd=open(path,O_RDONLY),n=0,rc=-1;
    struct stat st;
    size_t used=0,off=0;
    unsigned char *buf=0;
    if(fd<0)return -1;
    if(fstat(fd,&st)<0||st.st_size<1||st.st_size>CA_BYTES||!(buf=malloc(st.st_size)))goto done;
    while(used<(size_t)st.st_size&&(n=read(fd,buf+used,st.st_size-used))>0)used+=n;
    if(used!=(size_t)st.st_size)goto done;
    while(off<used){
        if(used-off<2||buf[off]!=0x30)goto done;
        size_t head=2,length=buf[off+1];
        if(length&0x80){size_t bytes=length&0x7f;length=0;if(!bytes||bytes>4||off+head+bytes>used)goto done;
            while(bytes--)length=length*256+buf[off+head++];}
        if(length>used-off-head||anchor(buf+off,head+length)<0)goto done;
        off+=head+length;
    }
    rc=0;
done:
    free(buf);close(fd);return rc;
}
static int transport_error;
static int rd(void *ctx,unsigned char *buf,size_t n)
{
    int r;
    do {r=read(*(int*)ctx,buf,n);} while(r<0&&errno==EINTR);
    if(r<=0)transport_error=r?errno:0;
    return r>0?r:-1;
}
static int wr(void *ctx,const unsigned char *buf,size_t n)
{
    int r;
    do {r=write(*(int*)ctx,buf,n);} while(r<0&&errno==EINTR);
    if(r<=0)transport_error=r?errno:0;
    return r>0?r:-1;
}
static int write_all(int fd,const void *data,size_t len)
{
    const unsigned char *p=data;
    while(len){int n=write(fd,p,len);if(n<=0)return -1;p+=n;len-=n;}
    return 0;
}
static int request(br_sslio_context *io,const char *authority,const char *path)
{
    const char *parts[]={"GET ",path," HTTP/1.1\r\nHost: ",authority,"\r\nUser-Agent: httpsget/0.1\r\nConnection: close\r\n\r\n"};
    for(int i=0;i<5;i++)if(br_sslio_write_all(io,parts[i],strlen(parts[i])))return -1;
    return br_sslio_flush(io);
}
static int getbyte(br_sslio_context *io,char *c)
{
    return br_sslio_read_all(io,c,1)?-1:0;
}
static int readline(br_sslio_context *io,char *s,size_t cap)
{
    size_t n=0;char c,prev=0;
    while(n+1<cap){if(getbyte(io,&c)<0)return -1;s[n++]=c;
        if(c=='\n'&&prev=='\r'){s[n-2]=0;return (int)n-2;}prev=c;}
    return -1;
}
static int number(const char *p,int *out)
{
    int n=0;if(!*p)return -1;
    while(*p){if(*p<'0'||*p>'9'||n>(2147483647-(*p-'0'))/10)return -1;n=n*10+*p++-'0';}
    *out=n;return 0;
}
static int exact(br_sslio_context *io,char *p,int n)
{
    while(n){int r=br_sslio_read(io,p,n);if(r<=0)return -1;p+=r;n-=r;}
    return 0;
}
static int body(br_sslio_context *io,int length,int chunked)
{
    char buf[1024],line[128];
    if(chunked){
        for(;;){if(readline(io,line,sizeof(line))<0)return -1;int size=0,digits=0;
            for(char *p=line;*p&&*p!=';';p++){int d=*p>='0'&&*p<='9'?*p-'0':*p>='a'&&*p<='f'?*p-'a'+10:*p>='A'&&*p<='F'?*p-'A'+10:-1;
                if(d<0||size>(2147483647-d)/16)return -1;size=size*16+d;digits++;}
            if(!digits)return -1;
            if(!size){do{if(readline(io,line,sizeof(line))<0)return -1;}while(*line);return 0;}
            while(size){int want=size<(int)sizeof(buf)?size:(int)sizeof(buf);if(exact(io,buf,want)<0||write_all(1,buf,want)<0)return -1;size-=want;}
            char cr,lf;if(getbyte(io,&cr)<0||getbyte(io,&lf)<0||cr!='\r'||lf!='\n')return -1;
        }
    }
    while(length){int want=length<0?(int)sizeof(buf):length<(int)sizeof(buf)?length:(int)sizeof(buf);
        int r=br_sslio_read(io,buf,want);
        if(r<=0){
            if(length<0&&br_ssl_engine_current_state(&client.eng)==BR_SSL_CLOSED&&
               br_ssl_engine_last_error(&client.eng)==BR_ERR_OK)return 0;
            return -1;
        }
        if(write_all(1,buf,r)<0)return -1;if(length>0)length-=r;
    }
    return 0;
}
static int response(br_sslio_context *io,char *location,size_t loccap)
{
    char *header=response_header,*line=response_line;int n=0,status=0,length=-1,chunked=0;
    do{if(n==(int)sizeof(response_header)-1||getbyte(io,header+n)<0)return -1;n++;}
    while(n<4||memcmp(header+n-4,"\r\n\r\n",4));header[n]=0;
    char *sp=strchr(header,' ');if(!sp||strncmp(header,"HTTP/1.",7)||sp-header>12||strlen(sp+1)<4){fprintf(stderr,"httpsget: bad status line\n");return -1;}
    if(sp[1]<'0'||sp[1]>'9'||sp[2]<'0'||sp[2]>'9'||sp[3]<'0'||sp[3]>'9'||(sp[4]!=' '&&sp[4]!='\r')){fprintf(stderr,"httpsget: bad status code\n");return -1;}
    status=(sp[1]-'0')*100+(sp[2]-'0')*10+sp[3]-'0';
    if(include&&(anystatus||status/100==2)&&write_all(1,header,n)<0)return -1;
    char *p=strstr(header,"\r\n");if(!p)return -1;p+=2;
    while(*p&&*p!='\r'){
        char *end=strstr(p,"\r\n");if(!end){fprintf(stderr,"httpsget: malformed header line\n");return -1;}int l=end-p;
        if(l>=(int)sizeof(response_line)){fprintf(stderr,"httpsget: header line too long\n");return -1;}memcpy(line,p,l);line[l]=0;
        if(!strncasecmp(line,"Content-Length:",15)){char *v=line+15;while(*v==' '||*v=='\t')v++;int x;
            if(number(v,&x)<0||(length>=0&&length!=x)){fprintf(stderr,"httpsget: invalid Content-Length\n");return -1;}length=x;
        }else if(!strncasecmp(line,"Transfer-Encoding:",18)){char *v=line+18;while(*v==' '||*v=='\t')v++;
            if(strcasecmp(v,"chunked")){fprintf(stderr,"httpsget: unsupported transfer coding\n");return -1;}chunked=1;
        }else if(!strncasecmp(line,"Location:",9)){char *v=line+9;while(*v==' '||*v=='\t')v++;size_t z=strlen(v);
            while(z&&(v[z-1]==' '||v[z-1]=='\t'))v[--z]=0;if(z>=loccap){fprintf(stderr,"httpsget: Location too long\n");return -1;}memcpy(location,v,z+1);
        }
        *end=0;p=end+2;
    }
    if(chunked&&length>=0){fprintf(stderr,"httpsget: conflicting body framing\n");return -1;}
    if(!anystatus&&(status==301||status==302||status==303||status==307||status==308))return *location?1:-1;
    if(!anystatus&&(status<200||status>=300)){fprintf(stderr,"httpsget: HTTP status %d\n",status);return -status;}
    if(status==204||status==304)return 0;
    return body(io,length,chunked);
}
static int parseurl(const char *url,char *host,size_t hcap,char *authority,size_t acap,char *port,size_t pcap,char *path,size_t pathcap)
{
    if(strncmp(url,"https://",8))return -1;const char *p=url+8,*end=p;
    for(const unsigned char*q=(const unsigned char*)url;*q;q++)if(*q<33||*q>126||*q=='#')return -1;
    while(*end&&*end!='/'&&*end!='?'&&*end!='#')end++;
    if(end==p||(size_t)(end-p)>=acap)return -1;memcpy(authority,p,end-p);authority[end-p]=0;
    if(*end=='#')return -1;
    char hostpart[256];if(strlen(authority)>=sizeof(hostpart))return -1;strcpy(hostpart,authority);
    char *colon=strchr(hostpart,':');if(colon){*colon++=0;if(strlen(colon)>=pcap)return -1;strcpy(port,colon);}
    else strcpy(port,"443");
    if(strlen(hostpart)>=hcap||!*hostpart||!*port)return -1;strcpy(host,hostpart);
    for(const char *q=port;*q;q++)if(*q<'0'||*q>'9')return -1;
    int pv=0;if(number(port,&pv)<0||pv<1||pv>65535)return -1;
    int letters=0;for(const char*q=host;*q;q++){if((*q>='a'&&*q<='z')||(*q>='A'&&*q<='Z'))letters++;
        else if(!(*q>='0'&&*q<='9')&&*q!='.'&&*q!='-')return -1;}
    if(!letters)return -1;
    if(!*end||*end=='#')strcpy(path,"/");else if(*end=='?'){if(snprintf(path,pathcap,"/%s",end)<0)return -1;}
    else{if(strlen(end)>=pathcap)return -1;strcpy(path,end);}
    return 0;
}
#include "../../user/httpurl.h"
static int dial(const struct addrinfo *peer)
{
    for(int attempt=0;attempt<3;attempt++){
        int fd=socket(AF_INET,SOCK_STREAM,0),error=0;socklen_t n=sizeof(error);
        if(fd<0)return -1;
        struct pollfd ready={fd,POLLOUT,0};
        if(!fcntl(fd,F_SETFL,O_NONBLOCK)&&(!connect(fd,peer->ai_addr,peer->ai_addrlen)||errno==EINPROGRESS)&&
           poll(&ready,1,6000)==1&&!getsockopt(fd,SOL_SOCKET,SO_ERROR,&error,&n)&&!error&&!fcntl(fd,F_SETFL,0))return fd;
        close(fd);
    }
    return -1;
}
static int fetch(const char *url,const char *address,int limit)
{
    char *current=current_url,*host=current_host,*authority=current_authority,*port=current_port,*path=current_path,*location=current_location;
    if(strlen(url)>=sizeof(current_url))return -1;strcpy(current,url);
    for(int redirects=0;redirects<=limit;redirects++){
        if(parseurl(current,host,sizeof(current_host),authority,sizeof(current_authority),port,sizeof(current_port),path,sizeof(current_path))<0){fprintf(stderr,"httpsget: invalid or insecure redirect URL\n");return -1;}
        struct in_addr ip;if(address&&inet_pton(AF_INET,address,&ip)!=1)return -1;
        br_ssl_client_init_full(&client,&verifier,anchors,anchor_count);
        br_ssl_engine_set_versions(&client.eng,BR_TLS12,BR_TLS12);
        static const uint16_t suites[]={
            BR_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256,BR_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256,
            BR_TLS_ECDHE_ECDSA_WITH_CHACHA20_POLY1305_SHA256,BR_TLS_ECDHE_RSA_WITH_CHACHA20_POLY1305_SHA256,
            BR_TLS_ECDHE_ECDSA_WITH_AES_256_GCM_SHA384,BR_TLS_ECDHE_RSA_WITH_AES_256_GCM_SHA384
        };
        br_ssl_engine_set_suites(&client.eng,suites,sizeof(suites)/sizeof(suites[0]));
        time_t now=time(0);if(now<0)return -1;
        br_x509_minimal_set_time(&verifier,719528+(uint32_t)(now/86400),(uint32_t)(now%86400));
        unsigned char seed[32];if(getentropy(seed,sizeof(seed)))return -1;
        br_ssl_engine_inject_entropy(&client.eng,seed,sizeof(seed));memset(seed,0,sizeof(seed));
        br_ssl_engine_set_buffer(&client.eng,iobuf,sizeof(iobuf),1);
        if(!br_ssl_client_reset(&client,host,0)){fprintf(stderr,"httpsget: TLS initialization failed\n");return -1;}
        struct addrinfo hints={0},*res=0;hints.ai_socktype=SOCK_STREAM;
        if(getaddrinfo(address?address:host,port,&hints,&res)){fprintf(stderr,"httpsget: DNS lookup failed\n");return -1;}
        int fd=dial(res),r;freeaddrinfo(res);
        if(fd<0){fprintf(stderr,"httpsget: connection failed\n");return -1;}
        br_sslio_context io;br_sslio_init(&io,&client.eng,rd,&fd,wr,&fd);location[0]=0;
        int handshake=br_sslio_flush(&io);
        r=handshake?handshake:request(&io,authority,path);if(!r)r=response(&io,location,sizeof(current_location));
        int tls=br_ssl_engine_last_error(&client.eng);close(fd);
        if(r==1){if(redirects==limit){fprintf(stderr,"httpsget: redirect limit exceeded\n");return -1;}
            if(httpredirect(next_url,sizeof(next_url),current,location)<0||strncmp(next_url,"https://",8)){fprintf(stderr,"httpsget: invalid or insecure redirect\n");return -1;}strcpy(current,next_url);continue;}
        if(r<0){if(r>-400){
            if(tls==BR_ERR_X509_NOT_TRUSTED)fprintf(stderr,"httpsget: certificate chain is not trusted\n");
            else if(tls==BR_ERR_X509_BAD_SERVER_NAME)fprintf(stderr,"httpsget: certificate hostname mismatch\n");
            else if(tls==BR_ERR_X509_EXPIRED)fprintf(stderr,"httpsget: certificate is outside its validity period\n");
            else if(tls==BR_ERR_X509_TIME_UNKNOWN)fprintf(stderr,"httpsget: certificate time cannot be checked\n");
            else if(tls==BR_ERR_IO)fprintf(stderr,"httpsget: %s during %s with %s\n",
                transport_error?strerror(transport_error):"unexpected TCP EOF",handshake?"TLS handshake":"HTTP exchange",host);
            else if(tls)fprintf(stderr,"httpsget: TLS failure %d\n",tls);
            else fprintf(stderr,"httpsget: incomplete or malformed response\n");
        }return -1;}
        return 0;
    }
    return -1;
}
int main(int argc,char **argv)
{
    const char *ca[CA_FILES]={"/etc/ca.der"},*address=0;int ca_count=1,explicit_ca=0,i=1,limit=5;
    while(i<argc-1){
        if(!strcmp(argv[i],"-C")&&i+1<argc){if(!explicit_ca){ca_count=0;explicit_ca=1;}if(ca_count==CA_FILES){fprintf(stderr,"httpsget: too many CA files\n");return 2;}ca[ca_count++]=argv[i+1];i+=2;}
        else if(!strcmp(argv[i],"-a")&&i+1<argc){address=argv[i+1];i+=2;}
        else if(!strcmp(argv[i],"-R")&&i+1<argc){
            if(number(argv[i+1],&limit)<0||limit>5)return 2;
            i+=2;
        }else if(!strcmp(argv[i],"-i")){include=1;i++;}
        else if(!strcmp(argv[i],"-n")){anystatus=1;i++;}
        else break;
    }
    if(i+1!=argc||(strcmp(argv[i],"-")&&strncmp(argv[i],"https://",8))){
        fprintf(stderr,"usage: httpsget [-i] [-n] [-C ca.der ...] [-a IPv4] [-R 0..5] URL\n");return 2;
    }
    for(int j=0;j<ca_count;j++)if(trust(ca[j])<0){fprintf(stderr,"httpsget: cannot load CA certificate: %s\n",ca[j]);return 1;}
    const char *url=argv[i];
    if(!strcmp(url,"-")){
        int used=0;
        while(used<(int)sizeof(next_url)-1){
            int n=read(0,next_url+used,sizeof(next_url)-1-used);
            if(n<0)return 1;
            if(!n)break;
            used+=n;
        }
        if(used==(int)sizeof(next_url)-1||!used)return 1;
        next_url[used]=0;url=next_url;
    }
    return fetch(url,address,limit)?1:0;
}
