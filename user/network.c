#include "u.h"
#include "netabi.h"
static void ncopy(void *vd,const void *vs,int n){char*d=vd;const char*s=vs;while(n--)*d++=*s++;}
static char *nfind(const char*s,const char*t){for(;*s;s++){const char*a=s,*b=t;while(*a&&*b&&*a==*b)a++,b++;if(!*b)return (char*)s;}return 0;}
static char *ncopystr(char*d,const char*s){char*r=d;while((*d++=*s++));return r;}
static int get(const char *p, char *s, int n)
{
	int f = open(p, RD);
	if (f < 0)
		return -1;
	int r = read(f, s, n - 1);
	close(f);
	if (r >= 0) {
		if (r && s[r - 1] == '\n')
			r--;
		s[r] = 0;
	}
	return r;
}

static int set(const char *p, const char *s)
{
	int f = open(p, WR);
	if (f < 0)
		return 1;
	int n = len(s), r = write(f, s, n);
	close(f);
	return r != n;
}

static int add(char *s, int n, const char *t)
{
	int a = len(s);
	if (len(t) >= n - a)
		return -1;
	while ((s[a++] = *t++));
	return 0;
}

struct chan {
	int clone, ctl, fd;char status[80];
};
static void done(struct chan *c)
{
	if (c->fd >= 0)
		close(c->fd);
	if (c->ctl >= 0)
		close(c->ctl);
	if (c->clone >= 0)
		close(c->clone);
}

static int dial(struct chan *c, const char *proto, const char *ip, const char *port)
{
	*c = (struct chan) { -1, -1, -1 };
	char root[40], p[80], dir[60], id[4], cmd[80] = "connect ";
	if (join(root, 40, "/net", proto) || join(p, 80, root, "clone") || add(cmd, 80, ip)
	    || add(cmd, 80, "!") || add(cmd, 80, port))
		return -1;
	c->clone = open(p, RD);
	if (c->clone < 0)
		goto fail;
	int n = read(c->clone, id, 3);
	if (n < 2)
		goto fail;
	id[n - 1] = 0;
	join(dir, 60, root, id);
	join(c->status,80,dir,"status");join(p, 80, dir, "ctl");
	c->ctl = open(p, WR);
	if (c->ctl < 0 || put(c->ctl, cmd) < 0)
		goto fail;
	join(p, 80, dir, "data");
	c->fd = open(p, RW);
	if (c->fd >= 0)
		return 0;
      fail:done(c);
	return -1;
}

static int ipstr(const char *s)
{
	for (int k = 0; k < 4; k++) {
		int v = 0, n = 0;
		while (*s >= '0' && *s <= '9') {
			if(n==3)return 0;
			v = v * 10 + *s++ - '0';
			n++;
		}
		if (!n || n > 3 || v > 255 || (k < 3 ? *s++ != '.' : *s != 0))
			return 0;
	}
	return 1;
}

static void decimal(char *s, uint n)
{
	char v[12];
	int k = 0;
	do {
		v[k++] = '0' + n % 10;
		n /= 10;
	} while (n);
	while (k)
		*s++ = v[--k];
	*s = 0;
}

static int u16(const uchar *p)
{
	return p[0] * 256 + p[1];
}

static int dname(const uchar *b, int size, int *off, char *out)
{
	int p = *off, used = 0, jump = 0;
	for (int k = 0; k < 128; k++) {
		if (p >= size)
			return -1;
		uint l = b[p++];
		if ((l & 192) == 192) {
			if (p >= size)
				return -1;
			if (!jump)
				*off = p + 1;
			jump = 1;
			p = ((l & 63) << 8) + b[p];
			continue;
		}
		if (l > 63 || p + (int) l > size || used + (int) l + 1 >= 255)
			return -1;
		if (!l) {
			if (!jump)
				*off = p;
			out[used] = 0;
			return 0;
		}
		if (used)
			out[used++] = '.';
		while (l--) {
			int c = b[p++];
			if (c < 33 || c > 126 || c == '.')
				return -1;
			out[used++] = (c >= 'A' && c <= 'Z') ? c + 32 : c;
		}
	}
	return -1;
}

static void address_text(char *result,const uchar *ip)
{
	result[0]=0;
	for(int i=0;i<4;i++){
		char part[4];decimal(part,ip[i]);
		if(i)add(result,16,".");
		add(result,16,part);
	}
}

