#!/usr/bin/env python3
"""Actual VFS poll helpers and KCC poll/select wrappers (host model)."""
from pathlib import Path as _Path
import sys as _sys
_sys.path.append(str(_Path(__file__).resolve().parent.parent / "tools"))
import tempfile,subprocess
from pathlib import Path
from mxlibc import ROOT,build,invoke
from mxapi2test import Model
from mxlibctest import ABI
from kccemu import CPU
HARNESS=r'''
#include <stdint.h>
#include <assert.h>
#include <stdio.h>
#include "abi.h"
#define NF 8
#define NOPEN 8
#define PAGE 4096u
struct inode {int type,aux,size;};struct file {int refs,node,flags,slot;};
static struct inode nodes[8];static struct file files[NOPEN];
#define NODE(i) nodes[i]
#define nodeat(i) (nodes+(i))
struct proc{int fd[NF],poll_active,poll_timed,wakeio;uint poll_until;};static struct proc p,*cur=&p;
static uint ticks;static int serial_available=1,ready;
static int inputready(int id){(void)id;return ready;}
static int ttyready(void){return ready;}
static int micready(void){return ready;}
static int audioready(void){return ready;}
static int ptyevents(struct file*f,int ev){(void)f;(void)ev;assert(0);return 0;}
static int socket_ready;
static int sockevents(int slot,int ev){assert(slot==17);return socket_ready&(ev|MPOLLERR|MPOLLHUP);}
static struct mxpollfd pollfds[NF];
static int valid(uint a,uint n,int wr){return wr&&((!n)||(a==(uint)(uintptr_t)pollfds&&n<=sizeof(pollfds)));}
static int retry(void){return -99;}
@CODE@
int main(void){
 for(int i=0;i<NF;i++)p.fd[i]=-1;
 p.fd[0]=0;p.fd[1]=1;p.fd[2]=2;p.fd[3]=3;p.fd[4]=4;p.fd[5]=5;
 nodes[1]=(struct inode){FIFO,0,0};nodes[2]=(struct inode){REG,0,1};nodes[3]=(struct inode){DEV,4,0};nodes[4]=(struct inode){NET,0,0};
 files[0]=(struct file){1,1,RD};files[1]=(struct file){1,1,WR};files[2]=(struct file){1,2,RW};files[3]=(struct file){1,3,RD};files[4]=(struct file){1,4,RW};files[5]=(struct file){1,1,RD};
 assert(pollevents(-1,1)==0&&pollevents(7,1)==MPOLLNVAL);
 assert(pollevents(0,MPOLLIN)==0&&pollevents(1,MPOLLOUT)==MPOLLOUT);
 nodes[1].size=PAGE;assert(pollevents(0,MPOLLIN)==MPOLLIN&&!pollevents(1,MPOLLOUT));
 files[1].refs=0;assert(pollevents(0,MPOLLIN)==(MPOLLIN|MPOLLHUP));files[1].refs=1;
 files[0].refs=files[5].refs=0;assert(pollevents(1,MPOLLOUT)==MPOLLERR);files[0].refs=1;
 assert(pollevents(2,MPOLLIN|MPOLLOUT)==(MPOLLIN|MPOLLOUT));assert(!pollevents(3,MPOLLIN));ready=1;assert(pollevents(3,MPOLLIN)==MPOLLIN);serial_available=0;assert(pollevents(3,MPOLLIN)==MPOLLERR);assert(pollevents(4,MPOLLIN)==MPOLLERR);
 p.fd[6]=6;nodes[5]=(struct inode){SOCK,0,0};files[6]=(struct file){1,5,RW,17};
 assert(!pollevents(6,MPOLLIN|MPOLLOUT));socket_ready=MPOLLOUT;
 assert(pollevents(6,MPOLLIN|MPOLLOUT)==MPOLLOUT&&!pollevents(6,MPOLLIN));
 socket_ready=MPOLLIN|MPOLLHUP;assert(pollevents(6,MPOLLIN)==(MPOLLIN|MPOLLHUP));
 assert(pollevents(6,MPOLLOUT)==MPOLLHUP);socket_ready=MPOLLERR;assert(pollevents(6,0)==MPOLLERR);
 pollfds[0]=(struct mxpollfd){6,MPOLLIN,0};assert(pollfiles((uint)(uintptr_t)pollfds,1,0)==1&&pollfds[0].revents==MPOLLERR);
 nodes[1].size=0;pollfds[0]=(struct mxpollfd){0,MPOLLIN,0};uint a=(uint)(uintptr_t)pollfds;
 assert(pollfiles(a,1,0)==0&&!p.poll_active);ticks=0xfffffffdu;assert(pollfiles(a,1,50)==-99&&p.poll_until==2&&p.wakeio==4);ticks=1;assert(pollfiles(a,1,50)==-99);ticks=2;assert(!pollfiles(a,1,50)&&!p.poll_active);
 assert(pollfiles(a,1,-1)==-99&&!p.poll_timed);nodes[1].size=1;assert(pollfiles(a,1,-1)==1&&pollfds[0].revents==MPOLLIN&&!p.poll_active);
 assert(pollfiles(a,NF+1,0)==-22&&pollfiles(a,1,-2)==-22);
 puts("VFS poll helper: PASS (pipe, EOF, errors, serial, socket readiness dispatch, deadline wrap)");}
'''
SRC=r'''
#include <sys/select.h>
#include <poll.h>
#include <errno.h>
int main(void){struct pollfd p[3];fd_set r,w,x;struct timeval t={0,1001};
p[0].fd=3;p[0].events=POLLIN;p[1].fd=4;p[1].events=POLLOUT;p[2].fd=-1;p[2].events=POLLIN;
if(poll(p,3,0)!=2||p[0].revents!=POLLIN||p[1].revents!=POLLOUT||p[2].revents)return 1;
FD_ZERO(&r);FD_ZERO(&w);FD_SET(3,&r);FD_SET(4,&w);if(select(5,&r,&w,0,&t)!=2||!FD_ISSET(3,&r)||!FD_ISSET(4,&w))return 2;
FD_SET(7,&r);if(select(8,&r,0,0,&t)!=-1||errno!=EBADF||!FD_ISSET(7,&r))return 3;
if(select(FD_SETSIZE+1,&r,0,0,&t)!=-1||errno!=EINVAL)return 4;
FD_ZERO(&x);FD_SET(3,&x);if(select(4,0,0,&x,&t)||FD_ISSET(3,&x))return 5;
if(poll(p,3,-2)!=-1||errno!=EINVAL)return 6;
return 42;}
'''
class PollModel(Model):
 def call(self,c,n,a,b,d):
  if n==ABI['POLL']:
   if d==0xfffffffe:return -22
   count=0
   for i in range(b):
    at=a+i*8;fd=c.read(at);ev=c.read(at+4,2);result=0 if fd==0xffffffff else (ev&1 if fd==3 else ev&4 if fd==4 else 32)
    c.write(at+6,result,2);count+=bool(result)
   return count
  return super().call(c,n,a,b,d)
def main():
 with tempfile.TemporaryDirectory() as t:
  d=Path(t);s=(ROOT/'kernel/fs.c').read_text();code=s[s.index('static int pollevents('):s.index('static int filectl(')];p=d/'h.c';p.write_text(HARNESS.replace('@CODE@',code));subprocess.run(['cc','-no-pie','-Wno-int-to-pointer-cast','-I',str(ROOT),str(p),'-o',str(d/'h')],check=True);subprocess.run([str(d/'h')],check=True)
  kcc,crt,lib=build(d);p=d/'t.c';p.write_text(SRC);invoke(kcc,'-c','-I',ROOT/'libc/include',p,'-o',d/'t.o');invoke(kcc,'--link',d/'t.o',crt,lib,'-o',d/'t.elf');cpu=CPU((d/'t.elf').read_bytes());k=PollModel(cpu);res=cpu.run(limit=8000000,syscall=k.call);assert res==(42,b''),res;print('KCC poll/select wrappers: 6 checks PASS (syscall model)')
if __name__=='__main__':main()
