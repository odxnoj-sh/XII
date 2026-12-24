#!/usr/bin/env python3
"""Real console line discipline helper with simulated input; KCC termios wrapper model."""
from pathlib import Path as _Path
import sys as _sys
_sys.path.append(str(_Path(__file__).resolve().parent.parent / "tools"))
import tempfile,subprocess
from pathlib import Path
from mxlibc import ROOT,build,invoke
from mxlibctest import Kernel,ABI
from kccemu import CPU
HARNESS=r'''
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "abi.h"
#define NF 8
#define TCANON 1u
#define TECHO 2u
#define TSIG 4u
#define NP 4
#define ZOMBIE 3
struct act {uint handler;};struct proc {int pid,sid,pgid,state,fd[NF];uint sigmask;struct act sigaction[32];};
struct proc procs[NP],*cur=procs;
struct file {int node;};static struct file files[8];static int cons=1;
static char data[512],echo[512];static int at,end,out,signal_no,signal_group;
static int input(int d){(void)d;return at==end?-1:(unsigned char)data[at++];}
static int inputready(int d){(void)d;return at!=end;}
static void console(int c,int d){(void)d;echo[out++]=c;}
static void ttysignal(int p,int s){signal_group=p;signal_no=s;}
static void wakeio(void){}
static struct mxtermios arg;
static int valid(uint a,uint n,int wr){(void)wr;return a==(uint)(uintptr_t)&arg&&n==sizeof(arg);}
@CODE@
static void feed(const char*s){at=0;end=strlen(s);memcpy(data,s,end);out=0;}
int main(void){char b[256];cur->sid=cur->pgid=1;cur->pid=2;cur->state=1;for(int i=0;i<NF;i++)cur->fd[i]=-1;cur->fd[3]=0;files[0].node=1;
uint u=(uint)(uintptr_t)&arg;assert(ttyop(TTYGET,3,u,0)==0&&!arg.lflag&&arg.cc[5]==1);
feed("abc");assert(ttyready()&&ttyread(b,1)==1&&b[0]=='a');assert(ttyread(b,1)==1&&b[0]=='b');assert(ttyread(b,1)==1&&b[0]=='c'&&!ttyready());
arg.lflag=TCANON|TECHO|TSIG;assert(ttyop(TTYSET,3,u,0)==0);feed("ab\bcd");assert(!ttyready());feed("\n");assert(ttyready()&&ttyread(b,2)==2&&!memcmp(b,"ac",2)&&ttyread(b,256)==2&&!memcmp(b,"d\n",2));
feed("\004");assert(ttyready()&&ttyread(b,1)==0);feed("xx\025z\004");assert(ttyready()&&ttyread(b,256)==1&&b[0]=='z');
feed("xx\003");assert(!ttyready()&&signal_no==2&&signal_group==1&&!ttylen);feed("\032");assert(!ttyready()&&signal_no==20);
procs[1].pid=3;procs[1].pgid=3;procs[1].sid=1;procs[1].state=1;assert(ttyop(TTYSETPGRP,3,3,0)==0&&ttyop(TTYGETPGRP,3,0,0)==3);assert(ttyread(b,1)==-4&&signal_no==21&&signal_group==1);cur->sigmask=1u<<20;assert(ttyread(b,1)==-5);cur->sigmask=0;
assert(ttyop(TTYSETPGRP,3,1,0)==0);arg.cc[5]=2;assert(ttyop(TTYSET,3,u,0)==-22);assert(ttyop(TTYGET,4,u,0)==-25);arg.cc[5]=1;arg.lflag=0;assert(ttyop(TTYSET,3,u,2)==0);feed("x");assert(ttyread(b,1)==1&&b[0]=='x');puts("TTY kernel helper PASS: raw/canonical, erase, kill, EOF, signal, foreground, validation");}
'''
SRC=r'''#include <termios.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>
int main(void){struct termios t;if(tcgetattr(0,&t)||t.c_lflag||cfgetispeed(&t)!=B115200)return 1;
t.c_lflag=ICANON|ECHO|ISIG;if(tcsetattr(0,TCSANOW,&t)||tcgetattr(0,&t)||t.c_lflag!=7)return 2;
if(tcgetpgrp(0)!=1||tcsetpgrp(0,3)||tcgetpgrp(0)!=3)return 3;
if(cfsetospeed(&t,9600)!=-1||errno!=EINVAL||cfsetispeed(&t,B115200))return 4;
cfmakeraw(&t);if(t.c_lflag||t.c_cc[VMIN]!=1||t.c_cc[VTIME]||tcsetattr(0,TCSAFLUSH,&t))return 5;
if(tcgetattr(4,&t)!=-1||errno!=ENOTTY||strcmp(ttyname(0),"/dev/cons")||ttyname(4))return 6;return 42;}'''
class TTY(Kernel):
 def __init__(self,c):
  super().__init__(c);self.t=bytearray(32);self.t[16:24]=bytes([3,28,8,21,4,1,0,26]);self.t[24:28]=(115200).to_bytes(4,'little');self.t[28:32]=self.t[24:28];self.pg=1
 def call(self,c,n,a,b,d):
  if n==ABI['TTYNAME']:
   if a!=0:return -25
   data=b'/dev/cons\0';mem,i=c.region(b,len(data),2);mem[i:i+len(data)]=data;return 0
  if n in [ABI[x] for x in ('TTYGET','TTYSET','TTYGETPGRP','TTYSETPGRP')]:
   if a!=0:return -25
   if n==ABI['TTYGET']:
    mem,i=c.region(b,32,2);mem[i:i+32]=self.t;return 0
   if n==ABI['TTYSET']:
    mem,i=c.region(b,32,4);self.t[:]=mem[i:i+32];return 0
   if n==ABI['TTYGETPGRP']:return self.pg
   self.pg=b;return 0
  return super().call(c,n,a,b,d)
def main():
 with tempfile.TemporaryDirectory() as t:
  d=Path(t);s=(ROOT/'kernel/fs.c').read_text();code=s[s.index('#define TQ 256'):s.index('static int ptypeer(')];p=d/'h.c';p.write_text(HARNESS.replace('@CODE@',code));subprocess.run(['cc','-no-pie','-Wno-int-to-pointer-cast','-I',str(ROOT),str(p),'-o',str(d/'h')],check=True);subprocess.run([str(d/'h')],check=True)
  kcc,crt,lib=build(d);p=d/'t.c';p.write_text(SRC);invoke(kcc,'-c','-I',ROOT/'libc/include',p,'-o',d/'t.o');invoke(kcc,'--link',d/'t.o',crt,lib,'-o',d/'t.elf');c=CPU((d/'t.elf').read_bytes());k=TTY(c);res=c.run(limit=10000000,syscall=k.call);assert res==(42,b''),res;print('KCC termios wrapper: 6 checks PASS (syscall model)')
if __name__=='__main__':main()
