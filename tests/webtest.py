#!/usr/bin/env python3
from pathlib import Path
import subprocess, tempfile
ROOT = Path(__file__).resolve().parent.parent
STUB = r'''
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define main web_main
#include "user/web.c"
#undef main
int atoi(const char *);
static char seen[1<<20];static int seenn;
int len(const char *s){return strlen(s);}
int eq(const char *a,const char *b){return !strcmp(a,b);}
int put(int f,const char *s){(void)f;(void)s;return 0;}
int send(int f,const void *s,int n){(void)f;assert(seenn+n<(int)sizeof(seen));memcpy(seen+seenn,s,n);seenn+=n;return 0;}
int integer(const char *s){return atoi(s);}
long sys(int n,syscall_arg a,syscall_arg b,syscall_arg c){
	(void)b;(void)c;
	if(n==FORK)return -1;
	if(n==PIPE){((int *)a)[0]=100;((int *)a)[1]=101;return 0;}
	if(n==GETPID)return 7;
	if(n==UNLINK||n==CLOSE)return 0;
	return -1;
}
static void render(const char *type,const char *body,int wide){
	char *copyof=malloc(strlen(body)+!*body);
	memcpy(copyof,body,strlen(body));
	width=wide;visit=0;visitcount=1;free(visits[0].url);visits[0].url=duplicate("https://site.test/dir/page.html#mark");
	job.kind=PAGE_LOAD;
	show_page(store("https://site.test/dir/page.html",copyof,strlen(body),type,200));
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
int main(void){
	expect("<p>one two three four five six",20,"one two three four\nfive six\n");
	expect("<h1>Title</h1><p>a<p>b</p>c",40,"Title\n\na\n\nb\n\nc\n");
	expect("<ul><li>x<li>y<ul><li>z</ul></ul><ol start=9><li>p<li>q</ol>",40,"  * x\n  * y\n      * z\n\n 9. p\n10. q\n");
	expect("a &amp; b &lt;c&gt; &copy;&#65;&#x42;&nbsp;&bogus; caf\xc3\xa9 caf\xe9",60,"a & b <c> \xc2\xa9""AB &bogus; caf\xc3\xa9 caf\xc3\xa9\n");
	expect("\xe2\x80\x9cq\xe2\x80\x9d &mdash; &hellip;&#146;",40,"\"q\" -- ...'\n");
	expect("<pre>a  b\n\tc</pre>d",40,"a  b\n        c\n\nd\n");
	expect("<center>mid</center><div align=right>end</div>",21,"        mid\n                 end\n");
	expect("<style>.gone{display:none} #x{text-align:center}/*c*/ @media print{p{display:none}} nav a{display:none}</style>"
		"<p class='k gone'>no<p>yes<nav><a href=q>nav</a></nav><div id=x>ab</div>",20,"yes\nnav\n        ab\n");
	expect("<div style='display:none'>no<b>no</b></div><div style=\"display:inline\">a</div> <span hidden>b</span>c",20,"a c\n");
	expect("<script>if(a<b)document.write('<p>x')</script><!-- <p>no --><noscript>plain</noscript>",40,"plain\n");
	expect("<table><tr><td>a<td>b<tr><th>c</th><td>d</table>",40,"a  b\nc  d\n");
	expect("<ul><li><div>in</div><p>next<li><p>two</ul>",40,"  * in\n\n    next\n  * two\n");
	expect("one two three [<a href=q>four</a>] <b>f</b>ive",20,"one two three\n[four] five\n");
	expect("<head><title>T &amp; U</title><p>no head close",40,"no head close\n");
	assert(!strcmp(title,"T & U"));
	expect("<p>x</b></i></div>y<b>z",40,"xyz\n");
	expect("averyveryverylongwordindeed",20,"averyveryverylongwo\nrdindeed\n");
	expect("",20,"\n");expect("<",20,"<\n");expect("<a href=",20,"\n");expect("<!--",20,"\n");expect("&#",20,"&#\n");
	expect("<a href=../up?q=1#f>u</a> <a href='//other.test/z'>o</a> <a href='a b'>s</a> <a href=mailto:x>m</a> <a href=#in>i</a>",60,"u o s m i\n");
	assert(linkto("https://site.test/up?q=1")>=0&&linkto("https://other.test/z")>=0&&linkto("https://site.test/dir/a%20b")>=0&&linkto("#in")>=0);
	expect("<form action=/s><input name=q value='a b'><input type=hidden name=h value=&amp;><input type=checkbox name=c checked>"
		"<input type=radio name=r value=1><input type=radio name=r value=2 checked><select name=o><option value=v1>one<option selected>two</select>"
		"<input type=submit name=go value=Find></form>",100,"[a b_____________________][x]( )(*)< two >[ Find ]\n");
	int find_=itemcount-1;
	activate(3);assert(items[3].checked&&!items[4].checked);
	activate(5);assert(items[5].checked==0);
	set(items[0].text,256,"x&y z");layout(1);assert(!strcmp(items[0].text,"x&y z")&&items[3].checked);
	activate(find_);assert(!strcmp(visits[visit].url,"https://site.test/s?q=x%26y+z&h=%26&c=on&r=1&o=v1&go=Find"));
	while(visitcount>1)free(visits[--visitcount].url);
	expect("<form method=post action=/p><button>Go</button></form>",40,"[Go]\n");
	activate(0);assert(visitcount==1&&strstr(status,"POST"));
	render("text/html","top<br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><a name=mark>here</a><br><br><br>"
		"<br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br><br>end",40);
	assert(top==25);
	render("text/plain; charset=iso-8859-1","a\n <b>\xe9",40);text();assert(!strcmp(seen,"a\n <b>\xc3\xa9\n"));
	render("application/pdf","x",40);text();assert(strstr(seen,"Press s to save"));
	char address1[]="rio window system",address2[]="kernel.org";
	open_address(address1);assert(!strcmp(visits[visit].url,"https://wiby.me/?q=rio+window+system"));
	open_address(address2);assert(!strcmp(visits[visit].url,"https://kernel.org"));
	travel(-1);assert(visit==1);travel(-5);assert(visit==1);
	for(int i=0;i<200;i++){char u[64];snprintf(u,sizeof(u),"https://h.test/%d",i);navigate(u,1);}
	assert(visitcount==HISTORY&&visit==HISTORY-1);
	for(int i=0;i<400;i++){char *b=malloc(65536);char u[64];snprintf(u,sizeof(u),"https://c.test/%d",i);assert(store(u,b,65536,"text/html",200));}
	int bytes=0;for(int i=0;i<CACHE;i++)bytes+=cache[i].n;assert(bytes<=CACHEBYTES+65536);
	unsigned seed=1;
	for(int round=0;round<4000;round++){
		static const char *const bits[]={"<","</",">","<p","<td>","<table>","</table>","<select name=a>","<option","</select>","<ul><li>","</ul>","<form action=x>","<input type=","checkbox ","\"","'","=","&#x","&amp",";","<style>","{display:none}",".a","</style>","<img src=a.png alt=b>","<textarea>","<!--","-->"," ","word","\xe2\x80","\xff","<center>","<pre>","\n","\t","<a href=b>","<button>","<br>","<hr>","<title>"};
		char body[2048]="";
		for(int i=0;i<60;i++){seed=seed*1103515245+12345;strcat(body,bits[(seed>>16)%(sizeof(bits)/sizeof(*bits))]);}
		render("text/html",body,20+round%90);text();
	}
	puts("browser HTML, CSS, entities, forms, links, history, cache and malformed input: PASS");
	return 0;
}
'''
if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as t:
        src = Path(t) / 'web.c'
        src.write_text(STUB)
        exe = Path(t) / 'webtest'
        subprocess.run(['gcc', '-g', '-O1', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-fno-builtin', '-DXII_AMD64', '-w',
                        '-I' + str(ROOT), str(src), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True, env={'ASAN_OPTIONS': 'detect_leaks=0'})
