#!/usr/bin/env python3
from pathlib import Path
import subprocess, tempfile
ROOT = Path(__file__).resolve().parent.parent
STUB = r'''
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define main web_main
#include "user/stray.c"
#undef main
static char seen[1<<20];static int seenn,ready,player;
static char wire[1<<20];static int wirein,wireout,forks,burst=1;
static char sent[1<<20],saved[1<<16];static int sentn,savedn,taken,confn,marksn;static char conf[8192],marks[8192];
long sys(int n,syscall_arg a,syscall_arg b,syscall_arg c){
	if(n==WRITE&&a==2)return c;
	if(n==WRITE&&a==101){memcpy(sent+sentn,(char *)b,c);sentn+=c;sent[sentn]=0;return c;}
	if(n==WRITE&&a==60){memcpy(saved+savedn,(char *)b,c);savedn+=c;return c;}
	if(n==OPENMODE){
		if(strstr((char *)a,".strayrc")){confn=0;return 70;}
		if(strstr((char *)a,".straymarks")){assert(c==0600);marksn=0;return 71;}
		assert(c==0600);savedn=0;return 60;
	}
	if(n==OPEN&&!strcmp((char *)a,"/tmp/stray7s0"))return 64;
	if(n==WRITE&&a==64)return c;
	if(n==OPEN&&!strcmp((char *)a,"/tmp/stray7p0")){taken=0;return 65;}
	if(n==READ&&a==65){if(taken++)return 0;memset((char *)b,0,c);return c;}
	if(n==WAIT){*(int *)b=0;return a;}
	if(n==WRITE&&(a==70||a==71)){char *to=a==70?conf:marks;int *n=a==70?&confn:&marksn;memcpy(to+*n,(char *)b,c);to[*n+=c]=0;return c;}
	if(n==READ&&(a==62||a==63)){int all=a==62?confn:marksn,k=all-taken;if(k>(int)c)k=c;memcpy((char *)b,(a==62?conf:marks)+taken,k);taken+=k;return k;}
	if(n==RENAME)return 0;
	if(n==OPEN){taken=0;return !strcmp((char *)a,"/kern/rtc")?50:strstr((char *)a,".straycookies")?61:strstr((char *)a,".strayrc")&&confn?62:strstr((char *)a,".straymarks")&&marksn?63:-1;}
	if(n==READ&&a==50){if(taken)return 0;taken=20;memcpy((char *)b,"2026-12-25 12:00:00\n",20);return 20;}
	if(n==READ&&a==61){int k=savedn-taken;if(k>(int)c)k=c;memcpy((char *)b,saved+taken,k);taken+=k;return k;}
	if(n==WRITE){assert(seenn+c<sizeof(seen));memcpy(seen+seenn,(char *)b,c);seenn+=c;return c;}
	if(n==FORK)return forks?++forks:-1;
	if(n==READY)return wireout<wirein;
	if(n==READ&&a==100){
		int k=1+(burst=burst*7919%104729)%5000;
		if(k>(int)c)k=c;
		if(k>wirein-wireout)k=wirein-wireout;
		memcpy((char *)b,wire+wireout,k);wireout+=k;return k;
	}
	if(n==PIPE){((int *)a)[0]=100;((int *)a)[1]=101;return 0;}
	if(n==GETPID)return 7;
	if(n==STAT&&!strcmp((char *)a,"/usr/local/bin/pounce"))return ready?0:-1;
	if(n==STAT&&!strcmp((char *)a,CATNIP))return player?0:-1;
	if(n==UNLINK||n==CLOSE)return 0;
	return -1;
}
static void render(const char *type,const char *body,int wide){
	char *copyof=malloc(strlen(body)+!*body);
	memcpy(copyof,body,strlen(body));
	width=wide;visit=0;visitcount=1;free(visits[0].url);visits[0].url=duplicate("https://site.test/dir/page.html#mark");
	job=jobs;job->kind=PAGE_LOAD;
	show_page(store("https://site.test/dir/page.html",copyof,strlen(body),type,200,0));
}
static void text(void){seenn=0;dump();seen[seenn]=0;}
static void expect(const char *body,int wide,const char *want){
	render("text/html",body,wide);text();
	if(strcmp(seen,want)){printf("HTML %s\n--- got\n%s--- want\n%s",body,seen,want);exit(1);}
}
static int linkto(const char *want){
	for(int i=0;i<itemcount;i++)if(items[i].kind==K_LINK&&items[i].href>=0&&!strcmp(pool+items[i].href,want))return i;
	return -1;
}
static void frame(const void *data,int n){
	int most=8192;
	for(const char *p=data;n>0;p+=most,n-=most){
		if(most>n)most=n;
		memcpy(wire+wirein,&most,4);memcpy(wire+wirein+4,p,most);wirein+=4+most;
	}
}
static void finished(const char *why){int n=-(int)strlen(why);memcpy(wire+wirein,&n,4);memcpy(wire+wirein+4,why,-n);wirein+=4-n;}
static void arrive(void){while(wireout<wirein)receive(job->by);wirein=wireout=0;}
static void decoded1(int i,int w,int h){
	pictures[i].asked=1;pictures[i].w=w;pictures[i].h=h;hang();
	makers[0]=(struct maker){.pid=1,.index=i,.w=pictures[i].wide,.h=pictures[i].high};made(makers);reflow(0);
}
static void painted(void){repaint();seenn=0;draw();seen[seenn]=0;}
static void films(void){
	expect("<video src=/v.mp4>no</video><video poster=/p.jpg><source src=/v.mpd type=application/dash+xml><source src=/v.webm type=video/webm><source src=/v.mov></video><video><source src=/v.m3u8 type=application/x-mpegurl></video><audio src=/a.ogg></audio>",40,"[video][video][audio]\n");
	assert(linkto("https://site.test/v.mp4")>=0&&linkto("https://site.test/v.webm")>=0&&linkto("https://site.test/a.ogg")>=0&&picturecount==1&&!strcmp(pictures[0].url,"https://site.test/p.jpg"));
	expect("<iframe src=https://www.youtube.com/embed/abc?rel=0></iframe><iframe src=/map></iframe>",40,"[video][frame]\n");
	char words[1000]="";
	while(strlen(words)<900)strcat(words,"many words ");
	static char carrier[2000];
	const char *clip="HTTP/1.1 200 OK\r\nContent-Type: video/mp4\r\nContent-Length: 99999999\r\n\r\n";
	const char *tube="HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n\r\n<script>var ytInitialData = {\"attributedDescription\":{\"content\":\"Words\\nMore\"},\"videoDetails\":{\"playerOverlayVideoDetailsRenderer\":{\"title\":{\"simpleText\":\"A film\"},"
		"\"subtitle\":{\"runs\":[{\"text\":\"Me\"},{\"text\":\"   \"},{\"text\":\"12 views\"}]}}},\"videoId\":\"other\"};</script>";
	static char bytes[9000];
	snprintf(carrier,sizeof(carrier),"HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n\r\n<meta property=og:video:url content=https://a.test/embed/1><meta property=og:video content=https://a.test/f.MP4?x=1><meta property=og:image content=/still.jpg><body class=b><p>%s",words);
	forks=1;navigate("https://a.test/film",1);frame(carrier,strlen(carrier));finished("");arrive();text();
	assert(strstr(seen,"[video]\n\nmany words")&&linkto("https://a.test/f.MP4?x=1")>=0&&picturecount==1&&!strcmp(pictures[0].url,"https://a.test/still.jpg"));
	navigate("https://www.youtube.com/shorts/abc",1);assert(!strcmp(jobs[0].url,"https://www.youtube.com/watch?v=abc"));
	navigate("https://www.youtube.com/watch?v=abc&t=9",1);frame(tube,strlen(tube));finished("");arrive();text();
	assert(strstr(seen,"A film")&&strstr(seen,"[play]")&&strstr(seen,"Me   12 views\n\nWords\nMore")&&linkto("https://www.youtube.com/embed/abc")>=0&&linkto("https://a.test/f.MP4?x=1")<0);
	int at=visit;
	activate(linkto("https://www.youtube.com/embed/abc"));text();assert(visit==at+1&&strstr(seen,"catnip is not installed."));
	navigate("https://a.test/clip",1);frame(clip,strlen(clip));finished("");arrive();text();assert(visit==at+2&&strstr(seen,"cpkg install catnip")&&!moved);
	travel(-2);player=1;
	activate(linkto("https://www.youtube.com/embed/abc"));assert(visit==at&&moved&&!strcmp(title,"A film")&&!loading(-1));
	moved=0;navigate("https://www.youtube-nocookie.com/embed/abc?rel=0",1);assert(visit==at&&moved);
	moved=0;navigate("https://a.test/clip",1);frame(clip,strlen(clip));frame(bytes,sizeof(bytes));
	struct helper *h=job->by;while(h->pid>0&&wireout<wirein)receive(h);
	wirein=wireout=0;assert(visit==at&&moved&&!strcmp(title,"A film")&&!loading(-1));
	moved=0;navigate("https://a.test/small.webm",1);frame(clip,strlen(clip));finished("");arrive();assert(visit==at&&moved);
	moved=0;expect("<video src=/v.mp4></video>",40,"[video]\n");activate(0);assert(moved&&!loading(-1));
	assert(filmed("binary/octet-stream","https://a.test/x.webm#t=3")&&!filmed("binary/octet-stream","https://a.test/x.zip")&&!filmed("text/html","https://a.test/x.mp4")&&!filmed("",".mp4"));
	player=forks=moved=0;for(int i=0;i<HELPERS;i++)helpers[i].pid=0;
	wirein=wireout=0;cancel();while(visitcount>1)drop_visit(visits+--visitcount);
	visit=0;
	puts("films from tags, page facts and YouTube open in catnip and the page comes back: PASS");
}
static void backgrounds(void){
	graphic=1;height=24;visitcount=1;
	render("text/html","<body background=stars.gif text=white><p>on the stars<table><tr><td bgcolor=white>white cell</table>",80);
	assert(boxes[0].node&&boxes[0].rows==24&&!strcmp(pictures[0].url,"https://site.test/dir/stars.gif")&&!canvas);
	decoded1(0,10,20);assert(pictures[0].wide==10&&pictures[0].high==20&&pictures[0].common==0&&canvas==16);
	painted();assert(strstr(seen,"\033]tile;0;0;640;352;3;16;/tmp/stray7p0\007")&&strstr(seen,"38;5;231mon the stars")&&strstr(seen,"\033[48;5;231mwhite cell")&&!strstr(seen,"48;5;16m"));
	textonly=1;reflow(0);assert(!canvas);painted();assert(!strstr(seen,"]tile;"));textonly=0;
	const char *html="HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n\r\n<link rel=stylesheet href=/css/s.css><h1><a href=/home>The Site</a></h1><p class=bar>bar</p><i class=icon></i><i class=mark></i><div class=fit>fit</div>";
	const char *css="HTTP/1.1 200 OK\r\nContent-Type: text/css\r\n\r\nh1 a{display:block;width:80px;height:32px;text-indent:-9999px;background:#fff url('../img/a.gif') no-repeat scroll 0 -40px}"
		".bar{background:red url(../img/a.gif);background-repeat:repeat-x;background-position:right 5px;height:20px}.icon{display:inline-block;width:16px;height:16px;background-image:url(../img/a.gif)}"
		".mark{display:inline-block;width:24px;height:16px;background:white none no-repeat scroll top left}.mark{background-image:url(../img/a.gif);background-position:-4px -8px}"
		".fit{height:64px;background:linear-gradient(#000,#fff),url(b.gif) center/cover no-repeat}";
	forks=1;navigate("https://a.test/dir/page",1);frame(html,strlen(html));finished("");arrive();background();frame(css,strlen(css));finished("");arrive();
	assert(!strcmp(pictures[0].url,"https://a.test/img/a.gif")&&!strcmp(pictures[1].url,"https://a.test/css/b.gif")&&picturecount==3&&eq(pictures[2].url,pictures[1].url));
	text();assert(!strstr(seen,"The Site"));
	decoded1(0,100,200);painted();
	assert(strstr(seen,"\033]tile;0;40;80;32;0;")&&strstr(seen,"\033]tile;-532;-5;632;20;1;")&&strstr(seen,"\033]tile;0;0;16;16;3;")&&strstr(seen,"\033]tile;4;8;24;16;0;"));
	pictures[2].asked=1;pictures[2].w=100;pictures[2].h=100;hang();assert(pictures[2].wide==632&&pictures[2].high==632);
	pictures[0].ready=-1;reflow(0);text();assert(strstr(seen,"The Site"));
	static char tall[30000];int n=sprintf(tall,"<style>i{display:inline-block;width:30000px;height:30000px;background:url(a.gif)}p{height:30000px;background:url(a.gif)}</style>");
	while(n<22000)n+=sprintf(tall+n,"<i></i><p>x");
	render("text/html",tall,80);assert(runcount>1000&&runcount<1<<21&&linecount<1<<21);
	n=sprintf(tall,"<style>div{height:30000px;background:url(a.gif) no-repeat right bottom;background-size:cover}</style><body background=b.gif style='background-position:right 150%%'>");
	while(n<16000)n+=sprintf(tall+n,"<div>x</div>");
	render("text/html",tall,80);decoded1(0,10,10);decoded1(picturecount-1,16000,1);assert(linecount>1<<20);
	char want[64];sprintf(want,"\033]tile;-630;%ld;640;160;3;",linecount*16l-160-(linecount*16l-10)*150/100);
	top=linecount-10;painted();assert(strstr(seen,want)&&strstr(seen,"\033]tile;7368;-15;632;16;0;"));
	for(int i=0;i<HELPERS;i++)helpers[i].pid=0;
	graphic=forks=0;wirein=wireout=0;cancel();
	puts("background pictures, sprites, positions and text on them: PASS");
}
static void fetching(void){
	static char body[60000];
	const char *head="HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n\r\n";
	int n=0;
	while(n<50000)n+=sprintf(body+n,"<p>line %d",n);
	forks=1;height=20;ready=1;
	navigate("pounce://?q=a+cat",1);assert(job->active&&job->by->pid>0&&job->by->pounce&&strstr(sent,"pounce://?q=a+cat\n\n"));
	struct helper *cat=job->by;const char *page1="HTTP/1.0 200 OK\r\nContent-Type: text/html; charset=utf-8\r\n\r\n<a href=pounce://7>read</a> <a href=https://b.test/>b</a>";
	frame(page1,strlen(page1));frame(0,0);memset(wire+wirein,0,4);wirein+=4;arrive();
	assert(linkto("pounce://7")>=0&&linkto("https://b.test/")>=0&&hire("pounce://7",0,1)==cat&&hire("https://b.test/",0,1)!=cat);
	navigate("pounce://7",1);assert(job->by==cat&&forks==2);cancel();ready=0;sentn=0;
	navigate("https://a.test/long",1);assert(job->active&&job->by->pid>0&&!job->by->pounce&&!strcmp(job->by->host,"https://a.test"));
	frame(head,strlen(head));frame(body,20000);arrive();
	int some=linecount;
	assert(page==&draft&&some>1000&&!cached("https://a.test/long",0));
	key(KEY_PGDN);key(KEY_PGDN);int at=top;assert(at>0);
	frame(body+20000,n-20000);finished("");arrive();
	assert(page!=&draft&&!page->cut&&page->n==n&&linecount>some&&top==at&&cached("https://a.test/long",0)==page&&!loading(-1));
	struct helper *first=job->by;
	navigate("https://b.test/cut",1);assert(job->by==first);
	frame(head,strlen(head));frame(body,30000);arrive();finished("connection lost");arrive();
	assert(page->cut&&page->n==30000&&!strcmp(status,"stopped: connection lost")&&!cached("https://b.test/cut",0));
	static const char list[]="<title>x</title><script>var catalog = {\"threads\":{\"12\":{\"file\":\"a.jpg\",\"sub\":\"One\"},\"13\":{\"file\":\"b.jpg\",\"sub\":\"Two\"}}};</script>";
	for(int cut=1;cut<(int)sizeof(list)-1;cut+=7){
		char url[64];sprintf(url,"https://boards.4chan.org/x%d/catalog",cut);
		navigate(url,1);job->next=0;
		frame(head,strlen(head));frame(list,cut);arrive();
		frame(list+cut,sizeof(list)-1-cut);arrive();finished("");arrive();
		text();assert(page==cached(url,0)&&strstr(seen,"One")&&strstr(seen,"Two"));
	}
	navigate("https://a.test/moved",1);
	const char *moved="HTTP/1.1 302 Found\r\nLocation: /long\r\n\r\n";
	frame(moved,strlen(moved));finished("");
	while(wireout<wirein)receive(job->by);
	assert(!strcmp(visits[visit].url,"https://a.test/long")&&job->active&&!strcmp(job->url,"https://a.test/long"));
	cancel();assert(!loading(-1));wirein=wireout=0;
	navigate("https://a.test/none",1);finished("DNS lookup failed");arrive();text();assert(strstr(seen,"DNS lookup failed"));
	const char *styled="HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n\r\n<link rel=stylesheet href=/s.css><p class=x>gone<p>stays";
	const char *css="HTTP/1.1 200 OK\r\nContent-Type: text/css\r\n\r\n.x{display:none}";
	navigate("https://a.test/styled",1);frame(styled,strlen(styled));finished("");arrive();
	text();assert(!strcmp(seen,"gone\n\nstays\n"));
	background();assert(loading(SHEET_LOAD)==1);frame(css,strlen(css));finished("");arrive();
	text();assert(!strcmp(seen,"stays\n"));
	const char *many="HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n\r\n<link rel=stylesheet href=/1.css><link rel=stylesheet href=/2.css><link rel=stylesheet href=//c.test/3.css>"
		"<p class=x>one<p class=y>two<p class=z>three<p>four";
	const char *css2="HTTP/1.1 200 OK\r\nContent-Type: text/css\r\n\r\n.y{display:none}",*css3="HTTP/1.1 200 OK\r\nContent-Type: text/css\r\n\r\n.z{display:none}";
	navigate("https://a.test/many",1);frame(many,strlen(many));finished("");arrive();
	background();assert(loading(SHEET_LOAD)==3&&jobs[0].by==jobs[1].by&&jobs[2].by!=jobs[0].by&&jobs[0].by->queued==2);
	struct helper *two=jobs[0].by,*other=jobs[2].by;
	receive(two);assert(!jobs[0].active&&loading(SHEET_LOAD)==2&&jobs[1].active&&jobs[1].redirects==1&&jobs[1].by->queued==1&&jobs[1].by->pid>0);
	wirein=wireout=0;frame(css2,strlen(css2));finished("");
	while(wireout<wirein)receive(jobs[1].by);
	wirein=wireout=0;frame(css3,strlen(css3));finished("");
	while(wireout<wirein)receive(other);
	wirein=wireout=0;assert(!loading(-1));text();assert(!strcmp(seen,"one\n\nfour\n"));
	const char *base1="HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n\r\n<style>@charset \"x\";@import url('/a.css') screen;.x{display:block}</style><p class=x>x<p class=y>y<p class=z>z";
	const char *import1="HTTP/1.1 200 OK\r\nContent-Type: text/css\r\n\r\n@import \"b.css\" layer(q);.x,.y{display:none}",*import2="HTTP/1.1 200 OK\r\nContent-Type: text/css\r\n\r\n.z{display:none}";
	navigate("https://a.test/imports",1);frame(base1,strlen(base1));finished("");arrive();
	background();assert(loading(SHEET_LOAD)==1&&!strcmp(jobs[0].url,"https://a.test/a.css"));frame(import1,strlen(import1));finished("");arrive();
	background();assert(loading(SHEET_LOAD)==1);frame(import2,strlen(import2));finished("");arrive();
	text();assert(!strcmp(seen,"x\n")&&placecount==3&&!strcmp(sheets[places[0]].url,"https://a.test/b.css"));
	navigate("https://a.test/feed",1);
	const char *rss="HTTP/1.1 200 OK\r\nContent-Type: application/rss+xml\r\n\r\n<?xml version=\"1.0\"?><rss><channel><title>News &amp; more</title><item><title><![CDATA[One <b>1</b>]]></title><link>https://a.test/1</link>"
		"<pubDate>Mon</pubDate><description>&lt;p&gt;first &amp;amp; best&lt;/p&gt;</description></item><item><link>https://a.test/2</link><pubDate>Tue</pubDate><description/></item><item>";
	frame(rss,strlen(rss));finished("");arrive();text();
	assert(strstr(seen,"News & more\n\nOne 1\n\nMon\n\nfirst & best\n")&&strstr(seen,"\nTue\n")&&linkto("https://a.test/1")>=0&&linkto("https://a.test/2")>=0);
	navigate("https://a.test/atom",1);
	const char *atom="HTTP/1.1 200 OK\r\nContent-Type: application/atom+xml\r\n\r\n<feed><title>A</title><entry><link rel=\"self\" href=\"/no\"/><link rel=\"alternate\" href=\"/yes\"/><title>T</title><updated>Wed</updated><content type=\"html\">body</content></entry></feed>";
	frame(atom,strlen(atom));finished("");arrive();text();assert(strstr(seen,"T\n\nWed\n\nbody")&&linkto("https://a.test/yes")>=0&&linkto("https://a.test/no")<0);
	navigate("https://www.youtube.com/results?search_query=a",1);
	const char *tube="HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n\r\n<script>var ytInitialData = {\"a\":[{\"videoRenderer\":{\"videoId\":\"abc\",\"title\":{\"runs\":[{\"text\":\"A \\u003cb\"}]},\"longBylineText\":{\"runs\":[{\"text\":\"Me\"}]},"
		"\"lengthText\":{\"simpleText\":\"1:02\"}}},{\"lockupViewModel\":{\"title\":{\"content\":\"Two\"},\"videoId\":\"def\"}}]};</script>";
	frame(tube,strlen(tube));finished("");arrive();text();
	assert(strstr(seen,"A <b")&&strstr(seen,"Me")&&strstr(seen,"1:02")&&strstr(seen,"Two")&&linkto("https://www.youtube.com/watch?v=abc")>=0&&linkto("https://www.youtube.com/watch?v=def")>=0);
	navigate("https://www.youtube.com/",1);
	const char *front="HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n\r\n<title>YouTube</title><script>var ytInitialData = {\"a\":1};</script><ytd-app></ytd-app>";
	frame(front,strlen(front));finished("");arrive();assert(itemcount==2&&items[0].kind==K_TEXT&&!strcmp(title,"YouTube"));
	navigate("https://a.test/empty",1);
	const char *empty="HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n\r\n<meta property=og:title content=\"Real <title>\"><meta name=description content=\"What it says\"><link rel=alternate type=application/rss+xml href=/feed><div id=app></div>";
	frame(empty,strlen(empty));finished("");arrive();text();
	assert(strstr(seen,"Real <title>")&&strstr(seen,"What it says")&&linkto("https://a.test/feed")>=0);
	reflow(1);text();assert(strstr(strstr(seen,"What it says"),"feed")&&!strstr(strstr(seen,"What it says")+1,"What it says"));
	navigate("https://a.test/app",1);
	const char *app="HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n\r\n<title>App</title><script>go()</script><main style=\"height:100vh\"><div></div></main>";
	frame(app,strlen(app));finished("");arrive();text();
	assert(strstr(seen,"only JavaScript")&&!strcmp(title,"App")&&linkto("https://web.archive.org/web/2015/https://a.test/app")>=0);
	navigate("https://web.archive.org/web/1999/http://a.test/",1);assert(!strcmp(jobs[0].url,"https://web.archive.org/web/1999if_/http://a.test/"));
	navigate("https://web.archive.org/web/1999*/a.test",1);assert(!strcmp(jobs[0].url,"https://web.archive.org/web/1999*/a.test"));
	navigate("https://web.archive.org/web/1999im_/http://a.test/a.gif",1);assert(strstr(jobs[0].url,"/1999im_/"));cancel();
	static uchar gif[140000]="GIF89a";char gifhead[128];
	gif[6]=gif[8]=2;gif[10]=128;gif[19]=0x21;gif[20]=0xf9;gif[21]=4;gif[27]=0x2c;gif[32]=gif[34]=2;gif[37]=2;gif[38]=200;gif[239]=0;
	const char *shown="HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n\r\n<img src=/a.gif width=16 height=22><img src=/b.png width=16 height=22>";
	graphic=1;navigate("https://a.test/moving",1);frame(shown,strlen(shown));finished("");arrive();background();
	assert(loading(PICTURE_LOAD)==2&&jobs[0].by==jobs[1].by);
	frame(gifhead,sprintf(gifhead,"HTTP/1.1 200 OK\r\nContent-Type: image/gif\r\nContent-Length: %d\r\n\r\n",(int)sizeof(gif)));frame(gif,20000);
	struct helper *gifs=jobs[0].by;
	while(wireout<wirein)receive(gifs);
	wirein=wireout=0;
	struct entry *part=cached("https://a.test/a.gif",0);
	assert(part&&part->part&&part->n==20000&&pictures[0].w==2&&loading(PICTURE_LOAD)==1&&jobs[1].redirects==1&&jobs[1].by->queued==1);
	cancel();for(int i=0;i<JOBS;i++)jobs[i].active=0;
	render("text/html","<img src=https://a.test/a.gif width=16 height=22>",80);background();assert(makers[0].pid&&makers[0].index==0);makers[0].pid=0;
	navigate("https://a.test/a.gif",1);assert(loading(PAGE_LOAD)==1);cancel();
	const char *turned="HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n\r\n<img src=/old.gif width=16 height=22>",*turn="HTTP/1.1 302 Found\r\nLocation: //c.test/new.gif\r\n\r\n";
	navigate("https://a.test/turned",1);frame(turned,strlen(turned));finished("");arrive();background();
	frame(turn,strlen(turn));finished("");arrive();assert(loading(PICTURE_LOAD)==1&&!strcmp(jobs[0].url,"https://c.test/new.gif"));
	frame(gifhead,sprintf(gifhead,"HTTP/1.1 200 OK\r\nContent-Type: image/gif\r\n\r\n"));frame(gif,240);finished("");arrive();
	background();assert(makers[0].pid&&!loading(-1));makers[0].pid=0;graphic=0;
	focusaddress();assert(editing==2&&marked);
	for(const char *c="kernel.orgg";*c;c++)key(*c);
	key(8);assert(!strcmp(address,"kernel.org")&&visits[visit].url[8]=='a');
	key(KEY_HOME);for(const char *c="www.";*c;c++)key(*c);
	key(KEY_RIGHT);key(KEY_DEL);key('e');assert(!strcmp(address,"www.kernel.org"));
	key('\n');assert(!editing&&!strcmp(visits[visit].url,"https://www.kernel.org"));
	cancel();
	char local1[]="localhost:8000/a",local2[]="10.0.2.2/b",remote[]="10.example.org";
	open_address(local1);assert(!strcmp(visits[visit].url,"http://localhost:8000/a"));cancel();
	open_address(local2);assert(!strcmp(visits[visit].url,"http://10.0.2.2/b"));cancel();
	open_address(remote);assert(!strcmp(visits[visit].url,"https://10.example.org"));cancel();
	forks=0;for(int i=0;i<HELPERS;i++)helpers[i].pid=0;
	while(visitcount>1)free(visits[--visitcount].url);
	visit=0;width=80;height=24;
}
static void styling(void){
	expect("<style>.d-none{display:none!important}@media (min-width:768px){.d-md-block{display:block!important}}.d-none{display:block}</style>"
		"<div class='d-none d-md-block'>wide</div><div class=d-none>never</div>end",100,"wide\nend\n");
	text();render("text/html","<style>.d-none{display:none!important}@media (min-width:768px){.d-md-block{display:block!important}}</style>"
		"<div class='d-none d-md-block'>wide</div>end",60);text();assert(!strcmp(seen,"end\n"));
	expect("<style>@media (width<=calc(48rem - .02px)){.a{display:none}}@media (width>=48rem) and (hover:hover){.b{display:none}}"
		"@media not print{.c{display:none}}@media print,(max-width:10px){.d{display:none}}@media (400px<=width<=900px){.e{display:none}}</style>"
		"<p class=a>a<p class=b>b<p class=c>c<p class=d>d<p class=e>e",50,"b\n\nd\n");
	expect("<style>.x .y{display:none}#m>.y{text-decoration:underline}.p.q{display:none}.md\\:hide{display:none}.s:not(:focus){clip:rect(0 0 0 0)}"
		".t:hover{display:none}@supports (a:b){.u{display:none}}.v{color:red;&:hover{display:none}}</style>"
		"<div class=x><b><i class=y>no</i></b>1</div><i class=y>2</i><i class=p>3</i><i class='q p'>no</i><i class=md:hide>no</i>"
		"<i class=s>no</i><i class=t>4</i><i class=u>no</i><i class=v>5</i>",60,"1\n2345\n");
	expect("<div style='display:none'><p style='display:block'>no</p></div><p hidden style='font-weight:bold'>no</p>yes",40,"yes\n");
	expect("<style>ul{display:flex;list-style:none}</style><ul><li>one<li>two</ul><div style='display:flex'><div><p>a</p></div><div>b</div></div>"
		"<div style='display:flex;flex-direction:column'><div>c</div><div>d</div></div>",40,"    one  two\n\na  b\nc\nd\n");
	expect("<style>.r{display:flex}</style><section><div class=r><div>1</div><div></div></div></section><section>next</section>"
		"<div class=r><div class=r><i>a</i><div></div></div><div><div></div>b</div></div>",40,"1\nnext\na  b\n");
	expect("<ul><li></li><li><div></div>x</li></ul>",40,"  *\n  * x\n");
	expect("<table><tr><td><div>a</div><td><div>b</div><tr><td>c<td>d</table>",40,"a  b\nc  d\n");
	expect("<div style='text-align:center'><form>x <input name=a size=4><a href=q>l</a></form></div>",21,"     x [____]l\n");
	assert(items[0].col==7);
	expect("<button>dead</button><form action=/a><button type=button>dead</button><button aria-label=Find><svg></svg></button>"
		"<button><div>Go</div><div>on</div></button></form>",60,"dead\ndead[Find][Go on]\n");
}
static void folding(void){
	expect("<details><summary>More</summary><p>inside <a href=x>x</a></p></details>after",40,"[+] More\nafter\n");
	assert(items[0].kind==K_FOLD);activate(0);text();assert(!strcmp(seen,"[-] More\n\ninside x\n\nafter\n"));
	activate(0);text();assert(!strcmp(seen,"[+] More\nafter\n"));
	expect("<details open><summary>a</summary>b<details><summary>c</summary>d</details></details>",40,"[-] a\nb\n[+] c\n");
}
static void sites(void){
	static const char body[]="<script>var catalog = {\"threads\":{\"12\":{\"file\":\"a.jpg\",\"r\":3,\"i\":2,\"lr\":{\"id\":5},\"imgurl\":\"99\",\"sub\":\"Hi \\/po\\/\",\"teaser\":\"it\\u2019s {\\\"x\\\"}\"},"
		"\"7\":{\"r\":0,\"i\":0,\"sub\":\"\",\"teaser\":\"t\"}},\"count\":2};</script>";
	render("text/html","x",60);
	struct entry *e=store("https://boards.4chan.org/po/catalog",duplicate(body),sizeof(body)-1,"text/html",200,0);
	show_page(e);text();
	assert(strstr(seen,"[a.jpg]\nHi /po/\nit's {\"x\"}\n3 replies, 2 pictures\n")&&strstr(seen,"[no picture]\nNo.7\nt\n0 replies, 0 pictures\n"));
	assert(linkto("https://boards.4chan.org/po/thread/12")>=0&&linkto("https://boards.4chan.org/po/thread/7")>=0&&!strcmp(pictures[0].url,"https://i.4cdn.org/po/99s.jpg"));
	static const char list[]="{\"boards\":[{\"board\":\"g\",\"title\":\"Tech\",\"ws_board\":1,\"cooldowns\":{\"a\":1}},{\"board\":\"b\",\"title\":\"A \\u0026 B\",\"ws_board\":0}]}";
	show_page(store(BOARDS,duplicate(list),sizeof(list)-1,"application/json",200,0));text();
	assert(strstr(seen,"  * /g/ - Tech *\n  * /b/ - A & B\n")&&linkto("https://boards.4chan.org/g/")>=0);
	static const char *const broken[]={"{","{\"boards\"","{\"boards\":[{\"board\":\"a","{\"boards\":[{","]"};
	for(unsigned i=0;i<sizeof(broken)/sizeof(*broken);i++)show_page(store(BOARDS,duplicate(broken[i]),strlen(broken[i]),"application/json",200,0));
	for(int n=20;n<(int)sizeof(body)-1;n++){
		char *part=malloc(n);memcpy(part,body,n);
		show_page(store("https://boards.4chan.org/po/catalog",part,n,"text/html",200,0));
	}
}
static void answer_(const char *head,const char *body){frame(head,strlen(head));frame(body,strlen(body));finished("");arrive();}
static int asked(const char *what){return strstr(sent,what)!=0;}
static void go(const char *url){sentn=0;sent[0]=0;typed=1;navigate(url,1);}
#define OK200 "HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n"
static void posting(void){
	static char long_[3001];memset(long_,'k',3000);
	char carrier[8192];
	forks=1;wirein=wireout=0;
	sprintf(carrier,"<form method=post action=/login><input type=hidden name=token value=%s><input name=user value=me><input type=password name=pw>"
		"<textarea name=t>a\nb</textarea><button name=go value=1>In</button></form>",long_);
	go("https://shop.test/start");
	assert(!asked("Cookie"));
	answer_(OK200 "Set-Cookie: sid=abc; Path=/; HttpOnly; Secure\r\nset-cookie: strict=1; SameSite=Strict\r\nSet-Cookie: gone=1; Max-Age=0\r\n"
		"Set-Cookie: wide=2; Domain=.shop.test; Expires=Wed, 21 Oct 2027 07:28:00 GMT\r\nSet-Cookie: bad=1; Domain=other.test\r\nSet-Cookie: tld=1; Domain=test\r\n\r\n",carrier);
	assert(cookiecount==3&&items[1].kind==K_TEXT&&items[2].secret);
	activate(1);key('!');activate(2);for(const char *c="p w";*c;c++)key(*c);
	text();assert(strstr(seen,"[***____")&&!strstr(seen,"p w"));
	activate(3);key('\n');key('c');assert(!strcmp(items[3].text,"a\nb\nc")&&editing==1);editing=0;
	sentn=0;sent[0]=0;activate(2);key('\n');
	assert(asked("https://shop.test/login\nCookie: sid=abc; strict=1; wide=2\nContent-Type: application/x-www-form-urlencoded\nOrigin: https://shop.test\nContent-Length: 3047\n\ntoken=kkk"));
	assert(asked("k&user=me%21&pw=p+w&t=a%0D%0Ab%0D%0Ac&go=1")&&sentn>3000);
	sentn=0;answer_("HTTP/1.1 302 Found\r\nSet-Cookie: sid=new; Path=/; Secure\r\nLocation: /home\r\n\r\n","");
	assert(asked("https://shop.test/home\nCookie: strict=1; wide=2; sid=new\n\n")&&!visits[visit].post);
	answer_(OK200 "\r\n","<form method=post action=/say enctype=multipart/form-data><input name='a\"b' value=v><input type=submit value=S></form>");
	sentn=0;activate(1);
	assert(asked("Content-Type: multipart/form-data; boundary=XIIform7gQ2mZ1xK9\n")&&asked("\n\n--XIIform7gQ2mZ1xK9\r\nContent-Disposition: form-data; name=\"ab\"\r\n\r\nv\r\n--XIIform7gQ2mZ1xK9--\r\n"));
	answer_(OK200 "\r\n","said");
	int posted=visit;assert(visits[posted].post);
	reload();assert(!loading(-1)&&strstr(status,"again"));
	sentn=0;reload();assert(loading(PAGE_LOAD)&&asked("form-data; name"));answer_(OK200 "\r\n","said twice");
	travel(-1);assert(visit==posted-1);cancel();
	sentn=0;travel(1);assert(!loading(-1)&&!sentn);text();assert(!strcmp(seen,"said twice\n"));
	go("https://evil.test/");assert(!asked("Cookie"));
	answer_(OK200 "\r\n","<a href=https://shop.test/x>x</a><form method=post action=https://shop.test/pay><button>b</button></form><form method=post action=http://evil.test/y><button>c</button></form>");
	sentn=0;activate(0);assert(asked("Cookie: wide=2; sid=new\n"));cancel();travel(-1);cancel();wirein=wireout=0;
	sentn=0;activate(1);assert(asked("https://shop.test/pay\nContent-Type"));cancel();travel(-1);cancel();
	sentn=0;activate(2);assert(!sentn&&strstr(status,"HTTPS to HTTP"));
	go("http://shop.test/");assert(asked("Cookie: strict=1; wide=2\n"));cancel();
	go("https://a.shop.test/");assert(asked("Cookie: wide=2\n"));cancel();
	go("https://myshop.test/");assert(!asked("Cookie"));cancel();
	while(cookiecount)forget(0);
	loadcookies();assert(cookiecount==1&&!strcmp(cookies->name,"wide")&&!cookies->exact&&!strcmp(cookies->value,"2"));
	char c1[]="n=v; Path=/a/b",c2[]="a\tb=1",c3[]="=x",c4[]="uk=1; Domain=co.uk",c5[]="ok=1; Domain=site.co.uk; Expires=Sun, 06-Nov-94 08:49:37 GMT";
	setcookie(c1,"https://p.test/");setcookie(c2,"https://p.test/");setcookie(c3,"https://p.test/");setcookie(c4,"https://site.co.uk/");setcookie(c5,"https://site.co.uk/");
	assert(cookiecount==2);
	go("https://p.test/a/b/c");assert(asked("Cookie: n=v\n"));cancel();go("https://p.test/a/bc");assert(!asked("Cookie"));cancel();
	int day[3]={7,28,0};assert(seconds(2015,10,21,day)==1445412480&&seconds(2000,2,29,day)==951809280&&seconds(1970,1,1,day)==26880);
	while(cookiecount)forget(0);
	savedn=0;forks=0;for(int i=0;i<HELPERS;i++)helpers[i].pid=0;
	wirein=wireout=0;while(visitcount>1)drop_visit(visits+--visitcount);
	visit=0;
}
int main(void){
	expect("<p>one two three four five six",20,"one two three four\nfive six\n");
	expect("<h1>Title</h1><p>a<p>b</p>c",40,"Title\n\na\n\nb\n\nc\n");
	expect("<style>.g{display:grid;grid-template-columns:[a] 40px [b c-start] 1fr [c-end];column-gap:8px}.x{grid-column:c}.y{grid-column:a}</style><div class=g><p class=x>text<p class=y>left<p class=x>more</div>",40,"           text\nleft       more\n");
	expect("<style>.g{display:grid;grid-template-columns:80px minmax(0,1fr);column-gap:8px}</style><div class=g><p>menu<pre>aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa</pre></div>",30,"menu       aaaaaaaaaaaaaaaaaa\n           aaaaaaaaaaaaaaaaaa\n           aaaaaaaaaaaaaaaaaa\n");
	expect("<style>.g{display:grid;grid-template-areas:\"l r\" \"f f\";column-gap:8px}.l{grid-area:l}.r{grid-area:r}.f{grid-area:f}</style><div class=g><p class=f>foot<p class=r>right<p class=l>left</div>",30,"left           right\nfoot\n");
	expect("<style>.g{display:grid;grid-template-columns:repeat(3,80px) 160px;column-gap:8px}.a{grid-column:1/3}.b{grid-column:4}</style><div class=g><p class=a>one two three four<p class=b>right</div>",34,"one two three   right\nfour\n");
	expect("<style>.a{float:left;width:100%}.b{margin-right:120px}.c{float:left;width:80px;margin-left:-80px}</style><div class=a><div class=b>one two three four five six</div></div><div class=c>side</div>",40,"one two three four five       side\nsix\n");
	expect("<style>.f{float:left;width:80px}</style><p class=f>menu<table><tr><td>cell<td>next</table>",40,"menu      cell  next\n");
	expect("<style>.n{position:absolute;left:0;top:0;width:80px}</style><div class=n>nav<br>two</div><p>body text goes here",40,"nav        body text goes here\ntwo\n");
	expect("<style>@media (min-width:1px){.m{.x &{display:none}& b{display:none}> i{display:none}.c,.d{display:none}@media (min-width:1px){u{display:none}}}}</style><div class=m>keep<b>1</b><i>2</i><span class=c>3</span><span class=d>4</span><u>5</u></div><p class=x><span class=m>6</span>end",40,"keep\n\nend\n");
	expect("<p style=\"color:red{display:none\">shown",40,"shown\n");
	expect("<style>.a{text-align:center}.r{float:right}</style><div class=a>middle <span class=r>right</span></div><p>x",40,"             middle               right\n\nx\n");
	expect("<details><summary>more</summary>hidden</details>x",40,"[+] more\nx\n");
	expect("<style>.p{display:flex;justify-content:space-between}</style><div class=p><b>left</b><i>right</i></div>",30,"left                    right\n");
	expect("<p><span style=display:inline-block>a<br>b</span> c <span style=display:inline-block>d</span>",40,"a\nb c d\n");
	expect("<ul><li>x<li>y<ul><li>z</ul></ul><ol start=9><li>p<li>q</ol>",40,"  * x\n  * y\n      * z\n\n 9. p\n10. q\n");
	expect("a &amp; b &lt;c&gt; &copy;&#65;&#x42;&nbsp;&bogus; caf\xc3\xa9 caf\xe9",60,"a & b <c> \xc2\xa9""AB &bogus; caf\xc3\xa9 caf\xc3\xa9\n");
	expect("\xe2\x80\x9cq\xe2\x80\x9d &mdash; &hellip;&#146;",40,"\"q\" -- ...'\n");
	expect("<pre>a  b\n\tc</pre>d",40,"a  b\n        c\n\nd\n");
	expect("<center>mid</center><div align=right>end</div>",21,"        mid\n                 end\n");
	expect("<style>.gone{display:none} #x{text-align:center}/*c*/ @media print{p{display:none}} nav a{display:none}</style>"
		"<p class='k gone'>no<p>yes<nav><a href=q>nav</a></nav><div id=x>ab</div>",20,"yes\n\n        ab\n");
	expect("<div style='display:none'>no<b>no</b></div><div style=\"display:inline\">a</div> <span hidden>b</span>c",20,"a c\n");
	expect("<script>if(a<b)document.write('<p>x')</script><!-- <p>no --><noscript>plain</noscript>",40,"plain\n");
	expect("<table><tr><td>a<td>b<tr><th>c</th><td>d</table>",40,"a  b\nc  d\n");
	expect("<ul><li><div>in</div><p>next<li><p>two</ul>",40,"  * in\n\n    next\n\n  * two\n");
	expect("one two three [<a href=q>four</a>] <b>f</b>ive",20,"one two three\n[four] five\n");
	expect("<head><title>T &amp; U</title><p>no head close",40,"no head close\n");
	assert(!strcmp(title,"T & U"));
	expect("<p>x</b></i></div>y<b>z",40,"xyz\n");
	expect("averyveryverylongwordindeed",20,"averyveryverylongwo\nrdindeed\n");
	expect("",20,"");expect("<",20,"<\n");expect("<a href=",20,"");expect("<!--",20,"");expect("&#",20,"&#\n");
	expect("<a href=../up?q=1#f>u</a> <a href='//other.test/z'>o</a> <a href='a b'>s</a> <a href=mailto:x>m</a> <a href=#in>i</a>",60,"u o s m i\n");
	assert(linkto("https://site.test/up?q=1#f")>=0&&linkto("https://other.test/z")>=0&&linkto("https://site.test/dir/a%20b")>=0&&linkto("#in")>=0);
	expect("<form action=/s><input name=q value='a b'><input type=hidden name=h value=&amp;><input type=checkbox name=c checked>"
		"<input type=radio name=r value=1><input type=radio name=r value=2 checked><select name=o><option value=v1>one<option selected>two</select>"
		"<input type=submit name=go value=Find></form>",100,"[a b_____________________][x]( )(*)< two >[ Find ]\n");
	int find_=itemcount-1;
	activate(3);assert(items[3].checked&&!items[4].checked);
	activate(5);assert(items[5].checked==0);
	strcpy(items[0].text,"x&y z");layout(1);assert(!strcmp(items[0].text,"x&y z")&&items[3].checked);
	activate(find_);assert(!strcmp(visits[visit].url,"https://site.test/s?q=x%26y+z&h=%26&c=on&r=1&o=v1&go=Find"));
	while(visitcount>1)free(visits[--visitcount].url);
	styling();folding();sites();
	render("text/html","top<br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><a name=mark>here</a><br><br><br>"
		"<br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br>end",40);
	assert(top==25);
	render("text/plain; charset=iso-8859-1","a\n <b>\xe9",40);text();assert(!strcmp(seen,"a\n <b>\xc3\xa9\n"));
	render("text/html; charset=iso-8859-1","<title>\xe9</title><img src=x alt=\xe9>",40);text();
	assert(!strcmp(title,"\xc3\xa9")&&strstr(seen,"\xc3\xa9")&&!strstr(seen,"\xc3\x83"));
	place(0,title,2,0);assert(screen[0].cp==0xe9);
	render("application/pdf","x",40);text();assert(strstr(seen,"Press s to save"));
	backgrounds();
	films();
	fetching();
	posting();
	render("text/html","x",40);
	char address1[]="rio window system",address2[]="kernel.org";
	open_address(address1);assert(!strcmp(visits[visit].url,"https://wiby.me/?q=rio+window+system"));
	open_address(address2);assert(!strcmp(visits[visit].url,"https://kernel.org"));
	travel(-1);assert(visit==1);travel(-5);assert(visit==1);
	for(int i=0;i<200;i++){char u[64];snprintf(u,sizeof(u),"https://h.test/%d",i);navigate(u,1);}
	assert(visitcount==HISTORY&&visit==HISTORY-1);
	for(int i=0;i<400;i++){char *b=malloc(65536);char u[64];snprintf(u,sizeof(u),"https://c.test/%d",i);assert(store(u,b,65536,"text/html",200,0));}
	int bytes=0;for(int i=0;i<CACHE;i++)bytes+=cache[i].n;assert(bytes<=CACHEBYTES+65536);
	unsigned seed=1;
	for(int round=0;round<4000;round++){
		static const char *const bits[]={"<","</",">","<p","<td>","<table>","</table>","<select name=a>","<option","</select>","<ul><li>","</ul>","<form action=x>","<input type=","checkbox ","\"","'","=","&#x","&amp",";","<style>","{display:none}",".a","@media (","calc(9rem","width>=","){","!important}",".b>.a{display:none","/*","<details>","<summary>","style=display:flex ","</style>","<img src=a.png alt=b>","<textarea>","<!--","-->"," ","word","\xe2\x80","\xff","<center>","<pre>","\n","\t","<a href=b>","<button>","<br>","<hr>","<title>"};
		char body[4096]="";
		for(int i=0;i<60;i++){seed=seed*1103515245+12345;strcat(body,bits[(seed>>16)%(sizeof(bits)/sizeof(*bits))]);}
		render("text/html",body,20+round%90);text();
	}
	for(int i=0;i<2;i++){
		int n=1<<19;
		char *deep=malloc(n+64),*p=deep+sprintf(deep,i?"<style>@media (min-width:":"<style>@media ");
		while(p<deep+n){if(i)p+=sprintf(p,"calc(");else *p++='(';}
		strcpy(p,"{b{color:red}}</style>ok");
		render("text/html",deep,60);text();assert(!strcmp(seen,"ok\n"));free(deep);
	}
	assert(!setting("search","brave")&&!setting("home","https://a.test/"));
	char words1[]="cats";open_address(words1);assert(!strcmp(visits[visit].url,"https://search.brave.com/search?q=cats"));
	assert(!setting("search","https://b.test/?w="));
	char words2[]="cats";open_address(words2);assert(!strcmp(visits[visit].url,"https://b.test/?w=cats"));
	assert(!setting("search","pounce")&&!strcmp(engine(),"pounce"));
	char words3[]="two cats";open_address(words3);assert(!strcmp(visits[visit].url,"pounce://?q=two+cats"));
	text();assert(strstr(seen,"cpkg install pounce"));
	assert(setting("search","nonsense")<0&&setting("home","wiby")<0&&setting("colour","https://a.test/")<0&&!setting("search","wiby"));
	strcpy(conf,"# mine\nsearch = brave\n");confn=strlen(conf);
	navigate("https://a.test/before",1);
	navigate("stray://settings",1);text();assert(strstr(seen,"Search engine")&&strstr(seen,"(*) wiby")&&strstr(seen,"(*) light"));
	int was=visit;
	navigate("stray://settings?theme=dark&underline=all&pictures=off&cookies=on&search=duckduckgo&home=https%3A%2F%2Fb.test%2F%23x",1);
	assert(visit==was&&!strcmp(visits[visit].url,"stray://settings")&&dark&&underlined&&textonly&&!nocookies&&!strcmp(engine(),"duckduckgo")&&!strcmp(home,"https://b.test/#x")&&!strcmp(status,"saved"));
	assert(!strcmp(conf,"# mine\ntheme = dark\ncolours = on\nunderline = all\npictures = off\ncookies = on\nsearch = duckduckgo\nhome = https://b.test/#x\n"));
	assert(!config("/home/test/.strayrc"));
	navigate("stray://settings?home=a%0Ab&theme=light",1);assert(strstr(conf,"b.test/#x"));
	navigate("stray://settings?home=nonsense",1);assert(!strncmp(status,"not saved",9)&&!strcmp(home,"https://b.test/#x"));
	navigate("stray://settings?theme=light&underline=some&pictures=on",1);assert(!dark&&!underlined&&!textonly);
	navigate("stray://settings?search=brave&home=",1);assert(!strcmp(homepage(),"stray://home")&&!strstr(conf,"home"));
	navigate("stray://settings?home=stray%3A%2F%2Fhome",1);assert(!home&&!strcmp(status,"saved")&&!strstr(conf,"home"));
	key('h');text();assert(strstr(seen,"stray(12)")&&strstr(seen,"find:")&&strstr(seen,"God told me")&&!strstr(seen,"brave")&&editing==1);
	for(const char *c="two cats";*c;c++)key(*c);
	key('\n');assert(!strcmp(visits[visit].url,"https://search.brave.com/search?q=two+cats")&&!strcmp(visits[visit-1].url,"stray://home"));
	setting("search","pounce");key('h');text();assert(strstr(seen,"pounce! [")&&!strstr(seen,"find:"));key(27);setting("search","brave");
	key('h');for(const char *c="kernel.org";*c;c++)key(*c);
	key('\n');assert(!strcmp(visits[visit].url,"https://kernel.org"));
	navigate("stray://settings?search=duckduckgo&home=",1);key('h');assert(!strcmp(homepage(),"stray://home"));
	navigate("stray://settings?search=wiby&home=https%3A%2F%2Fxii.nya.je%2F",1);assert(!strcmp(homepage(),"https://xii.nya.je/")&&strstr(conf,"home = https://xii.nya.je/\n"));
	assert(!setting("home","")&&!setting("search","https://b.test/find?w=")&&!strcmp(homepage(),"stray://home")&&!setting("search","wiby"));
	render("text/html","<title>A <b>\"q\"</title><a href=\"stray://settings?home=https://evil.test/\">x</a><a href=/ok>y</a><a href=POUNCE://about>p</a><form action=\"STRAY://settings\"><input type=submit value=z></form>",40);
	assert(itemcount==2&&!strcmp(pool+items[0].href,"https://site.test/ok")&&forms[0].action<0);
	render("text/html","<form><input type=radio name=r value=1> one <input type=radio name=r value=2> two",40);
	click(5,1);assert(items[0].checked&&!items[1].checked);click(12,1);assert(!items[0].checked&&items[1].checked);click(30,1);assert(items[1].checked);
	free(visits[visit].url);visits[visit].url=duplicate("https://a.test/?a=1&b=2");
	openmenu(5,5);assert(menu&&menux==5&&menuy==5);draw();
	sequence((const uchar *)"<34;8;12",8,'M');assert(hover==5);sequence((const uchar *)"<2;8;12",7,'m');
	assert(!menu&&strstr(status,"added")&&strstr(marks,"https://a.test/?a=1&b=2 "));
	mark("https://a.test/?a=1&b=2","again");mark("https://c.test/","two <i>");assert(marksn&&!strstr(marks,"again"));
	navigate("stray://bookmarks",1);text();assert(strstr(seen,"two <i> [remove]")&&!strcmp(pool+items[0].href,"https://a.test/?a=1&b=2"));
	activate(1);text();assert(!strcmp(visits[visit].url,"stray://bookmarks")&&!strstr(marks,"a.test")&&strstr(marks,"c.test"));
	width=60;height=24;openmenu(59,23);assert(menux+MENUW==60&&menuy+MENUH==24);
	key(KEY_UP);assert(hover==COUNT(entries)-1);key('\n');assert(!menu&&!strcmp(visits[visit].url,"stray://settings"));
	sequence((const uchar *)"<2;3;3",6,'M');assert(menu);sequence((const uchar *)"<2;3;3",6,'m');assert(menu);sequence((const uchar *)"<0;50;20",8,'M');assert(!menu);
	key('m');key(27);assert(!menu&&!quit);
	puts("the menu, settings and bookmarks: PASS");
	puts("browser HTML, CSS, entities, forms, POST, cookies, folds, 4chan lists, links, history, cache, address bar, search engines, partial and malformed input: PASS");
	return 0;
}
'''
if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as t:
        src = Path(t) / 'stray.c'
        src.write_text(STUB)
        exe = Path(t) / 'straytest'
        subprocess.run(['gcc', '-g', '-O1', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-fno-builtin', '-I' + str(ROOT / 'tests/host'), '-w',
                        '-I' + str(ROOT), str(src), str(ROOT / 'user/rt.c'), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True, env={'ASAN_OPTIONS': 'detect_leaks=0', 'HOME': '/home/test'})
