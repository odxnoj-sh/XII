#include "u.h"
#include "httpurl.h"
#include "account.h"
#include "page.h"
#include <signal.h>

#define BODYMAX (16*1024*1024)
#define CACHE 512
#define HISTORY 64
#define COOKIES 1000
#define YEAR (400*86400)
#define FIRSTVIEW 8192
#define BIGREST 65536
#define BOARDS "https://a.4cdn.org/boards.json"
#define JOBS 24
#define HELPERS 6
#define QUEUE 6
#define MAKERS 4
#define OWN "stray://"
#define POUNCE "pounce://"
#define CATNIP "/usr/local/bin/catnip"
#define CACHEBYTES (48*1024*1024)
enum { PAGE_LOAD, SHEET_LOAD, PICTURE_LOAD };

struct visit { char *url,*head,*body; int size,post,top; };
struct cookie { char *name,*value,*host,*path; int expires; uchar exact,secure,strict; };
struct helper { int pid,to,fd,left,size,got,queued,pounce; char host[256]; };
struct job { int active,turn,kind,index,redirects,n,cap,next,post,cross,own,again; struct helper *by; char url[URLMAX],*buf; };
struct maker { int pid,fd,index,w,h; };

static struct cookie *cookies;
static struct entry cache[CACHE],draft;
static struct visit visits[HISTORY];
static struct text data;
static struct maker makers[MAKERS];
static char *drafted;
static int cookiecount,cookiecap,drafthead;
static int visitcount,visit=-1,clock;
static int top,editing,caret,marked,quit,told;
static char address[URLMAX],status[256];
static struct job jobs[JOBS],*job=jobs;
static struct helper helpers[HELPERS];static int turns;
static int refreshes,landed,dumping,dirty=1,stale,slid,typed,posts;
static uint drawn[500],pictured;
static uint stalesince;
static int nocookies,menu,menux,menuy,hover;
static const struct {const char *key,*title,*values[2];int *on;} switches[]={
	{"theme","Colours",{"light","dark"},&dark},
	{"colours","Page colours",{"on","off"},&plaincolours},
	{"underline","Underline links",{"some","all"},&underlined},
	{"pictures","Pictures",{"on","off"},&textonly},
	{"cookies","Cookies",{"on","off"},&nocookies}
};

static void moveto(int row,int col){emits("\033[");emitn(row+1);emits(";");emitn(col+1);emits("H");}
static int view(void){return height>3?height-2:1;}
static void scroll(int to){top=clamp(to,0,linecount>view()?linecount-view():0);}
static void temporary(char *d,const char *kind,int i){
	int n=10;
	copybytes(d,"/tmp/stray",n);n+=fmtint(d+n,S(GETPID,0,0,0));
	copybytes(d+n,kind,1);n++;d[n+fmtint(d+n,i)]=0;
}
static void picturefile(char *d,int i){temporary(d,"p",i);}
static struct entry *cached(const char *url,int post){
	for(int i=0;i<CACHE;i++)if(cache[i].url&&!cache[i].cut&&cache[i].post==post&&eq(cache[i].url,url)){cache[i].age=++clock;return cache+i;}
	return 0;
}
static void drop(struct entry *e){free(e->url);free(e->body);*e=(struct entry){0};}
static struct entry *store(const char *url,char *body,int n,const char *type,int code,int post){
	struct entry *slot=cached(url,post);
	if(slot&&slot!=page)drop(slot);
	else if(slot)slot->cut=1;
	for(;;){
		struct entry *old=0;int bytes=n;
		slot=0;
		for(int i=0;i<CACHE;i++){
			if(!cache[i].url){slot=cache+i;continue;}
			bytes+=cache[i].n;
			if(cache+i!=page&&(!old||cache[i].age<old->age))old=cache+i;
		}
		if((slot&&bytes<=CACHEBYTES)||!old)break;
		drop(old);
	}
	char *name=slot?duplicate(url):0;
	if(!name){free(body);return 0;}
	*slot=(struct entry){.url=name,.body=body,.n=n,.status=code,.age=++clock,.post=post};
	copystr(slot->type,sizeof(slot->type),type);
	return slot;
}
static void takesheet(struct sheet *t,struct entry *e){
	t->ready=-1;
	if(!e||e->status!=200||!(t->text=malloc(e->n+1)))return;
	copybytes(t->text,e->body,e->n);t->n=e->n;t->ready=1;
}
static int salvage(struct entry *e);
static int explain(struct entry *e);
static void layout(int preserve){
	if(!page)return;
	build(page,preserve);
	if(salvage(page))build(page,preserve);
	if(page!=&draft){free(drafted);drafted=0;}
	for(int i=0;i<sheetcount;i++){
		struct sheet *t=sheets+i;struct entry *e=t->url&&t->used&&!t->asked?cached(t->url,0):0;
		if(e){t->asked=1;takesheet(t,e);}
	}
	arrange();
	if(!runcount&&explain(page)){build(page,preserve);arrange();}
	if(focus>=itemcount||(editing==1&&items[focus].kind!=K_TEXT)){focus=-1;if(editing==1)editing=0;}
	dirty=1;stale=0;
	if(full)copystr(status,sizeof(status),"page truncated: out of memory");
}

static void stopmakers(void){
	for(int i=0;i<MAKERS;i++)if(makers[i].pid){
		char source[48];int rc;
		S(KILL,makers[i].pid,15,0);wait(makers[i].pid,&rc);close(makers[i].fd);makers[i].pid=0;
		temporary(source,"s",i);S(UNLINK,source,0,0);
	}
}
static void leave(void){
	char path[48];
	stopmakers();
	for(int i=0;i<sheetcount;i++)forgetsheet(sheets+i);
	for(int i=0;i<picturecount;i++){if(pictures[i].madew){picturefile(path,i);S(UNLINK,path,0,0);}free(pictures[i].url);}
	sheetcount=picturecount=stale=pictured=nodecount=0;focus=-1;if(editing==1)editing=0;
}
static void escape(char *d,int cap,const char *s){
	for(;*s;s++)if(append(d,cap,*s=='<'?"&lt;":*s=='&'?"&amp;":*s=='"'?"&quot;":(char[]){*s,0})<0)return;
}
static void message(const char *heading,const char *detail){
	int cap=8192;char *body=malloc(cap),url[URLMAX];
	if(!body)return;
	copystr(body,cap,"<title>");append(body,cap,heading);append(body,cap,"</title><h1>");append(body,cap,heading);append(body,cap,"</h1><p>");
	escape(body,cap,detail);append(body,cap,"<p>");escape(body,cap,job->url);
	copystr(url,sizeof(url)-8,job->url);append(url,sizeof(url),"#error");
	leave();
	struct entry *e=store(url,body,len(body),"text/html",0,0);
	if(e){page=e;top=0;layout(0);}
}

