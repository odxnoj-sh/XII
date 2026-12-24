#!/usr/bin/env python3
"""Exercise the actual shell lexer and redirection helper against a host fd model."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
src = (ROOT / 'user/sh.c').read_text()
lexer = src[src.index('enum { MANY'):src.index('static int builtin')]
redir = src[src.index('struct redirect {'):src.index('static struct cmd *cmds')]
rt = (ROOT / 'user/rt.c').read_text()
shared = rt[rt.index('int reserve('):rt.index('char *readfile(')]
globs = src[src.index('static struct cmd *cmds'):src.index('static int nextcmd')]
control = src[src.index('static int line(char *s)'):src.index('#define PLEN')]
HARNESS = r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
enum { RD=0, WR=1, CREATE=4, TRUNC=8, APPEND=16 };
static int len(const char *s){return strlen(s);}
static char **env;
#define copybytes memcpy
#define cmp strcmp
@SHARED@
#define S(n,a,b,c) 12
static int slots[8], nopens, lastflags[8], fail;
static int mockopen(const char *s, int flags){
    if(!strcmp(s,"bad"))return -1;
    int fd=0;while(fd<8&&slots[fd]>=0)fd++;
    if(fd==8)return -1;
    lastflags[nopens]=flags;
    slots[fd]=10+nopens++;return fd;
}
static int mockdup(int from,int to){
    if(fail||from<0||from>=8||slots[from]<0||to<0||to>=8)return -1;
    slots[to]=slots[from];return to;
}
static int mockclose(int fd){slots[fd]=-1;return 0;}
#define open mockopen
#define dup mockdup
#define close mockclose
@LEXER@
@REDIR@
struct stat { int unused; };
struct dirent60 { char name[60]; };
static const char *const names[]={".hidden","b.c","a.c","notes"};
static int listed;
#define stat(p,st) ((void)(st),strcmp(p,"gone")?0:-1)
#define readdir(f,d) ((void)(f),listed<4?strcpy((d)->name,names[listed++]),1:(listed=0))
@GLOBS@
static int eq(const char *a,const char *b){return !strcmp(a,b);}
static int ran;
static int pipeline(struct token *t,int n){
    assert(n>0);ran++;
    if(eq(t[0].s,"false"))return 1;
    if(eq(t[0].s,"missing"))return 127;
    return 0;
}
@CONTROL@
static void command(char *s,int e,int rc,int count,int stop){
    status=ran=0;errexit=e;
    assert(line(s)==stop&&status==rc&&ran==count);
}
static void reset(void){for(int i=0;i<8;i++)slots[i]=i<3?i:-1;nopens=fail=0;}
static void check(char *s,int n){int end=0;assert(tokens(&s,&end)==n);assert(!*s);}
int main(void){
    #define t words
    check("echo 2>err 1>>out 0<in",7);
    assert(!strcmp(t[0].s,"echo")&&t[1].op=='>'&&t[1].fd==2&&!strcmp(t[2].s,"err"));
    assert(t[3].op=='A'&&t[3].fd==1&&t[5].op=='<'&&t[5].fd==0);
    check("echo 2 >out",4);assert(!strcmp(t[1].s,"2")&&t[2].fd==1);
    check("echo '2'>out",4);assert(!strcmp(t[1].s,"2")&&t[2].fd==1);
    check("missing 2>&1 | cat",4);assert(t[1].op=='D'&&t[1].fd==2&&t[1].source==1&&t[2].op=='|');
    check("cat <&0",2);assert(t[1].op=='D'&&t[1].fd==0&&t[1].source==0);
    char *bad[]={"echo 9>out","echo 12>out","echo 2>&9","echo 2>&1bad","echo 2>&"};
    for(int i=0;i<5;i++){char *p=bad[i];int end;assert(tokens(&p,&end)==-1);}
    struct cmd c={0};c.nr=2;
    struct redirect r[]={{"out",'>',1,-1},{0,'D',2,1}};
    reset();assert(!redir(&c,r));assert(slots[1]==10&&slots[2]==10&&slots[3]==-1);
    assert(lastflags[0]==(WR|CREATE|TRUNC));
    reset();struct redirect rev[]={r[1],r[0]};assert(!redir(&c,rev));assert(slots[1]==10&&slots[2]==1);
    reset();struct redirect twice[]={r[0],{"next",'A',1,-1}};assert(!redir(&c,twice));assert(nopens==2&&slots[1]==11&&lastflags[1]==(WR|CREATE|APPEND));
    reset();c.nr=1;struct redirect in[]={ {"in",'<',0,-1} };assert(!redir(&c,in));assert(slots[0]==10&&lastflags[0]==RD);
    reset();fail=1;assert(redir(&c,r)==-1&&slots[3]==-1);
    reset();struct redirect badfile[]={ {"bad",'>',2,-1} };assert(redir(&c,badfile)==-1&&slots[2]==2);
    int cflag,iflag;
    char *av[]={"sh","-ec","true",NULL};errexit=0;
    assert(options(3,av,&cflag,&iflag)==2&&cflag&&!iflag&&errexit);
    av[1]="-ce";errexit=0;assert(options(3,av,&cflag,&iflag)==2&&cflag&&errexit);
    av[1]="-c";errexit=0;assert(options(3,av,&cflag,&iflag)==2&&cflag&&!errexit);
    assert(options(2,av,&cflag,&iflag)==-1);
    av[1]="-Z";assert(options(3,av,&cflag,&iflag)==-1);
    char *split[]={"sh","-e","-c","true","name","arg",NULL};errexit=0;
    assert(options(6,split,&cflag,&iflag)==3&&cflag&&errexit);
    char *script[]={"sh","-e","script",NULL};errexit=0;
    assert(options(3,script,&cflag,&iflag)==2&&!cflag&&errexit);
    command("false; true",1,1,1,1);
    command("false; true",0,0,2,0);
    command("false && true; true",1,0,2,0);
    command("false || true; true",1,0,3,0);
    command("true && false; true",1,1,2,1);
    command("true || false; true",1,0,2,0);
    command("missing; true",1,127,1,1);
    command("false\ntrue",1,1,1,1);
    command("false &&\ntrue; true",1,0,2,0);
    command("true # comment\ntrue",1,0,2,0);
    command("true 9>bad",1,2,0,1);
    char *big=malloc(200001);memset(big,'x',200000);big[200000]=0;
    char *copy=big;int end=0;assert(tokens(&copy,&end)==1&&!strcmp(t[0].s,big));
    for(int i=1;i<200000;i+=2)big[i]=' ';
    copy=big;assert(tokens(&copy,&end)==100000&&!strcmp(t[99999].s,"x"));
    memcpy(big,"LONG=",5);assert(!setvar(big)&&!strcmp(environment[0],big));
    for(int i=0;i<300;i++){char v[32];sprintf(v,"V%d=%d",i,i);assert(!setvar(v));}
    assert(nv==301&&!setvar("V7=changed")&&nv==301&&!strcmp(environment[8],"V7=changed")&&!environment[301]&&env==environment);
    assert(setvar("no value")&&setvar("=x")&&nv==301);
    char *globs[]={"*.c '*.c' \\*.c n?tes x* .h*"};end=0;copy=globs[0];
    int words_=tokens(&copy,&end);assert(words_==6);
    reset();for(int i=0;i<words_;i++)assert(!globword(t[i].s));
    const char *want[]={"a.c","b.c","*.c","*.c","notes","x*",".hidden"};
    assert(argcount==7);for(int i=0;i<7;i++)assert(!strcmp(args[i],want[i]));
    puts("Shell words, variables and wildcards of any size PASS (host model)");
    puts("Shell options and errexit control flow PASS (host pipeline model)");
    puts("Shell lexer/redirection actual helpers PASS (host fd model; not QEMU)");
}
'''
with tempfile.TemporaryDirectory() as tmp:
    p = Path(tmp) / 'test.c'
    p.write_text(HARNESS.replace('@LEXER@', lexer).replace('@REDIR@', redir).replace('@CONTROL@', control).replace('@SHARED@', shared).replace('@GLOBS@', globs))
    subprocess.run(['cc', '-std=c99', '-O2', '-fsanitize=undefined', str(p), '-o', str(p.with_suffix(''))], check=True)
    subprocess.run([str(p.with_suffix(''))], check=True)