static int resolve(const char *name, const char *server, char *result)
{
	if (ipstr(name)) {
		result[0] = 0;
		return add(result, 16, name);
	}
	char ip[32];
	const char *port = "53";
	if (!server) {
		uchar answer[4];
		uint args[5]={2,0,0,0,0};
		int fd=S(SOCKETCALL,NS_SOCKET,2,args);
		if(fd<0)return -1;
		args[0]=(uint)name;args[1]=(uint)answer;
		int r=S(SOCKETCALL,NS_RESOLVE,fd,args);close(fd);
		if(r<0)return -1;
		address_text(result,answer);return 0;
	}
	{
		ip[0] = 0;
		if (add(ip, 32, server))
			return -1;
		for (char *s = ip; *s; s++)
			if (*s == '!') {
				*s = 0;
				port = s + 1;
				break;
			}
	}
	if (!ipstr(ip) || eq(ip, "0.0.0.0"))
		return -1;
	uchar q[512] = { 0 };
	uint lo, hi;
	asm volatile ("rdtsc":"=a" (lo), "=d"(hi));
	uint xid = (lo ^ hi ^ (uint) S(GETPID, 0, 0, 0) * 4177) & 65535;
	q[0] = xid >> 8;
	q[1] = xid;
	q[2] = 1;
	q[5] = 1;
	int p = 12;
	const char *s = name;
	if (!*s || len(s) > 253)
		return -1;
	while (*s) {
		int start = p++;
		while (*s && *s != '.') {
			if (p - start > 63)
				return -1;
			q[p++] = *s++;
		}
		if (p == start + 1)
			return -1;
		q[start] = p - start - 1;
		if (*s)
			s++;
	}
	q[p++] = 0;
	q[p++] = 0;
	q[p++] = 1;
	q[p++] = 0;
	q[p++] = 1;
	char expected[256], answer[256];
	int off = 12;
	if (dname(q, p, &off, expected) < 0)
		return -1;
	struct chan c;
	if (dial(&c, "udp", ip, port) < 0)
		return -1;
	int n = write(c.fd, q, p) == p ? read(c.fd, q, sizeof(q)) : -1;
	done(&c);
	if (n < 12 || u16(q) != (int) xid || (q[2] & 0xfa) != 0x80 || (q[3] & 15)
	    || u16(q + 4) != 1)
		return -1;
	int records = u16(q + 6);
	off = 12;
	if (dname(q, n, &off, answer) || !eq(answer, expected) || off + 4 > n || u16(q + off) != 1
	    || u16(q + off + 2) != 1)
		return -1;
	off += 4;
	for (int i = 0; i < records; i++) {
		if (dname(q, n, &off, answer) || off + 10 > n)
			return -1;
		int type = u16(q + off), cl = u16(q + off + 2), bytes = u16(q + off + 8);
		off += 10;
		if (off + bytes > n)
			return -1;
		if (cl == 1 && eq(answer, expected)) {
			if (type == 1 && bytes == 4) {
				address_text(result,q+off);
				return 0;
			}
			if (type == 5) {
				int v = off;
				if (dname(q, n, &v, expected) || v != off + bytes)
					return -1;
			}
		}
		off += bytes;
	}
	return -1;
}

