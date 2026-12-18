#!/usr/bin/env python3
"""MCC machine-code tests + actual process helper source harness. Not QEMU."""
from pathlib import Path as _Path
import sys as _sys
_sys.path.append(str(_Path(__file__).resolve().parent.parent / "tools"))
import tempfile, subprocess,re
from pathlib import Path
from mxlibc import ROOT, build, invoke
from mxapitest import APIKernel
from mxlibctest import ABI
from mccemu import CPU,sx
class Model(APIKernel):
    def __init__(self,c):
        super().__init__(c);self.mask=0o22;self.modes={};self.files['/d/.hidden']=bytearray();self.ids['/d/.hidden']=103;self.files['/d/z.txt']=bytearray();self.ids['/d/z.txt']=104
    def call(self,c,n,a,b,d):
        if n==ABI['UMASK']:old=self.mask;self.mask=a&0o777;return old
        if n==ABI['OPENMODE']:
            path=self.cstr(c,a);exists=path in self.files
            fd=super().call(c,3,a,b,d)
            if fd>=0 and not exists:self.modes[path]=d&~self.mask
            return fd
        if n==ABI['MKDIRMODE']:
            path=self.cstr(c,a)
            if path in self.dirs or path in self.files:return -1
            self.dirs[path]=200;self.modes[path]=b&~self.mask;return 0
        if n in (14,ABI['FSTAT']):
            path=self.cstr(c,a) if n==14 else self.fds.get(a,[''])[0]
            ret=super().call(c,n,a,b,d)
            if not ret and path in self.modes:c.write(b+4,self.modes[path])
            return ret
        if n==ABI['GETPPID']:return 1
        if n in (ABI['GETPGID'],ABI['GETSID']):return 1
        if n==ABI['WAITX']:
            if sx(a) in (0,-7,77):return 0 if d else -1
            if sx(a)==78:
                if b:c.write(b,42<<8)
                return 78
            if sx(a)==79:
                if b:c.write(b,15)
                return 79
            return -1
        if n==ABI['SIGSEND']:return 0 if (a==77 or a==0 or sx(a)==-7) and b==0 else -1
        return super().call(c,n,a,b,d)
