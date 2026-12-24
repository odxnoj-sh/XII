#include "k.h"
#include "nic.h"
#include "lwip/tcp.h"
#include "lwip/udp.h"
#include "lwip/dns.h"

#ifdef __x86_64__
#define UDP_QUEUE 32
#else
#define UDP_QUEUE 4
#endif
struct packet {struct pbuf *data;ip_addr_t from;ushort port;};
struct endpoint {
    int used, listening, connecting, connected, error, eof, shutread, shutwrite;
    int child, nextchild, backlog;
    uint connect_until;
    struct tcp_pcb *tcp;
    struct udp_pcb *udp;
    struct inflow rx;
    uint query;
    int dnsdone;
    ip_addr_t result;
    struct packet packets[UDP_QUEUE];
    unsigned head, count;
};
static struct endpoint ep[NETSLOTS];
struct address {ushort family,port;uint ip,pad[2];};

static int allocslot(void)
{
    for(int i=0;i<NETSLOTS;i++)if(!ep[i].used){ep[i].used=1;return i;}
    return -23;
}
static int errnum(err_t e)
{
    switch(e){
    case ERR_OK:return 0;
    case ERR_USE:return 98;
    case ERR_MEM:case ERR_BUF:return 105;
    case ERR_RTE:return 101;
    case ERR_RST:return 104;
    case ERR_TIMEOUT:return 110;
    case ERR_CONN:return 107;
    default:return 103;
    }
}
static void failed(void *arg,err_t e)
{
    struct endpoint *s=arg;
    s->tcp=0;s->error=s->connecting&&e==ERR_RST?111:errnum(e);s->connecting=0;s->connected=0;s->eof=1;
    wakeio();
}
static err_t streamin(void *arg,struct tcp_pcb *pcb,struct pbuf *p,err_t err)
{
    struct endpoint *s=arg;
    (void)err;
    if(!p)s->eof=1;
    else if(s->shutread){tcp_recved(pcb,p->tot_len);pbuf_free(p);}
    else inflow_add(&s->rx,p);
    wakeio();return ERR_OK;
}
static err_t sent(void *arg,struct tcp_pcb *pcb,u16_t n)
{
    (void)arg;(void)pcb;(void)n;wakeio();return ERR_OK;
}
static void destroyed(u8_t id,void *arg)
{
    (void)id;
    if(arg){struct endpoint *s=arg;s->tcp=0;s->eof=1;wakeio();}
}
static const struct tcp_ext_arg_callbacks life={.destroy=destroyed};
static void stream(struct endpoint *s,struct tcp_pcb *pcb)
{
    tcp_ext_arg_set_callbacks(pcb,0,&life);tcp_ext_arg_set(pcb,0,s);
    s->tcp=pcb;tcp_arg(pcb,s);tcp_err(pcb,failed);tcp_recv(pcb,streamin);tcp_sent(pcb,sent);
}
static err_t accepted(void *arg,struct tcp_pcb *pcb,err_t err)
{
    struct endpoint *s=arg;
    if(!pcb||err!=ERR_OK)return ERR_MEM;
    int *tail=&s->child,queued=0;
    while(*tail){queued++;tail=&ep[*tail-1].nextchild;}
    int slot=queued<s->backlog?allocslot():-1;
    if(slot<0){tcp_abort(pcb);return ERR_ABRT;}
    stream(ep+slot,pcb);ep[slot].connected=1;*tail=slot+1;wakeio();return ERR_OK;
}
static err_t established(void *arg,struct tcp_pcb *pcb,err_t err)
{
    struct endpoint *s=arg;(void)pcb;
    s->connecting=0;s->connected=err==ERR_OK;s->error=errnum(err);wakeio();return ERR_OK;
}
static void datagram(void *arg,struct udp_pcb *pcb,struct pbuf *p,const ip_addr_t *ip,u16_t port)
{
    struct endpoint *s=arg;(void)pcb;
    if(s->count==UDP_QUEUE){pbuf_free(p);return;}
    struct packet *packet=&s->packets[(s->head+s->count)%UDP_QUEUE];
    packet->data=p;packet->from=*ip;packet->port=port;
    s->count++;wakeio();
}
static void connectexpire(struct endpoint *s)
{
    if(!s->connecting||(int)(ticks-s->connect_until)<0)return;
    if(s->tcp){tcp_ext_arg_set(s->tcp,0,0);tcp_arg(s->tcp,0);tcp_recv(s->tcp,0);tcp_err(s->tcp,0);tcp_sent(s->tcp,0);tcp_abort(s->tcp);}
    s->tcp=0;s->connecting=0;s->connected=0;s->error=110;s->eof=1;wakeio();
}
void socktimeouts(void)
{
    for(int i=0;i<NETSLOTS;i++)connectexpire(&ep[i]);
}
void sockclose(int slot)
{
    struct endpoint *s=ep+slot;
    while(s->child){
        int child=s->child-1;
        s->child=ep[child].nextchild;sockclose(child);
    }
    inflow_drop(&s->rx);
    if(s->udp){
        while(s->count){
            pbuf_free(s->packets[s->head].data);
            s->head=(s->head+1)%UDP_QUEUE;s->count--;
        }
        udp_remove(s->udp);
    }
    if(s->tcp){
        tcp_ext_arg_set(s->tcp,0,0);
        tcp_arg(s->tcp,0);
        if(s->listening)tcp_accept(s->tcp,0);
        else {tcp_recv(s->tcp,0);tcp_err(s->tcp,0);tcp_sent(s->tcp,0);}
        if(tcp_close(s->tcp)!=ERR_OK)tcp_abort(s->tcp);
    }
    memset(s,0,sizeof(*s));
}
int sockevents(int slot,int mask)
{
    struct endpoint *s=ep+slot;
    connectexpire(s);
    int flags=s->error?MPOLLERR:0;
    if(s->eof)flags|=MPOLLHUP;
    if(s->rx.count||s->count||s->child||s->eof||s->shutread)flags|=mask&MPOLLIN;
    if(s->udp||s->error||(s->connected&&!s->shutwrite&&s->tcp&&tcp_sndbuf(s->tcp)&&tcp_sndqueuelen(s->tcp)<TCP_SND_QUEUELEN))flags|=mask&MPOLLOUT;
    return flags;
}
static int waitio(int flags){return flags&NONBLOCK?-11:retry();}
static int transfer(struct endpoint *s,int wr,char *buf,uint size,int flags,struct address *dst)
{
    if(!wr&&s->udp&&s->count){
        struct pbuf *p=s->packets[s->head].data;
        uint n=size<p->tot_len?size:p->tot_len;
        pbuf_copy_partial(p,buf,n,0);pbuf_free(p);
        s->head=(s->head+1)%UDP_QUEUE;s->count--;
        return n;
    }
    if(!wr&&s->rx.count){
        uint n=inflow_take(&s->rx,buf,size);
        if(s->tcp)tcp_recved(s->tcp,n);
        return n;
    }
    if(s->error)return -s->error;
    if(!wr&&(s->eof||s->shutread))return 0;
    if(!s->udp&&!s->connected)return -107;
    if(!wr)return !size&&!s->udp?0:waitio(flags);
    if(s->shutwrite||(!s->udp&&!s->tcp))return -32;
    if(s->udp){
        if(!dst&&!s->connected)return -89;
        if(size>1472)return -90;
        struct pbuf *p=pbuf_alloc(PBUF_TRANSPORT,size,PBUF_RAM);
        if(!p)return -105;
        pbuf_take(p,buf,size);
        ip_addr_t ip={dst?dst->ip:0};
        err_t e=dst?udp_sendto(s->udp,p,&ip,lwip_ntohs(dst->port)):udp_send(s->udp,p);
        pbuf_free(p);return e?-errnum(e):(int)size;
    }
    if(dst)return -106;
    if(!size)return 0;
    if(size>tcp_sndbuf(s->tcp))size=tcp_sndbuf(s->tcp);
    if(!size)return waitio(flags);
    if(size>0xffff)size=0xffff;
    err_t e=tcp_write(s->tcp,buf,size,TCP_WRITE_FLAG_COPY);
    if(e==ERR_MEM)return flags&NONBLOCK?-11:retryat(ticks+25);
    if(e)return -errnum(e);
    tcp_output(s->tcp);return size;
}
int sockdata(int slot,int wr,char *buf,uint n,int flags)
{
    return transfer(ep+slot,wr,buf,n,flags,0);
}
static int outputaddr(unsigned long ptr,unsigned long len,ip_addr_t ip,ushort port)
{
    if(!valid(len,4,1))return -14;
    uint n=*(uint*)len;
    struct address addr={2,lwip_htons(port),ip.addr,{0}};
    if(n>sizeof(addr))n=sizeof(addr);
    if(!valid(ptr,n,1))return -14;
    memcpy((void*)ptr,&addr,n);*(uint*)len=sizeof(addr);return 0;
}
static uint nextquery;
static void resolved(const char *name,const ip_addr_t *addr,void *arg)
{
    (void)name;
    for(int i=0;i<NETSLOTS;i++)if(ep[i].query==(unsigned long)arg){
        ep[i].dnsdone=addr?1:-1;
        if(addr)ep[i].result=*addr;
        wakeio();return;
    }
}
static int resolve(struct endpoint *s,unsigned long name,unsigned long dst)
{
    if(!s->udp)return -22;
    if(!valid(dst,4,1))return -14;
    if(!s->query){
        char host[DNS_MAX_NAME_LENGTH];
        if(ustr(name,host,sizeof(host))<0)return -22;
        do {s->query=++nextquery;}while(!s->query);
        err_t err=dns_gethostbyname(host,&s->result,resolved,(void*)(unsigned long)s->query);
        if(err!=ERR_INPROGRESS)s->dnsdone=err==ERR_OK?1:-1;
    }
    if(!s->dnsdone)return retry();
    int ok=s->dnsdone>0;s->query=0;s->dnsdone=0;
    if(!ok)return -2;
    memcpy((void*)dst,&s->result.addr,4);return 0;
}
int socketcall(uint op,uint fd,unsigned long argv)
{
    unsigned long a[5];int flags=0;
    if(!valid(argv,sizeof(a),0))return -14;
    memcpy(a,(void*)argv,sizeof(a));
    if(op==NS_SOCKET){
        uint type=a[0]&~(NONBLOCK|CLOEXEC);
        if(fd!=2)return -97;
        if(type!=1&&type!=2)return -94;
        if(a[1]&&a[1]!=(type==1?6u:17u))return -93;
        int i=allocslot();if(i<0)return i;
        struct endpoint *s=ep+i;
        if(type==1){struct tcp_pcb *p=tcp_new();if(p)stream(s,p);}
        else {s->udp=udp_new();if(s->udp)udp_recv(s->udp,datagram,s);}
        int r=(s->tcp||s->udp)?sockattach(i,a[0]&(NONBLOCK|CLOEXEC)):-105;
        if(r<0)sockclose(i);
        return r;
    }
    int i=sockslot(fd,&flags);if(i<0)return i;
    struct endpoint *s=ep+i;
    connectexpire(s);
    if(op==NS_RESOLVE)return resolve(s,a[0],a[1]);
    if(op==NS_SETOPT){
        uint option=a[0]!=1?0:a[1]==2?SOF_REUSEADDR:a[1]==9?SOF_KEEPALIVE:0;
        if(!option&&(a[0]!=6||a[1]!=1||!s->tcp||s->listening))return -92;
        if(a[3]!=4)return -22;
        if(!valid(a[2],4,0))return -14;
        if(option){
            u8_t *options=s->tcp?&s->tcp->so_options:&s->udp->so_options;
            if(*(int*)a[2])*options|=option;else *options&=~option;
            return 0;
        }
        if(*(int*)a[2])tcp_nagle_disable(s->tcp);else tcp_nagle_enable(s->tcp);
        return 0;
    }
    if(op==NS_GETOPT){
        int nodelay=a[0]==6&&a[1]==1&&s->tcp&&!s->listening;
        if(!nodelay&&(a[0]!=1||a[1]!=4))return -92;
        if(!valid(a[3],4,1)||!valid(a[2],4,1))return -14;
        if(*(uint*)a[3]<4)return -22;
        *(int*)a[2]=nodelay?!!tcp_nagle_disabled(s->tcp):s->error;if(!nodelay)s->error=0;*(uint*)a[3]=4;return 0;
    }
    if(s->error&&op!=NS_RECV)return -s->error;
    if(op==NS_LISTEN){
        if(!s->tcp||s->connected||s->connecting)return -22;
        int limit=(int)a[0];
        s->backlog=limit<1?1:limit>=NETSLOTS?NETSLOTS-1:limit;
        if(s->listening)return 0;
        tcp_ext_arg_set(s->tcp,0,0);
        struct tcp_pcb *p=tcp_listen_with_backlog(s->tcp,1);
        if(!p){tcp_ext_arg_set(s->tcp,0,s);return -105;}
        s->tcp=p;s->listening=1;tcp_arg(p,s);tcp_accept(p,accepted);return 0;
    }
    if(op==NS_ACCEPT){
        if(!s->listening)return -22;
        if(!s->child)return waitio(flags);
        int child=s->child-1;struct tcp_pcb *p=ep[child].tcp;
        if(!p){s->child=ep[child].nextchild;sockclose(child);return -103;}
        if(a[0]&&outputaddr(a[0],a[1],p->remote_ip,p->remote_port)<0)return -14;
        int r=sockattach(child,0);
        if(r>=0){s->child=ep[child].nextchild;ep[child].nextchild=0;}
        return r;
    }
    if(op==NS_LOCAL||op==NS_PEER){
        int peer=op==NS_PEER;
        if(peer&&!s->connected)return -107;
        if(!s->udp&&!s->tcp)return -107;
        ip_addr_t ip=s->udp?(peer?s->udp->remote_ip:s->udp->local_ip):(peer?s->tcp->remote_ip:s->tcp->local_ip);
        ushort port=s->udp?(peer?s->udp->remote_port:s->udp->local_port):(peer?s->tcp->remote_port:s->tcp->local_port);
        return outputaddr(a[0],a[1],ip,port);
    }
    if(op==NS_SHUTDOWN){
        if(!s->tcp||!s->connected)return -107;
        if(a[0]>2)return -22;
        if(a[0]!=0&&!s->shutwrite){
            err_t e=tcp_shutdown(s->tcp,0,1);
            if(e)return -errnum(e);
            s->shutwrite=1;
        }
        if(a[0]!=1){
            s->shutread=1;
            for(uint n=inflow_drop(&s->rx),m;n;n-=m)tcp_recved(s->tcp,m=n<0xffff?n:0xffff);
        }
        wakeio();return 0;
    }
    struct address addr;
    if(op==NS_BIND||op==NS_CONNECT||(op==NS_SEND&&a[3])){
        unsigned long ptr=op==NS_SEND?a[3]:a[0],n=op==NS_SEND?a[4]:a[1];
        if(n<sizeof(addr))return -22;
        if(!valid(ptr,sizeof(addr),0))return -14;
        memcpy(&addr,(void*)ptr,sizeof(addr));if(addr.family!=2)return -97;
        ip_addr_t ip={addr.ip};ushort port=lwip_ntohs(addr.port);
        if(op==NS_BIND){
            if(s->listening||s->connected||s->connecting||(!s->udp&&!s->tcp))return -22;
            return -errnum(s->udp?udp_bind(s->udp,&ip,port):tcp_bind(s->tcp,&ip,port));
        }
        if(op==NS_CONNECT){
            if(s->udp){err_t e=udp_connect(s->udp,&ip,port);s->connected=!e;return -errnum(e);}
            if(s->listening||!s->tcp)return -22;
            if(s->connected)return flags&NONBLOCK?-106:0;
            if(s->connecting)return flags&NONBLOCK?-114:retryat(s->connect_until);
            err_t e=tcp_connect(s->tcp,&ip,port,established);
            if(e)return -errnum(e);
            s->connecting=1;s->connect_until=ticks+1500;return flags&NONBLOCK?-115:retryat(s->connect_until);
        }
    }
    if(op==NS_SEND||op==NS_RECV){
        if(a[2])return -95;
        if(!valid(a[0],a[1],op==NS_RECV))return -14;
        if(op==NS_RECV&&a[3]&&(s->count||(s->rx.count&&s->tcp))){
            ip_addr_t ip=s->udp?s->packets[s->head].from:s->tcp->remote_ip;
            if(outputaddr(a[3],a[4],ip,s->udp?s->packets[s->head].port:s->tcp->remote_port)<0)return -14;
        }
        return transfer(s,op==NS_SEND,(void*)a[0],a[1],flags,a[3]?&addr:0);
    }
    return -38;
}