#define CMD(x) static int __attribute__((unused)) u_##x(int ac,char**av)
static int failure(const char*s,int rc){put(2,s);put(2,"\n");return rc;}
static int address(char*ip,char**mask){if(get("/net/ip",ip,64)<0)return -1;char*p=ip;while(*p&&*p!=' ')p++;if(!*p)return -1;*p++=0;*mask=p;return 0;}
static int device(const char*name,char*type){char dir[64],p[96];for(const char*s=name;*s;s++)if(*s=='/')return -1;return join(dir,64,"/net",name)||join(p,96,dir,"type")?-1:get(p,type,24);}
static int listif(int wireless){int f=open("/net",RD),count=0;struct dirent d;while(f>=0&&readdir(f,&d)>0){char t[24];if(device(d.name,t)<0||(wireless&&!eq(t,"wireless")))continue;put(1,d.name);put(1," ");put(1,t);put(1,"\n");count++;}if(f>=0)close(f);return count;}
CMD(ifconfig){
 if(ac==2&&eq(av[1],"-l")){listif(0);return 0;}
 const char*name="ether0";if(ac==2||ac==4){name=av[1];char t[24];if(device(name,t)<0)return failure("ifconfig: unknown interface",1);av++;ac--;}
 char dir[64],path[80],ip[64],mac[32],state[64];if(join(dir,64,"/net",name))return 1;
 if(ac==1){join(path,80,dir,"addr");if(get(path,mac,32)<0)goto unavailable;
 join(path,80,dir,"ip");if(get(path,ip,64)<0)goto unavailable;char*mask=ip;while(*mask&&*mask!=' ')mask++;if(!*mask)goto unavailable;*mask++=0;
 join(path,80,dir,"status");if(get(path,state,64)<0)goto unavailable;
 put(1,name);put(1,"\n  ether ");put(1,mac);put(1,"\n  inet ");put(1,ip);put(1," netmask ");put(1,mask);put(1,"\n  ");put(1,state);put(1,"\n");return 0;}
 if(ac!=3)return failure("usage: ifconfig [interface] [address mask | dns resolver]",2);
 if(eq(av[1],"dns")){join(path,80,dir,"dns");if(set(path,av[2]))goto unavailable;return 0;}
 char config[64]="";join(path,80,dir,"ip");if(add(config,64,av[1])||add(config,64," ")||add(config,64,av[2])||set(path,config))goto unavailable;return 0;
unavailable:return failure("ifconfig: invalid configuration or interface unavailable",1);
}
CMD(route){
 if(ac==2&&eq(av[1],"-n")){char ip[64],*mask,gw[32];if(address(ip,&mask)||get("/net/route",gw,32)<0)return failure("route: interface unavailable",1);
 put(1,"Destination Gateway Netmask Interface\n");if(!eq(gw,"0.0.0.0")){put(1,"0.0.0.0 ");put(1,gw);put(1," 0.0.0.0 ether0\n");}
 if(!eq(ip,"0.0.0.0")){char*q=ip,*m=mask;for(int i=0;i<4;i++){uint a=0,b=0;while(*q>='0'&&*q<='9')a=a*10+*q++-'0';while(*m>='0'&&*m<='9')b=b*10+*m++-'0';number(1,a&b);if(i<3){put(1,".");q++;m++;}}put(1," 0.0.0.0 ");put(1,mask);put(1," ether0\n");}return 0;}
 if(ac==1)return show("/net/route")?failure("route: interface unavailable",1):0;if(ac!=2||!ipstr(av[1]))return failure("usage: route [-n | gateway]",2);return set("/net/route",av[1])?failure("route: cannot set gateway",1):0;
}
CMD(netstat)
{
	(void) ac;
	(void) av;
	return show("/kern/network");
}

CMD(dhclient){
 int release=ac>1&&eq(av[1],"-r");int index=1+release;
 if(ac>index+1)return failure("usage: dhclient [-r] [interface]",2);
 const char*name=ac>index?av[index]:"ether0";char type[24],dir[64],path[80],state[80];
 if(device(name,type)<0||join(dir,64,"/net",name)||join(path,80,dir,"ip")||join(state,80,dir,"status"))return failure("dhclient: unknown interface",1);
 if(set(path,release?"release":"dhcp"))return failure("dhclient: configuration failed",1);
 if(release)return 0;
 for(int i=0;i<120;i++){char status[64],ip[64];if(get(state,status,64)>0&&eq(status,"link up\nlease bound")&&get(path,ip,64)>0){put(1,ip);put(1,"\n");return 0;}S(SLEEP,10,0,0);}return failure("dhclient: lease timeout",1);
}
CMD(host)
{
	char ip[16];
	if (ac < 2 || ac > 3 || resolve(av[1], ac == 3 ? av[2] : 0, ip) < 0)
		return 1;
	put(1, ip);
	put(1, "\n");
	return 0;
}