CASES={
'environment':r'''#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>
int main(void){if(strcmp(getenv("HELLO"),"world"))return 1;
if(setenv("HELLO","new",0)||strcmp(getenv("HELLO"),"world"))return 2;
if(setenv("HELLO","new",1)||strcmp(getenv("HELLO"),"new"))return 3;
if(setenv("A","b",1)||strcmp(getenv("A"),"b"))return 4;
if(setenv("","x",1)!=-1||errno!=EINVAL)return 5;
if(unsetenv("HELLO")||getenv("HELLO")||strcmp(getenv("A"),"b"))return 6;
if(clearenv()||environ[0]||getenv("A"))return 7;
if(setenv("Z","q",1)||strcmp(getenv("Z"),"q"))return 8;
char item[]="P=abc";if(putenv(item)||strcmp(getenv("P"),"abc"))return 9;
item[2]=120;if(strcmp(getenv("P"),"xbc")||unsetenv("P"))return 10;
return 42;}''',
'fnmatch':r'''#include <fnmatch.h>
int main(void){if(fnmatch("a*b?c","axxbzc",0))return 1;
if(fnmatch("[a-c][!0-9]","bZ",0))return 2;
if(!fnmatch("a*","a/b",FNM_PATHNAME))return 3;
if(!fnmatch("*",".hidden",FNM_PERIOD))return 4;
if(fnmatch(".*",".hidden",FNM_PERIOD))return 5;
if(fnmatch("a\\*b","a*b",0))return 6;
if(!fnmatch("a?b","a/b",FNM_PATHNAME))return 7;
if(fnmatch("a*/b*","abc/bcd",FNM_PATHNAME))return 8;
if(!fnmatch("a/*","a/.x",FNM_PATHNAME|FNM_PERIOD))return 9;
if(fnmatch("x[","x[",0))return 10;
if(fnmatch("[[:digit:]][[:upper:]]","5A",0))return 11;
if(!fnmatch("[![:alpha:]]","a",0))return 12;
if(fnmatch("[a[:digit:]]","9",0))return 13;
return 42;}''',
'glob':r'''#include <glob.h>
#include <string.h>
int main(void){glob_t g;if(glob("/d/*",0,0,&g))return 1;
if(g.gl_pathc!=3||strcmp(g.gl_pathv[0],"/d/a"))return 2;
if(strcmp(g.gl_pathv[1],"/d/b")||strcmp(g.gl_pathv[2],"/d/z.txt"))return 3;
if(g.gl_pathv[3])return 4;globfree(&g);
g.gl_offs=2;if(glob("/d/*.txt",GLOB_DOOFFS,0,&g))return 5;
if(g.gl_pathc!=1||g.gl_pathv[0]||g.gl_pathv[1])return 6;
if(strcmp(g.gl_pathv[2],"/d/z.txt")||g.gl_pathv[3])return 7;globfree(&g);
if(glob("/d/no*",0,0,&g)!=GLOB_NOMATCH)return 8;
if(glob("/d/no*",GLOB_NOCHECK,0,&g)||strcmp(g.gl_pathv[0],"/d/no*"))return 9;
globfree(&g);
g.gl_offs=1;if(glob("/d/b",GLOB_DOOFFS,0,&g))return 10;
if(glob("/d/*.txt",GLOB_DOOFFS|GLOB_APPEND,0,&g))return 11;
if(g.gl_pathc!=2||g.gl_pathv[0]||strcmp(g.gl_pathv[1],"/d/b")||strcmp(g.gl_pathv[2],"/d/z.txt")||g.gl_pathv[3])return 12;
if(glob("/d/no*",GLOB_DOOFFS|GLOB_APPEND,0,&g)!=GLOB_NOMATCH||g.gl_pathc!=2)return 13;
globfree(&g);return 42;}''',
'fdopen_modes' :r'''#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/stat.h>
#include <string.h>
#include <errno.h>
int main(void){struct stat st;if(umask(077)!=022)return 1;
int f=open("/new",O_CREAT|O_WRONLY|O_EXCL,0666);if(f<0)return 2;
if(fstat(f,&st)||(st.st_mode&0777)!=0600)return 3;
if(open("/new",O_CREAT|O_EXCL|O_WRONLY,0600)>=0)return 4;
if(fcntl(f,F_GETFL)!=O_WRONLY||fdopen(f,"r"))return 5;
FILE*s=fdopen(f,"w");if(!s||fputs("abc",s)||fclose(s))return 6;
if(mkdir("/newdir",0777)||stat("/newdir",&st)||(st.st_mode&0777)!=0700)return 7;
f=open("/new",O_RDONLY);if(f<0)return 8;s=fdopen(f,"r");char b[4];
if(!s||!fgets(b,4,s)||strcmp(b,"abc")||fclose(s))return 9;return 42;}''',
'process_wrappers':r'''#include <sys/wait.h>
#include <signal.h>
#include <unistd.h>
#include <errno.h>
int main(void){int s=999;if(getppid()!=1||getpgrp()!=1||getsid(0)!=1)return 1;
if(waitpid(77,&s,WNOHANG)!=0||s!=999)return 2;
if(waitpid(78,&s,0)!=78||!WIFEXITED(s)||WEXITSTATUS(s)!=42)return 3;
if(waitpid(79,&s,0)!=79||!WIFSIGNALED(s)||WTERMSIG(s)!=15)return 4;
if(waitpid(0,&s,WNOHANG)||waitpid(-7,&s,WNOHANG)||kill(77,0))return 5;
if(kill(0,0)||kill(-7,0)||kill(0,99)!=-1||errno!=EINVAL)return 6;return 42;}'''}
# Include the actual kernel helper bodies in a small host harness.
HARNESS=r'''
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#define NP 8
typedef unsigned int uint;
enum {UNUSED,RUN,BLOCK,ZOMBIE,STOPPED};enum {GETPGID=34,GETSID,SETPGID,SETSID,GETCRED=50,SETCRED,GETGROUPS=61,SETGROUPS,SETEID,GETPRIO=75,SETPRIO,CPUTIME};
#define NGROUPS 16
#include <string.h>
struct proc {int pid,parent,state,status,waitstatus,pgid,sid,didexec,jobevent;uint uid,gid,ruid,rgid,suid,sgid,ngroups,groups[NGROUPS];uint ticks,ticks_hi;unsigned long long child_ticks;int nice,quantum_left;};
struct mxcputime {uint self_lo,self_hi,child_lo,child_hi;};
static struct proc procs[NP],*cur=procs;
static int retry(void){return -99;}static void unproc(int p){(void)p;}
static int valid(uint a,uint b,int c){return 0;}
static void die(struct proc*p,int code){p->status=code;p->state=ZOMBIE;}
static int signal_supported(int sig){return sig>0&&sig<32&&sig!=18&&sig!=19&&sig!=20&&sig!=21&&sig!=22;}
static void signal_queue(struct proc*p,int sig){die(p,128+sig);p->waitstatus=sig;}
@CODE@
int main(void){procs[0]=(struct proc){.pid=1,.pgid=1,.sid=1,.state=RUN};procs[1]=(struct proc){.pid=2,.parent=1,.pgid=1,.sid=1,.state=RUN};procs[2]=(struct proc){.pid=3,.parent=1,.pgid=1,.sid=1,.state=RUN};
assert(sessionop(SETSID,0,0)<0);assert(sigsend(1,15)==-1);assert(sigsend(999,0)==-3);assert(sigsend(1,0)==0);assert(sigsend(0,0)==0);assert(waitchild(2,0,1,1)==0);assert(waitchild(2,0,1,0)==-99);assert(waitchild(0,0,1,1)==0);assert(waitchild(-1,0,1,1)==0);assert(waitchild(-7,0,1,1)<0);
assert(sessionop(SETPGID,3,3)==0);assert(waitchild(-3,0,1,1)==0);procs[2].didexec=1;assert(sessionop(SETPGID,3,1)<0);procs[2].didexec=0;assert(sessionop(SETPGID,3,1)==0);
cur=procs+1;assert(sessionop(SETSID,0,0)==2);assert(sessionop(GETPGID,0,0)==2);assert(sessionop(SETPGID,0,1)<0);assert(sessionop(SETPGID,3,3)<0);assert(sessionop(SETSID,0,0)<0);
cur=procs+2;assert(sessionop(SETPGID,0,2)<0);assert(sessionop(SETPGID,0,3)==0);assert(sessionop(SETSID,0,0)<0);
cur=procs+2;assert(credential(SETCRED,1,200)==0&&credential(SETCRED,0,100)==0);assert(credential(GETCRED,0,0)==100&&credential(GETCRED,1,0)==200);assert(credential(SETCRED,0,0)==-13&&credential(SETCRED,1,0)==-13);assert(sigsend(2,0)==-1&&sigsend(1,9)==-1);cur=procs;assert(credential(SETCRED,0,100)==-13);assert(sigsend(-2,9)==0&&procs[1].waitstatus==9&&procs[1].status==137);assert(sigsend(2,0)<0);assert(waitchild(2,0,1,1)==2);assert(procs[1].state==UNUSED);assert(waitchild(2,0,1,1)<0);puts("kernel process helper harness PASS");}
'''
def main():
    with tempfile.TemporaryDirectory() as t:
        d=Path(t);mcc,crt,lib=build(d)
        for name,src in CASES.items():
            p=d/('test-'+name+'.c');o=d/('test-'+name+'.o');e=d/('test-'+name+'.elf');p.write_text(src)
            invoke(mcc,'-c','-I',ROOT/'libc/include',p,'-o',o);invoke(mcc,'--link',o,crt,lib,'-o',e)
            cpu=CPU(e.read_bytes(),env=[b'HELLO=world']);k=Model(cpu);res=cpu.run(limit=8000000,syscall=k.call);assert res==(42,b''),(name,res);assert not k.fds,(name,k.fds);print(name,'PASS (MCC + syscall model)',flush=True)
        s=(ROOT/'kernel/proc.c').read_text();a=s.index('static int waitchild(');b=s.index('void procinit(',a);x=s[a:b];a=s.index('static struct proc *livepid(');b=s.index('static int dispatch(',a);x+=s[a:b];p=d/'h.c';p.write_text(HARNESS.replace('@CODE@',x));subprocess.run(['cc','-Wno-int-to-pointer-cast',str(p),'-o',str(d/'h')],check=True);subprocess.run([str(d/'h')],check=True)
if __name__=='__main__':main()