static int origin(const char *url){
	int n=0;
	for(int bars=0;url[n]&&(bars+=url[n]=='/')<3;)n++;
	return n;
}
static void release(struct job *j){free(j->buf);j->buf=0;j->cap=j->n=j->active=0;dirty=1;}
static void stop(struct helper *h){
	int rc;
	if(h->pid<=0)return;
	close(h->to);close(h->fd);S(KILL,h->pid,15,0);wait(h->pid,&rc);
	h->pid=h->queued=0;
}
static int start(struct helper *h,int pounce){
	int down[2],up[2];
	if(S(PIPE,down,0,0)<0)return -1;
	if(S(PIPE,up,0,0)<0){close(down[0]);close(down[1]);return -1;}
	int pid=vfork();
	if(!pid){
		int null=open("/dev/null",WR);
		if(dup(down[0],0)<0||dup(up[1],1)<0||dup(null,2)<0)exit(126);
		closerest();
		char *args[]={pounce?"/usr/local/bin/pounce":"/bin/httpsget","-k",0};
		exec(args[0],args,env);exit(127);
	}
	close(down[0]);close(up[1]);
	if(pid<0){close(down[1]);close(up[0]);return -1;}
	*h=(struct helper){.pid=pid,.to=down[1],.fd=up[0],.pounce=pounce};return 0;
}
static struct job *vacant(void){for(int i=0;i<JOBS;i++)if(!jobs[i].active)return jobs+i;return 0;}
static struct helper *hire(const char *url,int post,int must){
	struct helper *best=0;int most=0,pounce=starts(url,POUNCE);
	for(struct helper *h=helpers;h<helpers+HELPERS;h++){
		int fits=h->pid>0&&h->pounce==pounce,same=fits&&(pounce||(h->host[0]&&equal(url,origin(url),h->host))),q=h->queued;
		int score=!q?h->pid<=0?10:same?40:fits?20:5:same&&!post&&q<QUEUE?q<2?30-q:9-q:fits&&must&&q<QUEUE?1:0;
		if(score>most){most=score;best=h;}
	}
	return best;
}
static struct job *oldest(struct helper *h){
	struct job *first=0;
	for(int i=0;i<JOBS;i++)if(jobs[i].active&&jobs[i].by==h&&(!first||jobs[i].turn-first->turn<0))first=jobs+i;
	return first;
}
static int loading(int kind){int n=0;for(int i=0;i<JOBS;i++)n+=jobs[i].active&&(kind<0||jobs[i].kind==kind);return n;}
static struct entry *accept(struct job *j,int head,const char *type,int code){
	int n=j->n-head;
	copybytes(j->buf,j->buf+head,n);
	char *body=realloc(j->buf,n+1);
	if(!body)body=j->buf;
	j->buf=0;j->cap=0;
	return store(j->kind==PAGE_LOAD?j->url:j->kind==SHEET_LOAD?sheets[j->index].url:pictures[j->index].url,body,n,type,code,j->post);
}
static void settle(struct job *j){
	if(page!=&draft||j->kind!=PAGE_LOAD)return;
	page=accept(j,drafthead,draft.type,200);
	if(page)page->cut=1;
}
static void cancel(void){
	for(int i=0;i<JOBS;i++)if(jobs[i].active){settle(jobs+i);stop(jobs[i].by);release(jobs+i);}
}
static void relayout(void){if(!stale){stale=1;stalesince=S(MONOTICKS,0,0,0);}}
static int be16(const uchar *p){return p[0]<<8|p[1];}
static void vectorsize(const char *s,int n,int *w,int *h){
	int at=find(s,least(n,4096),"<svg"),end=at;float box[4]={0};
	if(at<0)return;
	while(end<n&&s[end]!='>')end++;
	for(int i=at;i<end;i++){
		if(!blankchar(s[i]))continue;
		int *to=begins(s+i+1,end-i-1,"width=")?w:begins(s+i+1,end-i-1,"height=")?h:0,view=begins(s+i+1,end-i-1,"viewbox=");
		if(!to&&!view)continue;
		while(s[i]!='=')i++;
		const char *p=s+i+2;
		if(to){int v=length(p,end-(p-s));if(v!=AUTO&&!share(v))*to=(short)v;}
		else for(int k=0;k<4;k++){while(p<s+end&&(blankchar(*p)||*p==','))p++;box[k]=decimal(&p,s+end);}
	}
	if(box[2]>0&&box[3]>0){
		if(!*w&&!*h){*w=box[2];*h=box[3];}
		else if(!*w)*w=*h*box[2]/box[3];
		else if(!*h)*h=*w*box[3]/box[2];
	}
	if(!*w||!*h)*w=*h=0;
}
static int dimensions(const char *body,int n,int *w,int *h){
	const uchar *p=(const uchar *)body;
	*w=*h=0;
	if(n>24&&p[0]==0x89&&p[1]=='P'){*w=be16(p+18);*h=be16(p+22);if(p[16]|p[17]|p[20]|p[21])*w=0;}
	else if(n>10&&p[0]=='G'&&p[1]=='I'&&p[2]=='F'){*w=p[6]|p[7]<<8;*h=p[8]|p[9]<<8;}
	else if(n>4&&p[0]==0xff&&p[1]==0xd8)for(int i=2;i+9<n;){
		if(p[i]!=0xff){i++;continue;}
		int m=p[i+1];
		if(m>=0xc0&&m<=0xcf&&m!=0xc4&&m!=0xc8&&m!=0xcc){*h=be16(p+i+5);*w=be16(p+i+7);break;}
		i+=m==0xff?1:m==0||m==1||(m>=0xd0&&m<=0xd8)?2:2+be16(p+i+2);
	}
	else if(n>30&&starts(body,"RIFF")&&starts(body+8,"WEBPVP8")){
		if(p[15]==' '){*w=(p[26]|p[27]<<8)&16383;*h=(p[28]|p[29]<<8)&16383;}
		else if(p[15]=='L'){uint v=p[21]|p[22]<<8|p[23]<<16|(uint)p[24]<<24;*w=(v&16383)+1;*h=(v>>14&16383)+1;}
		else{*w=(p[24]|p[25]<<8|p[26]<<16)+1;*h=(p[27]|p[28]<<8|p[29]<<16)+1;}
	}else vectorsize(body,n,w,h);
	return *w>0&&*h>0&&*w<16384&&*h<16384?0:-1;
}
static void broke(struct picture *p){p->ready=-1;relayout();}
static void hexcolour(char *d,int tone){
	int rgb=tone==FACE?0xe4e4e4:tone>=16&&tone<232?(tone-16)/36*0x330000|(tone-16)/6%6*0x3300|(tone-16)%6*0x33:dark?0:0xffffff;
	for(int i=0;i<6;i++)d[i]="0123456789abcdef"[rgb>>(20-4*i)&15];
	d[6]=0;
}
static void make(int index,struct maker *m){
	struct picture *p=pictures+index;struct entry *e=cached(p->url,0);
	char source[48],target[48],size[24],backdrop[8];int ends[2],f,n;
	if(!e){p->asked=p->w=0;return;}
	temporary(source,"s",m-makers);picturefile(target,index);
	f=open(source,WR|CREATE|TRUNC);
	int bad=f<0||send(f,e->body,e->n);
	if(f>=0)close(f);
	if(bad||S(PIPE,ends,0,0)<0){broke(p);return;}
	hexcolour(backdrop,p->paper);
	n=fmtint(size,p->wide);size[n++]='x';size[n+fmtint(size+n,p->high)]=0;
	int pid=vfork();
	if(!pid){
		int null=open("/dev/null",WR);
		dup(ends[1],1);dup(null,2);closerest();
		char *args[]={"/bin/img2ppm","-t","-b",backdrop,"-s",size,source,target,0};
		exec(args[0],args,env);exit(127);
	}
	close(ends[1]);
	if(pid<0){close(ends[0]);S(UNLINK,source,0,0);broke(p);return;}
	*m=(struct maker){pid,ends[0],index,p->wide,p->high};
}
static int common(int index){
	static uchar part[8192];int many[256]={0},best=255,n,f;char path[48];
	picturefile(path,index);
	if((f=open(path,RD))<0)return CLEAR;
	for(int i=0;i<16&&(n=read(f,part,sizeof(part)))>0;i++)while(n--)many[part[n]]++;
	close(f);
	for(int i=0;i<216;i++)if(many[i]>many[best])best=i;
	return best==255?CLEAR:best/36*0x330000|best/6%6*0x3300|best%6*0x33;
}
static void made(struct maker *m){
	char source[48];int rc=1;struct picture *p=pictures+m->index;
	wait(m->pid,&rc);close(m->fd);temporary(source,"s",m-makers);S(UNLINK,source,0,0);
	m->pid=0;p->madew=m->w;p->madeh=m->h;p->ready=1;pictured=0;dirty=1;
	if(rc)broke(p);
	else if(p->whole){p->common=common(m->index);relayout();}
}
static int readable(const char *type){
	static const char *const kinds[]={"text/","application/xhtml","application/json","application/xml","application/javascript","application/rss","application/atom","application/rdf",0};
	for(int i=0;kinds[i];i++)if(begins(type,len(type),kinds[i]))return 1;
	return !type[0];
}
static int filmed(const char *type,const char *url){
	static const char *const ends[]={".mp4",".m4v",".webm",".mkv",".flv",".avi",".mov",".mpg",".mpeg",".wmv",".3gp",".ogv",".ogg",".opus",".mp3",".m4a",".flac",".wav"};
	int n=0;
	if(begins(type,len(type),"video/")||begins(type,len(type),"audio/")||begins(type,len(type),"application/ogg"))return 1;
	if(type[0]&&find(type,len(type),"octet-stream")<0)return 0;
	while(url[n]&&url[n]!='?'&&url[n]!='#')n++;
	for(uint i=0;i<COUNT(ends);i++)if(n>len(ends[i])&&begins(url+n-len(ends[i]),len(ends[i]),ends[i]))return 1;
	return 0;
}
static int installed(const char *path){struct stat st;return !stat(path,&st);}
static void navigate(const char *url,int push);
static void travel(int by);
static const char *homepage(void);
static void reflow(int rebuild);
static int unstyled(void){for(int i=0;i<sheetcount;i++)if(sheets[i].url&&sheets[i].used&&!sheets[i].asked)return i+1;return 0;}
static int unescape(struct text *t,const char *s,const char *end){
	for(;s<end&&*s!='"';s++){
		if(*s!='\\'){add(t,s,1);continue;}
		if(++s==end)break;
		if(*s=='u'&&end-s>4){
			char hex[12]="&#x",*d=hex+3;
			for(int i=1;i<5;i++)*d++=s[i];
			*d++=';';add(t,hex,d-hex);s+=4;
		}else add(t,*s=='n'?"\n":*s=='t'?" ":s,1);
	}
	return s<end;
}
static int member(struct text *t,const char *name,const char *s,const char *end){
	char key[32]="\"";
	append(key,sizeof(key),name);append(key,sizeof(key),"\":");
	int at=find(s,end-s,key);
	if(at<0)return 0;
	s+=at+len(key);
	while(s<end&&blankchar(*s))s++;
	if(s<end&&*s=='"')return unescape(t,s+1,end);
	while(s<end&&*s>='0'&&*s<='9')add(t,s++,1);
	return 1;
}
static const char *object(const char **at,const char *end){
	const char *s=*at;
	while(s<end&&*s!='{'&&*s!=']'&&*s!='}')s++;
	if(s==end||*s!='{')return 0;
	*at=closing(s+1,end);return s;
}
static void replace(struct entry *e,struct text *t){
	if(full||!t->s){free(t->s);return;}
	free(e->body);e->body=t->s;e->n=t->n;copystr(e->type,sizeof(e->type),"text/html; charset=utf-8");
}
static void boards(struct entry *e){
	const char *s=e->body,*end=s+e->n,*o;struct text t={0};
	if(!eq(e->url,BOARDS)||!e->n||*s!='{')return;
	adds(&t,"<title>4chan</title><h1>4chan</h1><p>Boards for work are marked with a star.<ul>");
	for(s++;(o=object(&s,end));s+=s<end){
		struct text name={0},work={0};
		if(member(&name,"board",o,s)){
			member(&work,"ws_board",o,s);
			adds(&t,"<li><a href=https://boards.4chan.org/");adds(&t,name.s);adds(&t,"/>/");adds(&t,name.s);adds(&t,"/ - ");
			member(&t,"title",o,s);adds(&t,work.s&&*work.s=='1'?"</a> *":"</a>");
		}
		free(name.s);free(work.s);
	}
	adds(&t,"</ul>");replace(e,&t);
}
static const char threads[]="var catalog = {\"threads\":{",site[]="https://boards.4chan.org/";
static int listed(struct entry *e){return starts(e->url,site)?find(e->body,e->n,threads):-1;}
static void catalog(struct entry *e){
	const char *s=e->body,*end=s+e->n,*board=e->url+sizeof(site)-1,*o;
	int at=listed(e),n=0;
	if(at<0)return;
	while(board[n]&&board[n]!='/')n++;
	struct text t={0};
	adds(&t,"<title>/");add(&t,board,n);adds(&t,"/ - Catalog - 4chan</title><h1>/");add(&t,board,n);
	adds(&t,"/ - Catalog</h1><p><a href=./>Index</a> <a href=archive>Archive</a>");
	for(s+=at+sizeof(threads)-1;(o=object(&s,end));s+=s<end){
		const char *id=o;int digits=0;
		while(id>e->body&&(*id<'0'||*id>'9'))id--;
		for(id++;id[-1]>='0'&&id[-1]<='9';id--)digits++;
		adds(&t,"<hr><p><a href=thread/");add(&t,id,digits);adds(&t,"><img alt=\"");
		if(!member(&t,"file",o,s))adds(&t,"no picture");
		adds(&t,"\" src=\"//i.4cdn.org/");add(&t,board,n);adds(&t,"/");member(&t,"imgurl",o,s);
		adds(&t,"s.jpg\"></a><br><a href=thread/");add(&t,id,digits);adds(&t,"><b>");
		int before=t.n;
		member(&t,"sub",o,s);
		if(t.n==before){adds(&t,"No.");add(&t,id,digits);}
		adds(&t,"</b></a><br>");member(&t,"teaser",o,s);
		adds(&t,"<br>");member(&t,"r",o,s);adds(&t," replies, ");member(&t,"i",o,s);adds(&t," pictures");
	}
	replace(e,&t);
}
static const char *past(const char *s,const char *end,const char *word){int at=find(s,end-s,word);return at<0?end:s+at+len(word);}
static void videos(struct entry *e){
	static const char youtube[]="https://www.youtube.com/";
	const char *s=e->body,*end=s+e->n,*o;struct text t={0};int shown=0;
	if(!starts(e->url,youtube)||(s=past(s,end,"var ytinitialdata = "))==end)return;
	const char *about=past(s,end,"\"playeroverlayvideodetailsrenderer\":{"),*id=past(e->url,e->url+len(e->url),"v="),*runs=past(about,end,"\"runs\":[");
	adds(&t,"<title>");
	if(about<end)member(&t,"simpletext",about,end);else adds(&t,"YouTube");
	adds(&t,"</title><form action=/results><input name=search_query size=40> <input type=submit value=Search></form>");
	if(about<end){
		int n=0;
		while(id[n]&&id[n]!='&')n++;
		adds(&t,"<h1>");member(&t,"simpletext",about,end);adds(&t,"</h1><p><a href=\"/embed/");add(&t,id,n);
		adds(&t,"\"><img width=480 height=270 src=\"https://i.ytimg.com/vi/");add(&t,id,n);
		adds(&t,"/mqdefault.jpg\"><br>[play]</a><p style=white-space:pre>");
		for(;(o=object(&runs,end));runs+=runs<end)member(&t,"text",o,runs);
		adds(&t,"<p style=white-space:pre-line>");member(&t,"content",past(s,end,"\"attributeddescription\":{"),end);adds(&t,"<hr>");
	}
	while(shown<60&&s<end){
		const char *a=past(s,end,"\"videorenderer\":{"),*b=past(s,end,"\"lockupviewmodel\":{");
		int lockup=b<a;struct text id={0};
		o=lockup?b:a;
		if(o==end)break;
		s=closing(o,end);
		if(member(&id,"videoid",o,s)&&id.s&&id.n<16){
			adds(&t,"<div style=clear:both><a href=\"/watch?v=");adds(&t,id.s);
			adds(&t,"\"><img align=left width=176 height=99 src=\"https://i.ytimg.com/vi/");adds(&t,id.s);adds(&t,"/mqdefault.jpg\"><b>");
			member(&t,lockup?"content":"text",past(o,s,"\"title\":"),s);adds(&t,"</b></a><br>");
			member(&t,lockup?"content":"text",past(o,s,lockup?"\"metadatarows\":":"\"longbylinetext\":"),s);adds(&t,"<br>");
			if(lockup)member(&t,"text",past(o,s,"\"thumbnailbadgeviewmodel\":"),s);
			else member(&t,"simpletext",past(o,s,"\"lengthtext\":"),s);
			adds(&t,"</div>");shown++;
		}
		free(id.s);
	}
	if(shown||about<end||!e->url[sizeof(youtube)-1])replace(e,&t);else free(t.s);
}
static const char *tagged(const char *s,const char *end,const char *name,int *n){
	char mark[32]="<";
	append(mark,sizeof(mark),name);
	for(int k=len(mark);(s=past(s,end,mark))<end;)if(*s=='>'||blankchar(*s)){
		while(s<end&&*s!='>')s++;
		if(s==end||s[-1]=='/')return 0;
		mark[0]='/';
		int stop=find(++s,end-s,mark);
		if(stop<1)return 0;
		*n=stop-1;
		if(begins(s,*n,"<![cdata[")){s+=9;*n=most(*n-12,0);}
		return k?s:0;
	}
	return 0;
}
static void plaintext(struct text *t,const char *s,int n){
	static const char *const marks[]={"&lt;","<","&gt;",">","&quot;","\"","&apos;","'","&#39;","'","&amp;","&"};
	for(int i=0;i<n;){
		uint k=0;
		while(k<COUNT(marks)&&!begins(s+i,n-i,marks[k]))k+=2;
		if(k<COUNT(marks)){adds(t,marks[k+1]);i+=len(marks[k]);}
		else add(t,s+i++,1);
	}
}
static void feedlink(struct text *t,const char *s,const char *end){
	int n;const char *l=tagged(s,end,"link",&n);
	if(!l||!n){
		for(l=s;(l=past(l,end,"<link"))<end;){
			const char *stop=past(l,end,">");
			if(find(l,stop-l,"rel=\"")>=0&&find(l,stop-l,"rel=\"alternate\"")<0)continue;
			l=past(l,stop,"href=\"");
			for(n=0;l+n<stop&&l[n]!='"';)n++;
			break;
		}
		if(l==end)return;
	}
	add(t,l,n);
}
static void newsfeed(struct entry *e){
	const char *s=e->body,*end=s+e->n;int n,first=least(e->n,1000);struct text t={0};
	while(first&&blankchar(*s)){s++;first--;}
	if(!first||*s!='<'||(find(s,first,"<rss")<0&&find(s,first,"<feed")<0&&find(s,first,"<rdf:rdf")<0))return;
	const char *title=tagged(s,end,"title",&n);
	adds(&t,"<meta charset=utf-8><title>");if(title)add(&t,title,n);adds(&t,"</title><h1>");if(title)add(&t,title,n);adds(&t,"</h1>");
	while(s<end){
		const char *a=past(s,end,"<item"),*b=past(s,end,"<entry"),*o=a<b?a:b,*p;
		if(o==end)break;
		s=past(o,end,a<b?"</item>":"</entry>");
		const char *when=tagged(o,s,"pubdate",&n);
		if(!when)when=tagged(o,s,"published",&n);
		if(!when)when=tagged(o,s,"updated",&n);
		if(!when)when=tagged(o,s,"dc:date",&n);
		int k=when?n:0;
		adds(&t,"<h3><a href=\"");feedlink(&t,o,s);adds(&t,"\">");
		if((p=tagged(o,s,"title",&n))&&n)add(&t,p,n);else{add(&t,when,k);k=0;}
		adds(&t,"</a></h3><p>");add(&t,when,k);
		if((p=tagged(o,s,"content:encoded",&n))||(p=tagged(o,s,"content",&n))||(p=tagged(o,s,"description",&n))||(p=tagged(o,s,"summary",&n))){
			adds(&t,"<div>");
			if(p[-1]=='['||find(p,n,"<")>=0)add(&t,p,n);else plaintext(&t,p,n);
			adds(&t,"</div>");
		}
		adds(&t,"<hr>");
	}
	replace(e,&t);
}
static void quoted(struct text *t,const char *before,const char *s,const char *after){
	if(!*s)return;
	adds(t,before);
	for(;*s;s++)adds(t,*s=='<'?"&lt;":*s=='"'?"&quot;":(char[]){*s,0});
	adds(t,after);
}
static int salvage(struct entry *e){
	char kind[64];struct text t={0};static char facts[3][600];char feed[URLMAX]="",movie[URLMAX]="";int films=0;
	if(e->helped||e==&draft||!begins(e->type,len(e->type),"text/html"))return 0;
	e->helped=1;facts[0][0]=facts[1][0]=facts[2][0]=0;
	for(int n=1;n<nodecount;n++){
		if(nodes[n].tag==T_meta&&(value(n,"property",kind,sizeof(kind))>0||value(n,"name",kind,sizeof(kind))>0)){
			int k=same(kind,len(kind),"og:title")?0:same(kind,len(kind),"og:description")||same(kind,len(kind),"description")?1:same(kind,len(kind),"og:image")?2:3;
			if(k<3)value(n,"content",facts[k],sizeof(facts[k]));
			else if(!movie[0]&&(begins(kind,len(kind),"og:video")||same(kind,len(kind),"twitter:player:stream"))&&(value(n,"content",movie,sizeof(movie))<1||!filmed("",movie)))movie[0]=0;
		}
		films|=nodes[n].tag==T_video&&nodes[n].item;
		if(nodes[n].tag==T_link&&!feed[0]&&value(n,"type",kind,sizeof(kind))>0&&(begins(kind,len(kind),"application/rss")||begins(kind,len(kind),"application/atom")))value(n,"href",feed,sizeof(feed));
	}
	const char *end=e->body+e->n,*at=past(e->body,end,"<body");int empty=documentletters<=400&&(facts[1][0]||facts[2][0]||feed[0]);
	if(films)movie[0]=0;
	if(!movie[0]&&!empty)return 0;
	at=past(at,end,">");
	add(&t,e->body,at-e->body);
	quoted(&t,"<p><video height=270 src=\"",movie,"\"");if(movie[0]){quoted(&t," poster=\"",facts[2],"\"");adds(&t,"></video>");facts[2][0]=0;}
	add(&t,at,end-at);
	if(empty){
		quoted(&t,"<hr><h1>",facts[0],"</h1>");quoted(&t,"<p><img alt=\"\" src=\"",facts[2],"\">");
		quoted(&t,"<p>",facts[1],"");quoted(&t,"<p><a href=\"",feed,"\">Read this page as a feed</a>");
	}
	if(full||!t.s){free(t.s);return 0;}
	free(e->body);e->body=t.s;e->n=t.n;
	return 1;
}
static int explain(struct entry *e){
	struct text t={0};
	if(e==&draft||picturecount||find(e->body,e->n,"<script")<0)return 0;
	quoted(&t,"<meta charset=utf-8><title>",title,"</title>");
	quoted(&t,"<p>This page is only JavaScript, there is nothing to show.<p><a href=\"https://web.archive.org/web/2015/",e->url,"\">Try an old copy</a>");
	replace(e,&t);
	return 1;
}
static void show_page(struct entry *e){
	char url[URLMAX];
	if(e!=&draft){boards(e);catalog(e);videos(e);newsfeed(e);}
	if(!readable(e->type)){
		int cap=len(e->url)+len(e->type)+256,picture=begins(e->type,len(e->type),"image/");char *body=malloc(cap);
		if(!body)return;
		copystr(body,cap,picture?"<title>image</title><img alt=\"unsupported image\" src=\"":"<title>file</title><p>Press s to save this file.<p>");
		if(picture){escape(body,cap,e->url);append(body,cap,"\">");}
		else append(body,cap,e->type);
		if(filmed(e->type,e->url))append(body,cap,"<p>cpkg install catnip plays it.");
		copystr(url,sizeof(url)-8,e->url);append(url,sizeof(url),"#view");
		e=store(url,body,len(body),"text/html",200,0);
		if(!e)return;
	}
	int again=page==&draft;
	if(!again)leave();
	page=e;
	if(again&&top!=landed){restore=0;reflow(1);landed=-1;}
	else{
		const char *f=visits[visit].url;
		while(*f&&*f!='#')f++;
		fragment=*f?hash(f+1,len(f+1)):0;
		restore=fragment&&!visits[visit].top?-1:visits[visit].top;
		layout(again);scroll(restore<0?0:restore);landed=top;
	}
	if(page!=&draft&&refresh&&refreshes++<5){copystr(scratch,sizeof(scratch),refreshurl);navigate(scratch,1);}
}
static void deliver(struct entry *e){
	if(job->kind==PAGE_LOAD){if(e)show_page(e);else if(page==&draft)page=0;return;}
	if(job->kind==SHEET_LOAD){
		takesheet(sheets+job->index,e);
		if(!unstyled()&&!loading(SHEET_LOAD))reflow(0);
		return;
	}
	struct picture *p=pictures+job->index;
	if(!e||e->status!=200||dimensions(e->body,e->n,&p->w,&p->h)<0)broke(p);
	else if(p->wall)hang();
	else if(!p->wide||p->guess)relayout();
}
static void failed(const char *why){
	if(job->kind!=PAGE_LOAD){deliver(0);return;}
	if(page==&draft){settle(job);copystr(status,sizeof(status),"stopped: ");append(status,sizeof(status),why);dirty=1;}
	else{cancel();message("Cannot open page",why);}
}
static volatile int moved;
static void onmove(int sig){(void)sig;moved=1;}
static void watch(const char *url){
	static char said[URLMAX+300];int ends[2],rc,n=0,k,skip;
	if(starts(url,"file://localhost"))url+=16;
	if(S(PIPE,ends,0,0)<0)return;
	emits("\033[?1006l\033[?1000l\033[?9001l");flush();
	signal(SIGWINCH,SIG_IGN);
	int pid=vfork();
	if(!pid){
		dup(ends[1],2);closerest();
		char *args[]={CATNIP,(char *)url,0};
		exec(args[0],args,env);exit(127);
	}
	close(ends[1]);
	while(pid>0&&(k=read(ends[0],said+n,sizeof(said)-1-n))>0)n+=k;
	close(ends[0]);
	if(pid>0)wait(pid,&rc);
	signal(SIGWINCH,onmove);moved=1;
	if(n)n--;
	said[n]=0;skip=len("catnip: : ")+len(url);
	copystr(status,sizeof(status),n>skip?said+skip:"");
}
static void film(void){
	char url[URLMAX];
	copystr(url,sizeof(url),job->url);
	if(visit)travel(-1);else navigate(homepage(),1);
	watch(url);
}
static void local(void){
	const char *path=job->url+16,*dot=0;struct stat st;int f,n=0,k;char *body;
	if(!dumping&&filmed("",path)&&installed(path)&&installed(CATNIP)){film();return;}
	if(stat(path,&st)<0||st.type!=REG||st.size>BODYMAX||(f=open(path,RD))<0){failed("no such file");return;}
	body=malloc(st.size+1);
	while(body&&n<st.size&&(k=read(f,body+n,st.size-n))>0)n+=k;
	close(f);
	if(!body){failed("out of memory");return;}
	for(const char *p=path;*p;p++)if(*p=='.')dot=p;
	int html=dot&&(eq(dot,".html")||eq(dot,".htm")),image=dot&&(eq(dot,".png")||eq(dot,".jpg")||eq(dot,".jpeg")||eq(dot,".gif")||eq(dot,".ppm"));
	deliver(store(job->url,body,n,html?"text/html":image?"image/local":"text/plain",200,0));
}
static int integers(const char *s,int *v,int most){
	int n=0;
	while(*s&&n<most){
		if(*s<'0'||*s>'9'){s++;continue;}
		for(v[n]=0;*s>='0'&&*s<='9';s++)if(v[n]<100000)v[n]=v[n]*10+*s-'0';
		n++;
	}
	return n;
}
static int seconds(int year,int month,int day,const int *clock){
	if(year<1970)return 1;
	if(year>2037)return 0x7fffffff;
	if(month<3){month+=12;year--;}
	return (year*365+year/4-year/100+year/400+(month*153-457)/5+day-719469)*86400+clock[0]*3600+clock[1]*60+clock[2];
}
static int now(void){
	char t[64];int v[6];
	return readtext("/kern/rtc",t,sizeof(t))<0||integers(t,v,6)<6?0:seconds(v[0],v[1],v[2],v+3);
}
static int date(const char *s){
	static const char months[]="janfebmaraprmayjunjulaugsepoctnovdec";
	int v[5];
	if(integers(s,v,5)<5)return 0;
	for(int i=0;i<12;i++){
		char name[4]={months[i*3],months[i*3+1],months[i*3+2],0};
		if(find(s,len(s),name)>=0)return seconds(v[1]+(v[1]<70?2000:v[1]<100?1900:0),i+1,v[0],v+2);
	}
	return 0;
}
static const char *hostof(const char *url,char *host,int cap){
	int at=find(url,len(url),"://"),n=0;
	host[0]=0;
	if(at<0)return url;
	for(url+=at+3;*url&&*url!='/'&&*url!=':'&&*url!='?'&&*url!='#';url++)if(n<cap-1)host[n++]=lower(*url);
	host[n]=0;
	while(*url&&*url!='/'&&*url!='?'&&*url!='#')url++;
	return *url=='/'?url:"/";
}
static int under(const char *host,const char *domain){
	int n=len(host)-len(domain);
	return n>=0&&eq(host+n,domain)&&(!n||host[n-1]=='.');
}
static int related(const char *a,const char *b){
	char one[256],two[256];
	hostof(a,one,sizeof(one));hostof(b,two,sizeof(two));
	return under(one,two)||under(two,one);
}
static int shared(const char *domain){
	int dots=0,last=0,n=len(domain);
	for(int i=0;i<n;i++)if(domain[i]=='.'){dots++;last=i;}
	return !dots||(domain[n-1]>='0'&&domain[n-1]<='9')||(dots==1&&n-last==3&&last<4);
}
static char *piece(char **at,char stop){
	char *s=*at,*e;
	while(*s==' ')s++;
	for(e=s;*e&&*e!=stop;e++);
	*at=e+!!*e;
	while(e>s&&e[-1]==' ')e--;
	*e=0;return s;
}
static void forget(int i){
	struct cookie *c=cookies+i;
	free(c->name);free(c->value);free(c->host);free(c->path);
	copybytes(c,c+1,(--cookiecount-i)*sizeof(*c));
}
static void remember(const struct cookie *c){
	for(int i=0;i<cookiecount;i++){
		struct cookie *o=cookies+i;
		if(eq(o->name,c->name)&&eq(o->host,c->host)&&eq(o->path,c->path)&&o->exact==c->exact){forget(i);break;}
	}
	if(c->expires&&c->expires<=now())return;
	if(cookiecount==COOKIES)forget(0);
	if(grow(&cookies,&cookiecap,cookiecount+1,sizeof(*cookies))<0)return;
	struct cookie *o=cookies+cookiecount;
	*o=*c;o->name=duplicate(c->name);o->value=duplicate(c->value);o->host=duplicate(c->host);o->path=duplicate(c->path);
	cookiecount++;
	if(!o->name||!o->value||!o->host||!o->path)forget(cookiecount-1);
}
static void setcookie(char *s,const char *url){
	char host[256],path[URLMAX];
	struct cookie c={.exact=1,.host=host,.path=path};
	int https=begins(url,8,"https://"),age=0,cut=0;
	for(char *p=s;*p;p++)if((uchar)*p<32||*p==127)return;
	copystr(path,sizeof(path),hostof(url,host,sizeof(host)));
	for(int i=0;path[i]&&path[i]!='?'&&path[i]!='#';i++)if(path[i]=='/')cut=i;
	path[cut?cut:1]=0;
	c.value=piece(&s,';');c.name=piece(&c.value,'=');
	while(*s){
		char *v=piece(&s,';'),*k=piece(&v,'=');int n=len(k);
		if(same(k,n,"secure"))c.secure=1;
		else if(same(k,n,"samesite"))c.strict=same(v,len(v),"strict");
		else if(same(k,n,"path")){if(*v=='/')c.path=v;}
		else if(same(k,n,"max-age")){
			int left=integer(v),t=now();
			age=1;c.expires=*v=='-'||!left?1:t+(left<0||left>YEAR?YEAR:left);
		}else if(same(k,n,"expires")){
			int at=date(v),t=now();
			if(!age)c.expires=at>t+YEAR?t+YEAR:at;
		}else if(same(k,n,"domain")){
			while(*v=='.')v++;
			for(char *p=v;*p;p++)*p=lower(*p);
			if(!*v)continue;
			if(!under(host,v)||(shared(v)&&!eq(host,v)))return;
			if(!shared(v)){c.host=v;c.exact=0;}
		}
	}
	if(*c.name&&(https||!c.secure))remember(&c);
}
static int own(char *path,int cap,const char *name){char *dir=getenv("HOME");return dir&&!join(path,cap,dir,name);}
static void savecookies(void){
	char path[192];struct text t={0};
	if(!own(path,sizeof(path),".straycookies"))return;
	add(&t,"",0);
	for(int i=0;i<cookiecount;i++){
		struct cookie *c=cookies+i;char v[16];
		if(!c->expires)continue;
		v[fmtint(v,c->expires)]=0;
		adds(&t,c->host);adds(&t,"\t");adds(&t,c->exact?"e":"");adds(&t,c->secure?"s":"");adds(&t,c->strict?"t":"");adds(&t,"\t");
		adds(&t,v);adds(&t,"\t");adds(&t,c->path);adds(&t,"\t");adds(&t,c->name);adds(&t,"\t");adds(&t,c->value);adds(&t,"\n");
	}
	if(t.s&&acc_write(path,t.s,t.n,0600)<0)copystr(status,sizeof(status),"cannot save cookies");
	free(t.s);
}
static void loadcookies(void){
	char path[192],*s=own(path,sizeof(path),".straycookies")?readfile(path,0):0,*at=s;
	while(at&&*at){
		char *l=piece(&at,'\n'),*host=piece(&l,'\t'),*flags=piece(&l,'\t');int expires=integer(piece(&l,'\t'));
		struct cookie c={.host=host,.expires=expires};
		c.path=piece(&l,'\t');c.name=piece(&l,'\t');c.value=l;
		for(;*flags;flags++){c.exact|=*flags=='e';c.secure|=*flags=='s';c.strict|=*flags=='t';}
		if(*host&&*c.name&&expires>0)remember(&c);
	}
	free(s);
}
static void addcookies(struct text *t,struct job *j){
	char host[256];const char *path=hostof(j->url,host,sizeof(host));
	int https=begins(j->url,8,"https://"),any=0,t0=now();
	for(int i=0;i<cookiecount&&j->own&&!nocookies;i++){
		struct cookie *c=cookies+i;int n=len(c->path);
		if((c->expires&&c->expires<=t0)||(c->secure&&!https)||(j->cross&&(j->post||c->strict)))continue;
		if(!(c->exact?eq(host,c->host):under(host,c->host))||!starts(path,c->path))continue;
		if(c->path[n-1]!='/'&&path[n]&&path[n]!='/'&&path[n]!='?')continue;
		adds(t,any++?"; ":"Cookie: ");adds(t,c->name);adds(t,"=");adds(t,c->value);
	}
	if(any)adds(t,"\n");
}
static int request(struct job *j){
	struct visit *v=visits+visit;struct text t={0};char size[16];
	adds(&t,j->url);adds(&t,"\n");addcookies(&t,j);
	if(j->post){adds(&t,v->head);size[fmtint(size,v->size)]=0;adds(&t,"Content-Length: ");adds(&t,size);adds(&t,"\n");}
	adds(&t,"\n");
	int bad=full||send(j->by->to,t.s,t.n)||(j->post&&send(j->by->to,v->body,v->size));
	full=0;free(t.s);return bad;
}
static void ask(void){
	struct job *j=job;struct helper *h=hire(j->url,j->post,1);int pounce=starts(j->url,POUNCE);
	if(!h){failed("too many requests");return;}
	if(h->pid>0&&!h->queued&&(h->pounce!=pounce||S(READY,h->fd,RD,0)>0))stop(h);
	j->by=h;j->n=0;j->next=FIRSTVIEW;
	if((h->pid<=0&&start(h,pounce)<0)||request(j)){stop(h);failed(pounce?"cannot start pounce":"cannot start httpsget");return;}
	copystr(h->host,clamp(origin(j->url)+1,1,sizeof(h->host)),j->url);
	h->queued++;j->turn=turns++;
	j->active=1;dirty=1;
}
static int pounced(void){return installed("/usr/local/bin/pounce");}
static void inside(void);
static void open_address(char *s);
static void untoolbar(char *url,int cap){
	static const char archive[]="//web.archive.org/web/";
	int at=find(url,least(len(url),32),archive),n=at+len(archive);
	if(at<0)return;
	while(url[n]>='0'&&url[n]<='9')n++;
	if(n==at+len(archive)||url[n]!='/')return;
	copystr(scratch,sizeof(scratch),url+n);
	copystr(url+n,cap-n,"if_");append(url,cap,scratch);
}
static void unshort(char *url,int cap){
	int at=tube(url,"/shorts/");
	if(!at)at=tube(url,"/live/");
	if(!at)return;
	copystr(scratch,sizeof(scratch),url+at);
	for(char *p=scratch;*p;p++)if(*p=='?'||*p=='/')*p=0;
	copystr(url,cap,"https://www.youtube.com/watch?v=");append(url,cap,scratch);
}
static void load(int kind,int index,const char *url,int again){
	if(kind==PAGE_LOAD)cancel();
	job=vacant();
	job->kind=kind;job->index=index;job->redirects=job->again=0;copystr(job->url,sizeof(job->url),url);
	job->post=kind==PAGE_LOAD?visits[visit].post:0;
	job->own=kind==PAGE_LOAD||(page&&related(page->url,url));
	job->cross=kind==PAGE_LOAD&&!typed&&page&&!related(page->url,url);
	if(kind==PAGE_LOAD)typed=0;
	for(char *p=job->url;*p;p++)if(*p=='#')*p=0;
	if(kind==PAGE_LOAD){untoolbar(job->url,sizeof(job->url));unshort(job->url,sizeof(job->url));}
	if(kind==PAGE_LOAD&&(eq(job->url,"https://4chan.org/")||eq(job->url,"https://4chan.org")||eq(job->url,"https://www.4chan.org/")||eq(job->url,"https://www.4chan.org")))copystr(job->url,sizeof(job->url),BOARDS);
	if(kind==PAGE_LOAD&&begins(job->url,len(job->url),OWN)){inside();return;}
	if(kind==PAGE_LOAD&&tube(job->url,"/embed/")){if(installed(CATNIP))film();else failed("catnip is not installed. cpkg install catnip");return;}
	if(starts(job->url,POUNCE)&&!pounced()){failed("pounce! is not installed. cpkg install pounce");return;}
	struct entry *e=again?0:cached(job->url,job->post);
	if(e&&kind==PAGE_LOAD&&filmed(e->type,e->url)&&installed(CATNIP))e=0;
	if(e&&(!e->part||kind!=PAGE_LOAD))deliver(e);
	else if(begins(job->url,len(job->url),"file://localhost/"))local();
	else ask();
}
static int headerfield(const char *name,char *d,int cap,int head){
	d[0]=0;
	for(int i=0;i<head;i++)if(job->buf[i]=='\n'&&begins(job->buf+i+1,head-i-1,name)){
		int k=i+1+len(name),n=0;
		while(k<head&&job->buf[k]==' ')k++;
		while(k<head&&job->buf[k]!='\r'&&n<cap-1)d[n++]=job->buf[k++];
		d[n]=0;return n;
	}
	return -1;
}
static void takecookies(int head){
	static char line[4200];int any=0;
	for(int i=0;i<head&&job->own&&!nocookies;i++)if(job->buf[i]=='\n'&&begins(job->buf+i+1,head-i-1,"set-cookie:")){
		int k=i+12,n=0;
		while(k<head&&job->buf[k]!='\r'&&n<(int)sizeof(line)-1)line[n++]=job->buf[k++];
		line[n]=0;
		if(n<(int)sizeof(line)-1){setcookie(line,job->url);any=1;}
	}
	if(any)savecookies();
}
static int answer(char *type,int cap,int *code){
	int head=find(job->buf,clamp(job->n,0,20480),"\r\n\r\n");
	if(head<12)return -1;
	*code=(job->buf[9]-'0')*100+(job->buf[10]-'0')*10+job->buf[11]-'0';
	headerfield("content-type:",type,cap,head);
	return head;
}
static int film_due(const char *type,int code){return job->kind==PAGE_LOAD&&!dumping&&code==200&&filmed(type,job->url)&&installed(CATNIP);}
static void received(int part){
	char type[64];int code,head=answer(type,sizeof(type),&code);
	job->active=0;dirty=1;
	if(head<0){failed("no response");return;}
	takecookies(head);
	if((code==301||code==302||code==303||code==307||code==308)&&headerfield("location:",scratch,sizeof(scratch),head)>0){
		if(++job->redirects>5){failed("too many redirects");return;}
		copystr(base,sizeof(base),job->url);
		if(resolve(scratch,joined,sizeof(joined))<0){failed("invalid redirect");return;}
		if(begins(job->url,8,"https://")&&!begins(joined,8,"https://")){failed("refused a redirect from HTTPS to HTTP");return;}
		job->cross|=!related(job->url,joined);
		copystr(job->url,sizeof(job->url),joined);
		if(job->kind==PAGE_LOAD){
			struct visit *v=visits+visit;
			free(v->url);v->url=duplicate(joined);
			if(code<304){free(v->head);free(v->body);v->head=v->body=0;v->post=job->post=0;}
		}
		ask();return;
	}
	if(film_due(type,code)){film();return;}
	struct entry *e=accept(job,head+4,type,code);
	if(e)e->part=part;
	deliver(e);
}
static void preview(void){
	char type[64];int code,head=answer(type,sizeof(type),&code);
	job->next=job->n*4;
	if(head>=0&&film_due(type,code)){film();return;}
	if(head<0||code!=200||!begins(type,len(type),"text/html"))return;
	char *before=drafted;
	drafthead=head+4;draft.n=job->n-drafthead;
	if(!(drafted=malloc(draft.n+1))){drafted=before;return;}
	copybytes(drafted,job->buf+drafthead,draft.n);
	draft.url=job->url;draft.body=drafted;draft.status=200;
	copystr(draft.type,sizeof(draft.type),type);
	if(listed(&draft)<0)show_page(&draft);
	free(before);
}
static void repeat(struct helper *h,const char *why,int now){
	struct job *lost;
	while((lost=oldest(h))&&lost->turn-now<0){
		job=lost;job->active=0;
		if(++job->redirects>5)failed(why);else ask();
	}
}
static void broken(const char *why){
	struct helper *h=job->by;int now=turns;
	if(!why)why=h->pounce?"pounce stopped":"httpsget stopped";
	stop(h);job->active=0;
	failed(why);release(job);
	repeat(h,why,now);
}
static int firstframe(const uchar *p,int n){
	int at=n>13&&begins((const char *)p,n,"gif8")?13:n;
	for(at+=at<n&&p[10]&128?6<<(p[10]&7):0;at+10<n;at++){
		int picture=p[at]==0x2c;
		if(!picture&&p[at]!=0x21)return 0;
		at+=picture?11+(p[at+9]&128?6<<(p[at+9]&7):0):2;
		while(at<n&&p[at])at+=p[at]+1;
		if(picture)return at<n;
	}
	return 0;
}
static void enough(void){
	struct helper *h=job->by;char size[24];int code,now=turns,head=answer(size,sizeof(size),&code);
	job->next=job->n+job->n/2;
	if(head<0||code!=200||headerfield("content-length:",size,sizeof(size),head)<1||integer(size)-job->n<BIGREST||!firstframe((uchar *)job->buf+head+4,job->n-head-4))return;
	stop(h);received(1);
	repeat(h,"the connection broke",now);
}
static void receive(struct helper *h){
	do{
		job=oldest(h);
		if(!job){stop(h);return;}
		if(!h->left){
			int k=read(h->fd,(char *)&h->size+h->got,4-h->got);
			if(k<=0){broken(0);return;}
			if((h->got+=k)<4)continue;
			h->got=0;
			if(!h->size){h->queued--;received(0);continue;}
			if(h->size<0){
				char why[256];int n=0,want=clamp(-h->size,1,(int)sizeof(why)-1);
				while(n<want&&(k=read(h->fd,why+n,want-n))>0)n+=k;
				why[n]=0;h->queued--;job->active=0;dirty=1;
				if(job->kind!=PAGE_LOAD&&job->n&&!job->again){job->again=1;ask();}else failed(why);
				continue;
			}
			h->left=h->size;
		}
		if(job->n>BODYMAX||grow(&job->buf,&job->cap,job->n+h->left,1)<0){full=0;broken("the response is too large");return;}
		int k=read(h->fd,job->buf+job->n,h->left);
		if(k<=0){broken(0);return;}
		job->n+=k;h->left-=k;
	}while(h->queued&&S(READY,h->fd,RD,0)>0);
	if(!job->active||job->n<job->next)return;
	if(job->kind==PICTURE_LOAD)enough();
	else if(job->kind==PAGE_LOAD&&!dumping)preview();
}
static void background(void){
	int i;
	if(!page)return;
	while((i=unstyled())&&vacant()&&hire(sheets[i-1].url,0,0)){sheets[--i].asked=1;load(SHEET_LOAD,i,sheets[i].url,0);}
	for(i=0;graphic&&!textonly&&!unstyled()&&i<picturecount;i++){
		struct picture *p=pictures+i;
		if(p->ready<0||p->spot<0||(!p->wall&&p->spot+p->high/cellh<top-view())||p->spot>=top+3*view())continue;
		if(!p->asked&&vacant()&&hire(p->url,0,0)){p->asked=1;load(PICTURE_LOAD,i,p->url,0);}
		int m=0,busy=0;
		for(int k=0;k<MAKERS;k++){busy|=makers[k].pid&&makers[k].index==i;if(makers[k].pid&&m==k)m++;}
		if(p->ready>=0&&p->w&&p->wide&&(p->madew!=p->wide||p->madeh!=p->high)&&!busy&&m<MAKERS)make(i,makers+m);
	}
}
static void drop_visit(struct visit *v){free(v->url);free(v->head);free(v->body);*v=(struct visit){0};}
static void post(const char *url,int push,char *head,char *body,int size){
	char *copyurl=duplicate(url);
	if(!copyurl){free(head);free(body);return;}
	status[0]=0;
	if(visit>=0)visits[visit].top=top;
	if(push){
		while(visitcount>visit+1)drop_visit(visits+--visitcount);
		if(visitcount==HISTORY){drop_visit(visits);copybytes(visits,visits+1,(HISTORY-1)*sizeof(*visits));visitcount--;}
		visit=visitcount++;
	}else drop_visit(visits+visit);
	visits[visit]=(struct visit){.url=copyurl,.head=head,.body=body,.size=size,.post=head?++posts:0};
	if(editing!=2)copystr(address,sizeof(address),copyurl);
	load(PAGE_LOAD,0,copyurl,0);
}
static void navigate(const char *url,int push){post(url,push,0,0,0);}
static void reload(void){
	static const char warning[]="Press again to send the form again";
	if(visit<0)return;
	if(visits[visit].post&&!eq(status,warning)){copystr(status,sizeof(status),warning);return;}
	typed=1;load(PAGE_LOAD,0,visits[visit].url,1);
}
static int noderow(int n){for(int i=0;i<runcount;i++)if(runs[i].node==n)return runs[i].row;return -1;}
static void reflow(int rebuild){
	int at=0,node,by,now,from=top;
	if(top&&linecount)at=rowstart[top];
	node=top&&at<runcount?runs[order[at]].node:0;by=node?top-noderow(node):0;
	if(rebuild)layout(1);
	else{arrange();dirty=1;stale=0;}
	now=node?noderow(node):-1;
	scroll(now<0?from:now+by);
}
static void travel(int by){
	int to=visit+by;
	if(to<0||to>=visitcount)return;
	visits[visit].top=top;visit=to;status[0]=0;
	if(visits[to].post&&!cached(visits[to].url,visits[to].post)){cancel();job=jobs;copystr(job->url,sizeof(job->url),visits[to].url);message("The answer to this form is gone","Reload the page to send the form again.");return;}
	load(PAGE_LOAD,0,visits[visit].url,0);
}
static void encode(struct text *t,const char *s){
	static const char digits[]="0123456789ABCDEF";
	for(;*s;s++){
		uchar c=*s;int l=lower(c);
		char hex[3]={'%',digits[c>>4],digits[c&15]};
		if(c=='\n')adds(t,"%0D%0A");
		else if((l>='a'&&l<='z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c=='.'||c=='~')add(t,s,1);
		else if(c==' ')add(t,"+",1);
		else add(t,hex,3);
	}
}
static int backward(const char *s,int i){while(i>0&&(s[--i]&0xc0)==0x80);return i;}
static int forward(const char *s,int i){if(s[i])do i++;while((s[i]&0xc0)==0x80);return i;}
static const char *const engines[][2]={
	{"pounce",POUNCE "?q="},
	{"wiby","https://wiby.me/?q="},
	{"brave","https://search.brave.com/search?q="},
	{"duckduckgo","https://html.duckduckgo.com/html/?q="},
	{"marginalia","https://old-search.marginalia.nu/search?query="},
	{"mwmbl","https://mwmbl.org/?q="},
	{"rightdao","https://rightdao.com/search?q="},
	{"wikipedia","https://en.wikipedia.org/w/index.php?search="}
};
static const char *home,*search="https://wiby.me/?q=";
static int setting(const char *k,const char *v){
	int address=(begins(v,len(v),"https://")||begins(v,len(v),"http://"))&&find(v,len(v)," ")<0;
	for(uint i=0;i<COUNT(switches);i++)if(eq(k,switches[i].key)){
		int on=eq(v,switches[i].values[1]);
		if(!on&&!eq(v,switches[i].values[0]))return -1;
		*switches[i].on=on;return 0;
	}
	if(eq(k,"home")&&(address||!*v||eq(v,OWN "home"))){home=address?v:0;return 0;}
	if(!eq(k,"search"))return -1;
	for(uint i=0;i<COUNT(engines);i++)if(eq(v,engines[i][0])){search=engines[i][1];return 0;}
	if(address)search=v;
	return address?0:-1;
}
static const char *homepage(void){return home?home:OWN "home";}
static const char *engine(void){
	for(uint i=0;i<COUNT(engines);i++)if(search==engines[i][1])return engines[i][0];
	return search;
}
static int config(const char *path){
	char *p=readfile(path,0),*k,*v;
	for(int row=1;p&&*p;row++){
		int got=confline(&p,&k,&v);
		if(got<0||(got&&setting(k,v)<0)){put(2,"stray: ");put(2,path);put(2,":");number(2,row);put(2,": invalid setting\n");return -1;}
	}
	return 0;
}
static int saveconfig(void){
	char path[192],*old,*at;struct text t={0};
	if(!own(path,sizeof(path),".strayrc"))return -1;
	at=old=readfile(path,0);
	while(at&&*at){
		char *l=piece(&at,'\n'),*p=l;
		while(blankchar(*p))p++;
		if(*p=='#'){adds(&t,l);adds(&t,"\n");}
	}
	free(old);
	for(uint i=0;i<COUNT(switches);i++){adds(&t,switches[i].key);adds(&t," = ");adds(&t,switches[i].values[*switches[i].on]);adds(&t,"\n");}
	adds(&t,"search = ");adds(&t,engine());adds(&t,"\n");
	if(home){adds(&t,"home = ");adds(&t,home);adds(&t,"\n");}
	int rc=full?-1:acc_write(path,t.s,t.n,0644);
	full=0;free(t.s);return rc;
}
static int mark(const char *url,const char *name){
	char path[192],*old,*at;struct text t={0};struct stat st;int had=0;
	if(find(url,len(url)," ")>=0||!own(path,sizeof(path),".straymarks"))return -1;
	at=old=readfile(path,0);
	if(!old&&!stat(path,&st))return -1;
	add(&t,"",0);
	while(at&&*at){
		char *title=piece(&at,'\n'),*to=piece(&title,' ');
		if(eq(to,url)){had=1;if(!name)continue;}
		adds(&t,to);adds(&t," ");adds(&t,title);adds(&t,"\n");
	}
	free(old);
	if(name&&!had){
		adds(&t,url);adds(&t," ");
		for(;*name;name++)add(&t,(uchar)*name<32?" ":name,1);
		adds(&t,"\n");
	}
	int rc=full?-1:acc_write(path,t.s,t.n,0600);
	full=0;free(t.s);return rc;
}
static int argument(const char *url,const char *name,char *d,int cap){
	int n=len(name),k=0;
	while(*url&&!((*url=='?'||*url=='&')&&starts(url+1,name)&&url[n+1]=='='))url++;
	if(!*url)return -1;
	for(url+=n+2;*url&&*url!='&';url++){
		uchar c=*url=='+'?' ':*url;
		if(c=='%'&&url[1]&&url[2]){
			c=0;
			for(int i=0;i<2;i++){int h=lower((uchar)*++url);c=c*16+(h<='9'?h-'0':h-'a'+10);}
		}
		if(c<32||c==127||k+1>=cap)return -1;
		d[k++]=c;
	}
	d[k]=0;return k;
}
static void quote(struct text *t,const char *s){for(;*s;s++){char c[8]="";escape(c,sizeof(c),(char[]){*s,0});adds(t,c);}}
static void radio(struct text *t,const char *name,const char *value,const char *now){
	adds(t,"<input type=radio name=");adds(t,name);adds(t," value=\"");quote(t,value);
	adds(t,eq(value,now)?"\" checked> ":"\"> ");quote(t,value);adds(t," &nbsp; ");
}
static void settings(struct text *t,const char *url){
	char value[URLMAX];int bad=0,asked=find(url,len(url),"?")>=0;
	for(uint i=0;i<COUNT(switches);i++)if(argument(url,switches[i].key,value,sizeof(value))>=0)bad|=setting(switches[i].key,value)<0;
	for(int i=0;i<2;i++){
		const char *k=i?"home":"search";
		if(argument(url,k,value,sizeof(value))<0)continue;
		char *kept=duplicate(value);
		if(!kept||setting(k,kept)<0){bad=1;free(kept);}
	}
	if(argument(url,"forget",value,sizeof(value))>=0){while(cookiecount)forget(0);savecookies();copystr(status,sizeof(status),"the cookies are gone");}
	else if(asked)copystr(status,sizeof(status),bad?"not saved: an address starts with https:// or http:// and has no spaces":saveconfig()<0?"cannot save ~/.strayrc":"saved");
	if(!dumping)emits(dark?"\033[?5h":"\033[?5l");
	adds(t,"<title>Settings</title><h1>Settings</h1><form action=stray://settings>");
	for(uint i=0;i<COUNT(switches);i++){
		adds(t,"<p><b>");adds(t,switches[i].title);adds(t,"</b><br>");
		for(int k=0;k<2;k++)radio(t,switches[i].key,switches[i].values[k],switches[i].values[*switches[i].on]);
	}
	adds(t,"<p><b>Search engine</b><br>");
	for(uint i=0;i<COUNT(engines);i++){if(i==4)adds(t,"<br>");radio(t,"search",engines[i][0],engine());}
	if(engine()==search)radio(t,"search",search,search);
	adds(t,"<p><b>Home page</b><br><input name=home size=50 value=\"");quote(t,homepage());
	adds(t,"\"><p><input type=submit value=Save></form><p><a href=stray://settings?forget=cookies>Forget all cookies</a>");
}
static void bookmarks(struct text *t,const char *url){
	char value[URLMAX],path[192],*list,*at;
	if(argument(url,"remove",value,sizeof(value))>0)copystr(status,sizeof(status),mark(value,0)<0?"cannot save ~/.straymarks":"removed");
	at=list=own(path,sizeof(path),".straymarks")?readfile(path,0):0;
	adds(t,"<title>Bookmarks</title><h1>Bookmarks</h1>");
	if(!at||!*at)adds(t,"<p>None. Right click a page to add it.");
	while(at&&*at){
		char *title=piece(&at,'\n'),*to=piece(&title,' ');
		adds(t,"<p><a href=\"");quote(t,to);adds(t,"\">");quote(t,*title?title:to);
		adds(t,"</a> <a href=\"stray://bookmarks?remove=");encode(t,to);adds(t,"\">[remove]</a>");
	}
	free(list);
}
static void front(struct text *t){
	char path[192],*list,*at;int n=0;
	adds(t,"<title>stray</title><b>stray(12)</b><form action=stray://home><p>");adds(t,starts(search,POUNCE)?"<b>pounce!</b>":"find:");
	adds(t," <input name=q size=44></form><p>");
	at=list=own(path,sizeof(path),".straymarks")?readfile(path,0):0;
	while(at&&*at&&n<8){
		char *title=piece(&at,'\n'),*to=piece(&title,' ');
		adds(t,"<a href=\"");quote(t,to);adds(t,"\">");
		if(len(title)>60)title[backward(title,60)]=0;
		quote(t,*title?title:to);adds(t,"</a><br>");n++;
	}
	if(at&&*at)adds(t,"<a href=stray://bookmarks>[more]</a>");
	adds(t,"<p>God told me this browser will never have JavaScript.");
	free(list);
}
static void inside(void){
	struct text t={0};struct visit *v=visits+visit;int asked=find(job->url,len(job->url),"?")>=0;char words[URLMAX]="";
	if(starts(job->url,OWN "settings"))settings(&t,job->url);
	else if(starts(job->url,OWN "bookmarks"))bookmarks(&t,job->url);
	else if(starts(job->url,OWN "home")){argument(job->url,"q",words,sizeof(words));front(&t);}
	else{failed("stray has no such page");return;}
	for(char *p=job->url;*p;p++)if(*p=='?')*p=0;
	if(asked){free(v->url);v->url=duplicate(job->url);}
	if(asked&&visit&&eq(visits[visit-1].url,job->url)){drop_visit(v);visit--;visitcount--;}
	if(full){full=0;free(t.s);failed("out of memory");return;}
	deliver(store(job->url,t.s,t.n,"text/html",200,0));
	if(words[0])open_address(words);
}
static void open_address(char *s){
	static char url[URLMAX];
	int dot=0,gap=0;
	while(*s==' ')s++;
	for(int n=len(s);n&&s[n-1]==' ';)s[--n]=0;
	if(!*s)return;
	for(char *p=s;*p;p++){dot|=*p=='.';gap|=*p==' ';}
	refreshes=0;typed=1;url[0]=0;
	if(*s=='/')append(url,sizeof(url),"file://localhost");
	else if(find(s,len(s),"://")>0);
	else if(gap||(!dot&&!begins(s,len(s),"localhost"))){data.n=0;encode(&data,s);append(url,sizeof(url),search);append(url,sizeof(url),data.s);navigate(url,1);return;}
	else{
		int local=begins(s,len(s),"localhost"),n=0;
		while(!local&&s[n]&&s[n]!='/'&&s[n]!=':')n++;
		for(local=local||n;n--;)if((s[n]<'0'||s[n]>'9')&&s[n]!='.')local=0;
		append(url,sizeof(url),local?"http://":"https://");
	}
	append(url,sizeof(url),s);navigate(url,1);
}
static void submit(int by){
	static const char edge[]="--XIIform7gQ2mZ1xK9";
	static char url[URLMAX];
	int f=items[by].form;
	if(f<0||f>=formcount||forms[f].action<0)return;
	int parts=forms[f].post&&forms[f].parts;
	for(int i=0;items[by].kind!=K_SUBMIT&&i<itemcount;i++)if(items[i].form==f&&items[i].kind==K_SUBMIT)by=i;
	copystr(url,sizeof(url),pool+forms[f].action);
	data.n=0;add(&data,"",0);
	for(int i=0;i<itemcount;i++){
		struct item *t=items+i;
		if(t->form!=f||t->name<0||!pool[t->name]||t->kind==K_LINK||t->kind==K_FOLD||t->kind==K_LABEL||(t->kind==K_SUBMIT&&i!=by)||((t->kind==K_CHECK||t->kind==K_RADIO)&&!t->checked)||(t->kind==K_SELECT&&!t->count))continue;
		const char *name=pool+t->name,*text=t->kind==K_TEXT?t->text?t->text:"":pool+(t->kind==K_SELECT?options[t->options+t->checked].value:t->value);
		if(!parts){if(data.n)adds(&data,"&");encode(&data,name);adds(&data,"=");encode(&data,text);continue;}
		adds(&data,edge);adds(&data,"\r\nContent-Disposition: form-data; name=\"");
		for(;*name;name++)if(*name!='"'&&(uchar)*name>=32)add(&data,name,1);
		adds(&data,"\"\r\n\r\n");
		for(;*text;text++){if(*text=='\n')adds(&data,"\r");add(&data,text,1);}
		adds(&data,"\r\n");
	}
	if(full){full=0;copystr(status,sizeof(status),"out of memory");return;}
	refreshes=0;
	if(!forms[f].post){
		for(char *p=url;*p;p++)if(*p=='?'||*p=='#')*p=0;
		if(append(url,sizeof(url),"?")<0||append(url,sizeof(url),data.s)<0)copystr(status,sizeof(status),"this form is too long for an address");
		else navigate(url,1);
		return;
	}
	if(begins(page->url,8,"https://")&&!begins(url,8,"https://")){copystr(status,sizeof(status),"refused to send a form from HTTPS to HTTP");return;}
	if(parts){adds(&data,edge);adds(&data,"--\r\n");}
	struct text head={0};
	adds(&head,"Content-Type: ");adds(&head,parts?"multipart/form-data; boundary=":"application/x-www-form-urlencoded");
	if(parts)adds(&head,edge+2);
	adds(&head,"\nOrigin: ");add(&head,page->url,origin(page->url));adds(&head,"\n");
	struct text body=data;
	data=(struct text){0};
	post(url,1,head.s,body.s,body.n);
}
static int searchbox(void){for(int i=0;visit>=0&&eq(visits[visit].url,OWN "home")&&i<itemcount;i++)if(items[i].kind==K_TEXT)return i;return -1;}
static int labelled(int n){
	struct attribute *a=attribute(n,"for");uint id=a?hash(a->value,a->n):0;
	for(int i=0;i<itemcount;i++){
		int up=items[i].node;
		if(items[i].kind==K_LABEL||items[i].kind==K_LINK||items[i].kind==K_HIDDEN)continue;
		if(id&&nodes[up].id==id)return i;
		while(!id&&up&&up!=n)up=nodes[up].parent;
		if(!id&&up)return i;
	}
	return -1;
}
static void activate(int i){
	struct item *t=items+i;
	focus=i;editing=0;status[0]=0;
	switch(t->kind){
	case K_LINK:
		if(t->href<0){copystr(status,sizeof(status),"unsupported link");return;}
		refreshes=0;
		if((nodes[t->node].tag==T_video||nodes[t->node].tag==T_source||nodes[t->node].tag==T_audio)&&installed(CATNIP)){watch(pool+t->href);return;}
		if(pool[t->href]=='#'){
			copystr(scratch,sizeof(scratch),visits[visit].url);
			for(char *p=scratch;*p;p++)if(*p=='#')*p=0;
			append(scratch,sizeof(scratch),pool+t->href);navigate(scratch,1);return;
		}
		copystr(scratch,sizeof(scratch),pool+t->href);navigate(scratch,1);return;
	case K_TEXT:if(t->text){editing=1;marked=0;caret=len(t->text);}return;
	case K_FOLD:t->checked^=1;reflow(0);return;
	case K_CHECK:t->checked^=1;if(checking)reflow(0);return;
	case K_LABEL:if((i=labelled(t->node))>=0)activate(i);return;
	case K_RADIO:
		for(int k=0;k<itemcount;k++)if(items[k].kind==K_RADIO&&items[k].form==t->form&&items[k].name>=0&&t->name>=0&&eq(pool+items[k].name,pool+t->name))items[k].checked=0;
		t->checked=1;if(checking)reflow(0);return;
	case K_SELECT:t->checked=(t->checked+1)%t->count;return;
	case K_SUBMIT:submit(i);
	}
}
static void gohome(void){
	navigate(homepage(),1);
	if(searchbox()>=0)activate(searchbox());
}
static void save(void){
	char name[64]="page.html";int n=0;
	if(visit<0)return;
	copystr(scratch,sizeof(scratch),visits[visit].url);
	for(char *p=scratch;*p;p++)if(*p=='#'||*p=='?')*p=0;
	struct entry *e=page;
	for(char *p=scratch+8;*p;p++){if(*p=='/')n=0;else if(n<63&&*p>32)name[n++]=*p;}
	if(n)name[n]=0;
	int f=e?open(name,WR|CREATE|EXCL):-1,bad=f<0||send(f,e->body,e->n);
	if(f>=0)close(f);
	copystr(status,sizeof(status),bad?"cannot save ":"saved ");append(status,sizeof(status),name);
}

static const char *const entries[]={"Back","Forward","Refresh","Home","Bookmarks","Add bookmark","Settings"};
#define MENUW 18
#define MENUH ((int)COUNT(entries)+2)
enum { GREY=128 };
static void place(int col,const char *s,int n,uchar a){
	const char *end=s+len(s);
	for(;n-->0&&s<end;col++){
		uint c=decode(&s,end,0);
		if(col<0||col>=width)continue;
		struct cell *t=screen+col;
		t->cp=c;t->attr=a&~GREY;
		if(a&GREY){t->fg=BLACK;t->bg=FACE;}
	}
}
static void menurow(int row){
	int last=row==MENUH-1,edge=!row||last;
	uchar a=!edge&&row-1==hover?GREY|INVERT:GREY;
	for(int i=1;i<MENUW-1;i++)place(menux+i,edge?"\u2500":" ",1,a);
	place(menux,last?"\u2514":edge?"\u250c":"\u2502",1,GREY);
	place(menux+MENUW-1,last?"\u2518":edge?"\u2510":"\u2502",1,GREY);
	if(!edge)place(menux+2,entries[row-1],MENUW-3,a);
}
static void ground(int bg){
	if(!bg||(bg==PAPER&&!walls))emits("\033[49m");
	else if(bg==FACE)emits("\033[47m");
	else{emits("\033[48;5;");emitn(bg<PAPER?bg:dark?BLACK:231);emits("m");}
}
static void paintrow(int row,int cols){
	if(menu&&row>=menuy&&row<menuy+MENUH)menurow(row-menuy);
	int attr=0,fg=0,bg=0;uint h=1;
	while(cols&&screen[cols-1].cp==' '&&!screen[cols-1].attr&&!screen[cols-1].bg)cols--;
	for(int i=0;i<cols;i++)h=mix(mix(h,screen[i].cp),screen[i].attr|screen[i].fg<<8|screen[i].bg<<16);
	h|=1u<<31;
	if(drawn[row]==h)return;
	drawn[row]=h;moveto(row,0);
	for(int i=0;i<cols;i++){
		struct cell c=screen[i];int on=c.attr&~attr,off=attr&~c.attr;
		if(off&BOLD)emits("\033[22m");
		if(off&UNDER)emits("\033[24m");
		if(off&INVERT)emits("\033[27m");
		if(on&BOLD)emits("\033[1m");
		if(on&UNDER)emits("\033[4m");
		if(on&INVERT)emits("\033[7m");
		if(c.fg!=fg){if(c.fg){emits("\033[38;5;");emitn(c.fg);emits("m");}else emits("\033[39m");}
		if(c.bg!=bg)ground(c.bg);
		attr=c.attr;fg=c.fg;bg=c.bg;
		if(c.cp)emitcp(c.cp);
	}
	if(attr|fg|bg)emits("\033[m");
	if(cols<width)emits("\033[K");
}
static int fieldspot(struct item *t,int at,int *row){
	int col=0;
	*row=0;
	for(int i=0;t->text&&t->text[i]&&i<at;i++){
		if((t->text[i]&0xc0)==0x80)continue;
		if(t->text[i]=='\n'){(*row)++;col=0;}
		else if(++col==t->width-2){(*row)++;col=0;}
	}
	return col;
}
static void drawfield(struct item *t,int row,int focused){
	int w=t->width-2,from=0,at=0,col=0,line=0;uchar a=focused&&editing!=1?INVERT:0;
	const char *s=t->text?t->text:"",*end=s+len(s);
	if(focused&&editing==1){
		if(t->multi){fieldspot(t,caret,&from);from=most(0,from-t->rows+1);}
		else if(caret>w-1)s+=caret-w+1;
	}
	place(t->col,"[",1,a);place(t->col+w+1,"]",1,a);
	for(int i=0;i<w;i++)place(t->col+1+i,"_",1,a);
	for(row+=from;s<end&&line<=row;){
		uint c=decode(&s,end,0);char one[8]="*";
		if(!t->secret&&c>=32)one[utf8(one,c)]=0;
		if(c=='\n'&&t->multi){line++;at=0;continue;}
		if(at==w){if(!t->multi)return;line++;at=0;}
		col=t->col+1+at++;
		if(line==row)place(col,c=='\n'?"|":one,1,a);
	}
}
static void drawitem(struct item *t,int row,int focused){
	char text[260];int n;uchar a=focused?INVERT:0;
	if(t->kind==K_TEXT){drawfield(t,row,focused);return;}
	copystr(text,sizeof(text),t->kind==K_CHECK?t->checked?"[x]":"[ ]":t->kind==K_RADIO?t->checked?"(*)":"( )":"[");
	if(t->kind==K_SELECT||t->kind==K_SUBMIT){
		const char *s=pool+(t->kind==K_SELECT?options[t->options+t->checked].label:face(t)-pool);
		copystr(text,sizeof(text),t->kind==K_SELECT?"<":"[");append(text,sizeof(text)," ");
		n=len(text);copystr(text+n,clamp(t->width-3,1,(int)sizeof(text)-n-4),s);
		while(len(text)<t->width-2)append(text,sizeof(text)," ");
		append(text,sizeof(text),t->kind==K_SELECT?" >":" ]");
	}
	place(t->col,text,t->width,a);
}
static void clearrow(uchar a,int bg){for(int i=0;i<width;i++)screen[i]=(struct cell){.cp=' ',.attr=a,.bg=bg};}
static int papered(const struct box *b){int n=styles[b->node].wall;return n&&pictures[n-1].ready>0?n:0;}
static int tallest;
static void compose(int row){
	clearrow(0,canvas);
	for(struct box *b=boxes;b<boxes+boxcount;b++){
		int wall=papered(b);
		if(row<b->row||row>=b->row+b->rows||b->col>=width||(!wall&&!b->bg))continue;
		if(wall)b->under=b->bg?b->bg:screen[b->col].bg;
		for(int k=b->col;k<b->col+b->cols&&k<width;k++)screen[k].bg=wall?0:b->bg;
	}
	if(row>=linecount)return;
	for(int i=rowstart[most(row-tallest,0)];graphic&&i<rowstart[row+1];i++){
		struct run *r=runs+order[i];
		if(r->kind!=R_PICTURE||pictures[r->text].ready<1||(row-r->row)*cellh>=pictures[r->text].madeh)continue;
		for(int k=r->col;k<r->col+r->n&&k<width;k++)screen[k].cp=0xa0;
	}
	for(int i=rowstart[row];i<rowstart[row+1];i++){
		struct run *r=runs+order[i];int on=r->item&&r->item==focus+1;
		for(int k=0;k<r->n&&r->col+k<width;k++){
			struct cell *c=screen+r->col+k;
			c->item=r->item;c->fg=r->fg;if(r->bg)c->bg=r->bg;
			if(r->kind!=R_TEXT)continue;
			c->cp=letters[r->text+k];c->attr=r->attr|(on?INVERT:0);
		}
		if(r->kind==R_CONTROL)drawitem(items+r->item-1,r->text,on);
	}
}
static int fieldat(void){return width<50?7:25;}
static int fieldroom(void){return clamp(width-fieldat()-(width<50?0:4),2,1023);}
static void toolbar(void){
	int at=fieldat(),room=fieldroom();
	const char *shown=editing==2||visit<0?address:visits[visit].url;
	slid=editing==2&&caret>room-2?caret-room+2:0;
	clearrow(INVERT,0);
	place(0," <  >  Reload  Home  URL ",at,INVERT);
	for(int i=0;i<room;i++)place(at+i," ",1,0);
	place(at+1,shown+slid,room-1,editing==2&&marked?INVERT:0);
	if(width>=50)place(width-4," Go ",4,INVERT);
	paintrow(0,width);
}
static int offset(int v,int room){return (int)((long)room*share(v)/100)+(short)v*cellw/8;}
static void drawwall(struct box *b,uint *h,int show){
	int n=papered(b),wide=b->cols*cellw,high=b->rows*cellh,line=b->row-top;char path[48];
	if(!n)return;
	struct style *s=styles+b->node;struct picture *p=pictures+n-1;
	if(b==boxes&&s->wallw&&(nodes[b->node].tag==T_body||nodes[b->node].tag==T_html)){line=0;high=view()*cellh;}
	if(b->tight&&s->w!=AUTO&&!share(s->w))wide=least(wide,(short)s->w*cellw/8);
	if((b->tight||s->tiles<(ACROSS|DOWN))&&s->h!=AUTO&&!share(s->h))high=least(high,(short)s->h*cellw/8);
	int above=line<0?-line*cellh:0,v[]={-offset(s->wallx,wide-p->madew),above-offset(s->wally,high-p->madeh),wide,least(high-above,(view()-most(line,0))*cellh),s->tiles,b->under};
	if(v[3]<=0)return;
	*h=mix(mix(mix(*h,n),line),b->col);
	for(int i=0;i<(int)COUNT(v);i++)*h=mix(*h,v[i]);
	if(!show)return;
	picturefile(path,n-1);
	moveto(most(line,0)+1,b->col);emits("\033]tile;");
	for(int i=0;i<(int)COUNT(v);i++){emitn(v[i]);emits(";");}
	emits(path);emits("\007");
}
static void draw(void){
	char path[48];
	toolbar();tallest=0;
	for(int i=0;i<picturecount;i++)tallest=most(tallest,pictures[i].madeh/cellh);
	for(int r=0;r<view();r++){
		compose(top+r);
		paintrow(r+1,width);
	}
	clearrow(0,0);
	char line[256]="";
	if(loading(PAGE_LOAD)){
		append(line,sizeof(line),page==&draft?"receiving ":"loading ");
		for(int i=0;i<JOBS;i++)if(jobs[i].active&&jobs[i].kind==PAGE_LOAD)copystr(scratch,200,jobs[i].url);
		append(line,sizeof(line),scratch);
	}else if(status[0])append(line,sizeof(line),status);
	else if(focus>=0&&items[focus].kind==K_LINK&&items[focus].href>=0){copystr(scratch,200,pool+items[focus].href);append(line,sizeof(line),scratch);}
	else append(line,sizeof(line),title);
	place(0,line,width-1,0);
	paintrow(height-1,width);
	for(int pass=0;graphic&&pass<2;pass++){
		uint h=1;
		if(pass)emits("\033]noimage\007");
		for(int i=0;i<boxcount;i++)drawwall(boxes+i,&h,pass);
		for(int i=0;i<runcount;i++)if(runs[i].kind==R_PICTURE){
			struct run *r=runs+i;struct picture *p=pictures+r->text;
			int first=r->row-top,above=first<0?-first*cellh:0,at=most(first,0),rows=least((view()-at)*cellh,p->madeh-above);
			if(p->ready<1||rows<=0)continue;
			h=mix(mix(mix(mix(mix(h,r->text),above),at),rows),r->col);
			if(!pass)continue;
			picturefile(path,r->text);
			moveto(at+1,r->col);emits("\033]image;");emitn(above);emits(";");emitn(rows);emits(";");emits(path);emits("\007");
		}
		if(h==pictured)break;
		if(pass)pictured=h;
	}
	if(editing==2)moveto(0,clamp(fieldat()+1+caret-slid,0,width-1));
	else if(editing&&focus>=0){
		struct item *t=items+focus;int row=0,col=clamp(caret,0,t->width-3);
		if(t->multi){col=fieldspot(t,caret,&row);row=least(row,t->rows-1);}
		moveto(clamp(t->line+row-top+1,0,height-1),t->col+1+col);
	}
	else moveto(height-1,width-1);
	flush();
}

static void step(int by){
	int i=focus,line;
	editing=0;status[0]=0;
	if(i<0&&itemcount){
		i=by>0?-1:itemcount;
		if(by>0)while(i+1<itemcount&&((line=items[i+1].line)<top))i++;
	}
	for(i+=by;i>=0&&i<itemcount;i+=by)if(items[i].kind!=K_HIDDEN&&items[i].kind!=K_LABEL&&(line=items[i].line)>=0){
		focus=i;
		if(line<top||line>=top+view())scroll(line-view()/2);
		return;
	}
	focus=-1;
}
static void focusaddress(void){
	copystr(address,sizeof(address),visit>=0?visits[visit].url:"");
	editing=2;focus=-1;caret=len(address);marked=caret>0;
}
static void edit(int c){
	char *s=editing==2?address:items[focus].text;
	int n=len(s),select=marked,multi=editing==1&&items[focus].multi;
	int adds=(multi&&(c=='\n'||c=='\r'))||(c>=32&&c!=127&&(c<KEY_UP||c>=KEY_WM_BIND_BASE)),erase=c==8||c==127||c==21||c==KEY_DEL;
	caret=clamp(caret,0,n);marked=0;
	if((c=='\n'||c=='\r')&&!multi){
		int which=editing;
		editing=0;
		if(which==2)open_address(address);
		else submit(focus);
	}else if(c==27)editing=0;
	else if(c=='\t')step(1);
	else if(c==KEY_LEFT)caret=select?0:backward(s,caret);
	else if(c==KEY_RIGHT)caret=select?n:forward(s,caret);
	else if(c==KEY_HOME)caret=0;
	else if(c==KEY_END)caret=n;
	else if(!adds&&!erase)marked=select;
	else{
		int from=caret,to=caret;
		if(select||c==21){from=0;to=n;}
		else if(c==KEY_DEL)to=forward(s,caret);
		else if(erase)from=backward(s,caret);
		else if(editing==2?n+1>=(int)sizeof(address):grow(&items[focus].text,&items[focus].cap,n+2,1)<0)return;
		if(editing==1)s=items[focus].text;
		copybytes(s+from,s+to,n-to+1);n-=to-from;caret=from;
		if(!adds)return;
		for(int i=n;i>=caret;i--)s[i+1]=s[i];
		s[caret++]=c=='\r'?'\n':c;
	}
}
static void click(int col,int row){
	status[0]=0;
	if(row==0){
		int at=fieldat();
		if(col<4)travel(-1);
		else if(col<7)travel(1);
		else if(col>=at&&col<at+fieldroom()){
			if(editing==2){caret=clamp(col-at-1+slid,0,len(address));marked=0;}
			else focusaddress();
		}else if(col>=at){if(editing==2)edit('\n');else reload();}
		else if(col<14)reload();
		else if(col>=15&&col<20)gohome();
		return;
	}
	int line=top+row-1,hit=-1,label=-1;
	editing=0;focus=-1;
	if(row>view()||line>=linecount)return;
	compose(line);
	if(col<width)hit=screen[col].item-1;
	for(int i=0;i<runcount;i++){
		struct run *r=runs+i;
		if(r->kind==R_PICTURE&&r->item&&line>=r->row&&line<r->row+(pictures[r->text].high+cellh-1)/cellh&&col>=r->col&&col<r->col+r->n)hit=r->item-1;
	}
	for(int i=0;hit<0&&col<width&&screen[col].cp!=' '&&i<itemcount;i++)
		if((items[i].kind==K_RADIO||items[i].kind==K_CHECK)&&items[i].line==line&&items[i].col<col)label=i;
	if(hit<0)hit=label;
	if(hit>=0)activate(hit);
}
static void openmenu(int col,int row){
	menu=1;hover=-1;editing=0;
	menux=clamp(col,0,width-MENUW);
	menuy=clamp(row+MENUH>height?row-MENUH+1:row,0,height);
}
static void choose(int i){
	const char *url=visit<0?"":visits[visit].url;
	menu=0;status[0]=0;
	switch(i){
	case 0:travel(-1);break;
	case 1:travel(1);break;
	case 2:reload();break;
	case 3:gohome();break;
	case 4:navigate(OWN "bookmarks",1);break;
	case 5:copystr(status,sizeof(status),mark(url,title[0]?title:url)<0?"cannot save the bookmark":"added to the bookmarks");break;
	case 6:navigate(OWN "settings",1);break;
	}
}
static void menumouse(int button,int press,int col,int row){
	int at=col>menux&&col<menux+MENUW-1&&row>menuy&&row<menuy+MENUH-1?row-menuy-1:-1;
	if(button>=32)hover=at;
	else if(!press){if(button==2&&hover>=0)choose(hover);}
	else if(at>=0&&!button)choose(at);
	else if(button==2)openmenu(col,row);
	else menu=0;
}
static void menukey(int c){
	int n=COUNT(entries);
	if(c==KEY_DOWN)hover=(hover+1)%n;
	else if(c==KEY_UP)hover=hover<1?n-1:hover-1;
	else if((c=='\n'||c=='\r')&&hover>=0)choose(hover);
	else menu=0;
}
static void key(int c){
	if(c==17){quit=1;return;}
	if(menu){menukey(c);return;}
	if(c==12){focusaddress();return;}
	if(editing&&c!=KEY_UP&&c!=KEY_DOWN&&c!=KEY_PGUP&&c!=KEY_PGDN){edit(c);return;}
	switch(c){
	case 'q':quit=1;break;
	case KEY_DOWN:case 'j':scroll(top+1);break;
	case KEY_UP:case 'k':scroll(top-1);break;
	case KEY_PGDN:case ' ':scroll(top+view()-1);break;
	case KEY_PGUP:scroll(top-view()+1);break;
	case KEY_HOME:scroll(0);break;
	case KEY_END:scroll(linecount);break;
	case KEY_LEFT:case 'b':case 8:case 127:travel(-1);break;
	case KEY_RIGHT:case 'f':travel(1);break;
	case '\t':case 'n':step(1);break;
	case 'p':step(-1);break;
	case '\n':case '\r':if(focus>=0)activate(focus);break;
	case 'g':focusaddress();address[0]=caret=marked=0;break;
	case 'e':focusaddress();break;
	case 'h':gohome();break;
	case 'r':reload();break;
	case 's':save();break;
	case 'm':openmenu(0,1);break;
	case 27:cancel();status[0]=0;focus=-1;break;
	}
}
static void repaint(void){
	for(int i=0;i<500;i++)drawn[i]=0;
	pictured=0;dirty=1;
}
static void resize(int rows,int cols){
	int wide=clamp(cols,20,1023),tallest=clamp(rows,4,500);
	told=1;
	if(wide==width&&tallest==height)return;
	width=wide;height=tallest;menu=0;reflow(0);
	repaint();
}
static void sequence(const uchar *s,int n,int f){
	int v[3]={0,0,0},k=0,mouse=n&&s[0]=='<';
	for(int i=mouse;i<n;i++){
		if(s[i]>='0'&&s[i]<='9'&&v[k]<10000)v[k]=v[k]*10+s[i]-'0';
		else if(s[i]==';'&&k<2)k++;
	}
	if(mouse){
		if(v[0]==64||v[0]==65)scroll(top+(v[0]==64?-3:3));
		else if(menu)menumouse(v[0],f=='M',v[1]-1,v[2]-1);
		else if(v[0]==2&&f=='M')openmenu(v[1]-1,v[2]-1);
		else if(v[0]==0&&f=='M')click(v[1]-1,v[2]-1);
	}else if(f=='t'&&v[0]==8)resize(v[1],v[2]);
	else if(f=='t'&&v[0]==6&&v[1]>0&&v[2]>0){cellh=v[1];cellw=v[2];graphic=1;}
	else if(f>='A'&&f<='D')key(f=='A'?KEY_UP:f=='B'?KEY_DOWN:f=='C'?KEY_RIGHT:KEY_LEFT);
	else if(f=='~')key(v[0]==5?KEY_PGUP:v[0]==6?KEY_PGDN:v[0]==1?KEY_HOME:v[0]==4?KEY_END:0);
}
static void feed(void){
	static uchar in[512];static int n;
	int got=read(0,in+n,sizeof(in)-n),i=0;
	if(got<=0){quit=1;return;}
	n+=got;dirty=1;
	while(i<n){
		if(in[i]!=27||(i+1==n&&got==1)){key(in[i++]);continue;}
		if(i+1==n)break;
		if(in[i+1]!='['){key(in[i++]);continue;}
		int k=i+2;
		while(k<n&&(in[k]<0x40||in[k]>0x7e))k++;
		if(k==n&&n-i<64)break;
		if(k<n)sequence(in+i+2,k-i-2,in[k]);
		i=k<n?k+1:n;
	}
	copybytes(in,in+i,n-i);n-=i;
}
static void dump(void){
	for(int r=0;r<linecount;r++){
		int last=width;
		compose(r);
		while(last>0&&screen[last-1].cp==' ')last--;
		for(int i=0;i<last;i++)if(screen[i].cp)emitcp(screen[i].cp);
		emits("\n");
	}
	flush();
}
static int usage(void){put(2,"usage: stray [-d [-w columns]] [URL | words]\n");return 2;}
static void greet(void){
	struct mxwinsize now;
	emits("\033[?9001h\033[?1000h\033[?1006h\033[2J");if(dark)emits("\033[?5h");
	if(S(PTYWIN,0,&now,0)>=0&&now.rows&&now.cols){
		if((graphic=now.xpixels>0)){cellw=now.xpixels/now.cols;cellh=now.ypixels/now.rows;}
		resize(now.rows,now.cols);
	}else emits("\033[18t\033[16t");
	flush();
}
int main(int ac,char **av){
	int i=1,tty=0;struct mxtermios saved,raw;
	for(;i<ac&&av[i][0]=='-';i++){
		if(eq(av[i],"-d"))dumping=1;
		else if(eq(av[i],"-w")&&i+1<ac)width=clamp(integer(av[++i]),20,1023);
		else return usage();
	}
	char path[192];
	if(config("/etc/stray.conf")<0)return 2;
	if(search==engines[1][1]&&pounced())search=engines[0][1];
	if(home&&eq(home,"https://wiby.me/"))home=0;
	if(own(path,sizeof(path),".strayrc")&&config(path)<0)return 2;
	int words=i<ac;
	copystr(address,sizeof(address),words?av[i]:homepage());
	while(++i<ac)if(append(address,sizeof(address)," ")<0||append(address,sizeof(address),av[i])<0)return usage();
	loadcookies();
	start(helpers,!words&&starts(search,POUNCE));
	if(!dumping){
		tty=!S(TTYGET,0,&saved,0);
		if(tty){raw=saved;raw.lflag=0;S(TTYSET,0,&raw,0);}
		signal(SIGWINCH,onmove);
		greet();
		for(int t=0;t<50&&!told;t++){
			if(S(READY,0,RD,0)>0)feed();
			else S(SLEEP,1,0,0);
		}
	}
	open_address(address);
	if(!dumping&&!words){if(searchbox()>=0)activate(searchbox());else focusaddress();copystr(status,sizeof(status),"Type words or an address and press Enter. Right click: menu, Esc: page keys, Ctrl-Q: quit");}
	while(!quit&&!(dumping&&!loading(-1)&&!unstyled()&&!stale)){
		if(moved){moved=0;greet();repaint();reflow(0);}
		background();
		if(stale&&(uint)S(MONOTICKS,0,0,0)-stalesince>=10)reflow(0);
		if(dirty&&!dumping){dirty=0;draw();}
		struct mxpollfd fd[1+HELPERS+MAKERS]={{dumping?-1:0,MPOLLIN,0}};
		for(int k=0;k<HELPERS;k++)fd[1+k]=(struct mxpollfd){helpers[k].queued?helpers[k].fd:-1,MPOLLIN,0};
		for(int k=0;k<MAKERS;k++)fd[1+HELPERS+k]=(struct mxpollfd){makers[k].pid?makers[k].fd:-1,MPOLLIN,0};
		int ready=S(POLL,fd,1+HELPERS+MAKERS,stale?20:moved||(dumping&&!loading(-1))?0:-1);
		if(!ready&&stale)reflow(0);
		if(ready<=0)continue;
		if(fd[0].revents)feed();
		for(int k=0;k<HELPERS;k++)if(helpers[k].queued&&S(READY,helpers[k].fd,RD,0)>0)receive(helpers+k);
		for(int k=0;k<MAKERS;k++)if(makers[k].pid&&fd[1+HELPERS+k].revents)made(makers+k);
	}
	if(dumping)dump();
	else{emits("\033[m\033[?5l\033[?1006l\033[?1000l\033[?9001l\033[2J\033[H");flush();if(tty)S(TTYSET,0,&saved,0);}
	cancel();leave();
	for(int k=0;k<HELPERS;k++)stop(helpers+k);
	return dumping&&page&&!page->status;
}