CMD(ping){
 int count=1;if(ac==4&&eq(av[1],"-c"))count=integer(av[2]);else if(ac!=2)count=0;
 if(count<1||count>65535)return failure("usage: ping [-c 1..65535] host",2);
 struct stat st;if(stat("/net/icmp/clone",&st)<0)return failure("ping: no supported network interface",1);
 char ip[16];if(resolve(av[ac-1],0,ip))return failure("ping: cannot resolve host",1);
 struct chan c;if(dial(&c,"icmp",ip,"1"))return failure("ping: cannot open ICMP connection",1);
 uchar payload[56]={0},reply[64];int sent=0,received=0;
 for(int i=0;i<count;i++){if(i)S(SLEEP,100,0,0);if(write(c.fd,payload,sizeof(payload))!=sizeof(payload)){failure("ping: send failed",1);break;}sent++;int n=read(c.fd,reply,sizeof(reply));
 if(n<8){failure("ping: no echo reply",1);continue;}received++;number(1,n);put(1," bytes from ");put(1,ip);put(1," icmp_seq=");number(1,u16(reply+6));
 char state[80];if(get(c.status,state,80)>0){char*p=state;while(*p){char*line=p;while(*p&&*p!='\n')p++;if(*p)*p++=0;if(line[0]=='t'&&len(line)>4){put(1," ttl=");put(1,line+4);}else if(line[0]=='r'&&len(line)>10){int t=integer(line+10);put(1,t?" time=":" time<");number(1,t?t*10:10);put(1," ms");}}}put(1,"\n");}
 done(&c);number(1,sent);put(1," packets transmitted, ");number(1,received);put(1," received");if(sent){put(1,", ");number(1,100*(sent-received)/sent);put(1,"% packet loss");}put(1,"\n");return !received;
}
CMD(nc)
{
	char ip[16];
	if (ac != 3 || resolve(av[1], 0, ip))
		return 2;
	struct chan c;
	if (dial(&c, "tcp", ip, av[2]))
		return 1;
	int r = stream(0, c.fd) || put(c.ctl, "shutdown") < 0 || stream(c.fd, 1);
	done(&c);
	return r;
}

static int prefix(const char*s,const char*t){while(*t){int a=*s++,b=*t++;if(a>='A'&&a<='Z')a+=32;if(a!=b)return 0;}return 1;}
struct httpin {int fd,n,pos;char data[1024];};
static int httpbyte(struct httpin *in,char *c){
 if(in->pos==in->n){in->n=read(in->fd,in->data,sizeof(in->data));in->pos=0;if(in->n<=0)return -1;}
 *c=in->data[in->pos++];return 0;
}
static int httpline(struct httpin *in,char *s,int cap){
 int n=0;char c,prev=0;
 while(n<cap-1){
  if(httpbyte(in,&c)<0)return -1;
  s[n++]=c;
  if(c=='\n'&&prev=='\r'){s[n-2]=0;return n-2;}
  prev=c;
 }
 return -1;
}
static int httpwrite(int fd,const char *p,int n){
 while(n){int k=write(fd,p,n);if(k<=0)return -1;p+=k;n-=k;}
 return 0;
}
static int httpnumber(const char *p,int *value){
 int n=0;if(!*p)return -1;
 while(*p){if(*p<'0'||*p>'9'||n>(2147483647-(*p-'0'))/10)return -1;n=n*10+*p++-'0';}
 *value=n;return 0;
}
static int httpreadline(struct httpin *in,char *line,int cap){
 int n=httpline(in,line,cap);
 if(n<0)return -1;
 return n;
}
static int httpread(struct httpin *in,char *dst,int want){
 int copied=0;
 while(copied<want){
  if(in->pos==in->n){in->n=read(in->fd,in->data,sizeof(in->data));in->pos=0;if(in->n<=0)return in->n<0?-1:copied;}
  int n=in->n-in->pos;if(n>want-copied)n=want-copied;
  ncopy(dst+copied,in->data+in->pos,n);in->pos+=n;copied+=n;
 }
 return copied;
}
static int httpbody(struct httpin *in,int out,int length,int chunked){
 char buf[1024],line[64];
 if(chunked){
  for(;;){
   if(httpreadline(in,line,sizeof(line))<0)return -1;
   int size=0,digits=0;
   for(char *p=line;*p&&*p!=';';p++){
    int d=*p>='0'&&*p<='9'?*p-'0':*p>='a'&&*p<='f'?*p-'a'+10:*p>='A'&&*p<='F'?*p-'A'+10:-1;
    if(d<0||size>(2147483647-d)/16)return -1;size=size*16+d;digits++;
   }
   if(!digits)return -1;
   if(!size){
    do {int n=httpreadline(in,line,sizeof(line));if(n<0)return -1;} while(line[0]);
    return 0;
   }
   int left=size;
   while(left){int want=left<(int)sizeof(buf)?left:(int)sizeof(buf);int n=httpread(in,buf,want);if(n<=0)return -1;
    if(httpwrite(out,buf,n)<0)return -1;left-=n;}
   char cr,lf;if(httpbyte(in,&cr)<0||httpbyte(in,&lf)<0||cr!='\r'||lf!='\n')return -1;
  }
 }
 while(length!=0){
  int want=length<0?(int)sizeof(buf):length<(int)sizeof(buf)?length:(int)sizeof(buf);
  int n=httpread(in,buf,want);if(n<=0)return length<0&&n==0?0:-1;
  if(httpwrite(out,buf,n)<0)return -1;
  if(length>0)length-=n;
 }
 return 0;
}
static int response(int fd,int include,int anystatus,int out,char *location,int locsize){
 static char header[16384],line[2100];struct httpin in={.fd=fd};char version[16];int h=0,status=0,length=-1,chunked=0;
 while(h<4||header[h-4]!='\r'||header[h-3]!='\n'||header[h-2]!='\r'||header[h-1]!='\n'){
  if(h==(int)sizeof(header)-1||httpbyte(&in,header+h)<0)return -1;h++;
 }
 header[h]=0;
 int vlen=0;while(header[vlen]&&header[vlen]!=' '&&vlen<15){version[vlen]=header[vlen];vlen++;}
 version[vlen]=0;
 if((!eq(version,"HTTP/1.0")&&!eq(version,"HTTP/1.1"))||header[vlen]!=' ')return -1;
 char *code=header+vlen+1;
 if(code[0]<'0'||code[0]>'9'||code[1]<'0'||code[1]>'9'||code[2]<'0'||code[2]>'9'||(code[3]!=' '&&code[3]!='\r'))return -1;
 status=(code[0]-'0')*100+(code[1]-'0')*10+code[2]-'0';
 char *p=nfind(header,"\r\n");if(!p)return -1;p+=2;
 while(*p&&*p!='\r'){
  char *end=nfind(p,"\r\n");if(!end)return -1;
  int n=end-p;if(n>=(int)sizeof(line)){p=end+2;continue;}
  ncopy(line,p,n);line[n]=0;
  if(prefix(line,"content-length:")){
   char *v=line+15;while(*v==' '||*v=='\t')v++;int x;
   if(httpnumber(v,&x)<0||(length>=0&&length!=x))return -1;length=x;
  }else if(prefix(line,"transfer-encoding:")){
   char *v=line+18;while(*v==' '||*v=='\t')v++;
   if(!prefix(v,"chunked")||v[7])return -1;chunked=1;
  }else if(prefix(line,"location:")){
   char *v=line+9;while(*v==' '||*v=='\t')v++;int n=len(v);
   while(n&&(v[n-1]==' '||v[n-1]=='\t'))v[--n]=0;
   if(n>=locsize)return -1;ncopy(location,v,n+1);
  }
  p=end+2;
 }
 if(chunked&&length>=0)return -1;
 if(!anystatus&&(status==301||status==302||status==303||status==307||status==308))return *location?1:-1;
 if(!anystatus&&(status<200||status>=300))return -status;
 if(include&&httpwrite(out,header,h)<0)return -1;
 if(status==204||status==304)return 0;
 return httpbody(&in,out,length,chunked);
}
static int urlcopy(char *dst,int cap,const char *src){int n=len(src);if(n<=0||n>=cap)return -1;ncopy(dst,src,n+1);return 0;}
#include "httpurl.h"
static int httpsrun(char *url,char *temp,char *file,int include,int anystatus,int limit)
{
 int channel[2];
 if(S(PIPE,channel,0,0)<0)return -1;
 int out=file?open(temp,WR|CREATE|EXCL):1;
 if(out<0){close(channel[0]);close(channel[1]);return -1;}
 char count[2]={(char)('0'+limit),0};
 int pid=fork();
 if(!pid){
  close(channel[1]);
  if(channel[0]!=0){if(dup(channel[0],0)<0)exit(126);close(channel[0]);}
  if(file&&out!=1){if(dup(out,1)<0)exit(126);close(out);}
  char *args[7]={"/bin/httpsget","-R",count};int n=3;
  if(include)args[n++]="-i";
  if(anystatus)args[n++]="-n";
  args[n]="-";exec(args[0],args,env);exit(127);
 }
 close(channel[0]);
 if(file)close(out);
 int failed=pid<0||put(channel[1],url)<0;
 close(channel[1]);
 int status;
 if(pid>=0&&(wait(pid,&status)<0||status))failed=1;
 if(file){
  if(!failed&&S(RENAME,temp,file,0)<0)failed=1;
  if(failed)S(UNLINK,temp,0,0);
 }
 return failed?-1:0;
}
CMD(httpget)
{
 int headers=0,anystatus=0,i=1;char *file=0;
 while(i<ac-1){if(eq(av[i],"-i"))headers=1;else if(eq(av[i],"-n"))anystatus=1;else if(eq(av[i],"-o")&&i+2<ac)file=av[++i];else return failure("usage: httpget [-i] [-n] [-o file] URL",2);i++;}
 if(i!=ac-1)return failure("usage: httpget [-i] [-n] [-o file] URL",2);
 static char url[2048],path[2048],location[2048],next[2048];
 char host[192],port[8],ip[16],temp[256];
 if(urlcopy(url,sizeof(url),av[i])<0)return failure("httpget: URL too long",2);
 for(char*p=url;*p;p++)if((uchar)*p<33||(uchar)*p>126||*p=='#')return failure("httpget: invalid URL character",2);
 if(file){int n=len(file);if(n>220)return failure("httpget: output path too long",2);
  temp[0]=0;if(add(temp,sizeof(temp),file)||add(temp,sizeof(temp),".httpget.") )return failure("httpget: output path too long",2);
  char pid[16];decimal(pid,S(GETPID,0,0,0));if(add(temp,sizeof(temp),pid))return failure("httpget: output path too long",2);
 }
 for(int redirects=0;redirects<=5;redirects++){
  if(prefix(url,"https://")){int r=httpsrun(url,temp,file,headers,anystatus,5-redirects);return r?failure("httpget: HTTPS request failed",1):0;}
  if(!prefix(url,"http://"))return failure("httpget: unsupported URL scheme",2);
  char *s=url+7;host[0]=0;
  while(*s&&*s!='/'&&*s!='?'&&*s!='#'){
   int hn=len(host);if(*s<33||*s>=127||hn>=(int)sizeof(host)-1)return failure("httpget: invalid URL authority",2);
   host[hn]=*s;host[hn+1]=0;s++;
  }
  if(!host[0])return failure("httpget: empty host",2);
  char *colon=0;for(char *p=host;*p;p++)if(*p==':')colon=p;
  ncopystr(port,"80");
  if(colon){*colon++=0;if(httpnumber(colon,&i)<0||i==0||i>65535)return failure("httpget: invalid port",2);decimal(port,i);}
  s=url+7;while(*s&&*s!='/'&&*s!='?'&&*s!='#')s++;
  if(*s=='#')return failure("httpget: invalid fragment",2);
  if(*s=='?'){if(join(path,sizeof(path),"/",s))return failure("httpget: URL too long",2);}
  else if(*s){if(urlcopy(path,sizeof(path),s)<0)return failure("httpget: URL too long",2);}
  else ncopystr(path,"/");
  location[0]=0;
  if(resolve(host,0,ip)){put(2,"httpget: DNS lookup failed: ");put(2,host);put(2,"\n");return 1;}
  struct chan c;if(dial(&c,"tcp",ip,port))return failure("httpget: connection failed",1);
  int sent=put(c.fd,"GET ")||put(c.fd,path)||put(c.fd," HTTP/1.0\r\nHost: ")||put(c.fd,host);
  if(!sent&&!eq(port,"80"))sent=put(c.fd,":")||put(c.fd,port);
  if(!sent)sent=put(c.fd,"\r\nUser-Agent: httpget/0.1\r\nConnection: close\r\n\r\n");
  int out=1;
  if(file){out=open(temp,WR|CREATE|EXCL);if(out<0){done(&c);return failure("httpget: cannot create temporary file",1);}}
  int r=sent?-1:response(c.fd,headers,anystatus,out,location,sizeof(location));
  done(&c);if(file)close(out);
  if(r==1){
   if(file)S(UNLINK,temp,0,0);
   if(redirects==5)return failure("httpget: redirect limit exceeded",1);
   if(httpredirect(next,sizeof(next),url,location)<0)return failure("httpget: invalid redirect location",1);
   ncopystr(url,next);continue;
  }
  if(r<0){if(file)S(UNLINK,temp,0,0);if(r<=-400){put(2,"httpget: HTTP status ");number(2,-r);put(2,"\n");return 1;}return failure("httpget: invalid or interrupted response",1);}
  if(file&&S(RENAME,temp,file,0)<0){S(UNLINK,temp,0,0);return failure("httpget: cannot install output file",1);}
  return 0;
 }
 return failure("httpget: redirect limit exceeded",1);
}

int main(int ac, char **av)
{
	return PROGRAM(ac, av);
}
