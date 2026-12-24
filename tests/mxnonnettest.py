#!/usr/bin/env python3
"""Non-network kernel helper and native KCC SDK regression (not guest boot)."""
from pathlib import Path as _Path
import sys as _sys
_sys.path.append(str(_Path(__file__).resolve().parent.parent / "tools"))
import tempfile,subprocess
from pathlib import Path
from mxlibc import ROOT,build,invoke
from mxlibctest import ABI,Kernel
from mxapitest import function
from kccemu import CPU
from mxapi4test import HARNESS as SIGNAL_HARNESS

HARNESS=r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "abi.h"
#define NF 32
#define NGROUPS 16
struct proc {uint uid,gid,ruid,rgid,suid,sgid,ngroups,groups[NGROUPS],cloexec;int pid,fd[NF];};
static struct proc p,*cur=&p;
struct file {int refs,flags;};static struct file files[4];
struct inode {int mode;uint uid,gid;};
static uint ids[NGROUPS];
static int valid(unsigned long a,unsigned long n,int wr){(void)wr;return a==(uint)(uintptr_t)ids&&n<=sizeof(ids);}
static int fdslot(int first){for(int i=first;i<NF;i++)if(cur->fd[i]<0)return i;return -1;}
static void wakeio(void){}
static void shut(struct proc*p,int fd){files[p->fd[fd]].refs--;p->fd[fd]=-1;p->cloexec&=~(1u<<fd);}
@CODE@
int main(void){
cur->pid=2;uint addr=(uint)(uintptr_t)ids;
assert(groupop(SETGROUPS,NGROUPS+1,addr)==-22);ids[0]=101;ids[1]=202;
assert(!groupop(SETGROUPS,2,addr)&&groupop(GETGROUPS,0,0)==2);
ids[0]=ids[1]=0;assert(groupop(GETGROUPS,1,addr)==-22&&groupop(GETGROUPS,2,addr)==2&&ids[0]==101&&ids[1]==202);
ids[0]=0xffffffff;assert(groupop(SETGROUPS,1,addr)==-22&&cur->groups[0]==101);
assert(!credential(SETCRED,1,100));assert(!credential(SETEID,0,50));assert(cur->uid==50&&cur->ruid==0&&cur->suid==0);
assert(credential(SETEID,0,77)==-13&&groupop(SETGROUPS,0,0)==-13);
assert(!credential(SETEID,0,0)&&!credential(SETCRED,0,50));assert(cur->uid==50&&cur->ruid==50&&cur->suid==50&&credential(SETEID,0,0)==-13);
struct inode n={0640,99,202};assert(permitted(&n,4)&&!permitted(&n,2));n.gid=203;assert(!permitted(&n,4));n.uid=50;n.mode=0040;n.gid=202;assert(!permitted(&n,4));
for(int i=0;i<NF;i++)cur->fd[i]=-1;cur->fd[0]=0;files[0].refs=1;files[0].flags=RW;
assert(filectl(0,2,1)==0&&filectl(0,1,0)==1);assert(filectl(0,0,5)==5&&filectl(5,1,0)==0);
assert(filectl(0,5,6)==6&&filectl(6,1,0)==1&&files[0].refs==3);
assert(!filectl(5,4,NONBLOCK|APPEND)&&filectl(0,3,0)==(RW|NONBLOCK|APPEND));
assert(filectl(5,4,128)==-22&&filectl(31,1,0)==-9&&filectl(5,0,32)==-22);
closeexec(cur);assert(cur->fd[0]==-1&&cur->fd[6]==-1&&cur->fd[5]==0&&files[0].refs==1&&!cur->cloexec);
puts("Credential/group/descriptor kernel helpers: PASS");}
'''
SRC=r'''
#include <unistd.h>
#include <grp.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <string.h>
static void h(int n){(void)n;}
int main(void){gid_t g[3];struct sigaction a,b;
if(initgroups("guest",100)||getgroups(0,0)!=2||getgroups(3,g)!=2||g[0]!=100||g[1]!=200)return 1;
if(getgroups(1,g)!=-1||errno!=EINVAL)return 2;
if(seteuid(123)||geteuid()!=123||getuid()!=0||seteuid(0)||geteuid()!=0)return 3;
if(setuid(123)||getuid()!=123||seteuid(0)!=-1||errno!=EACCES)return 4;
if(fcntl(1,F_SETFD,FD_CLOEXEC)||fcntl(1,F_GETFD)!=FD_CLOEXEC||fcntl(1,F_DUPFD_CLOEXEC,5)!=5)return 5;
if(fcntl(5,F_SETFL,O_NONBLOCK|O_APPEND)||fcntl(1,F_GETFL)!=(O_WRONLY|O_NONBLOCK|O_APPEND))return 6;
if(fcntl(8,F_GETFD)!=-1||errno!=EBADF)return 7;
a.sa_handler=h;a.sa_mask=0;a.sa_flags=SA_RESTART|SA_NODEFER|SA_RESETHAND;
if(sigaction(SIGUSR1,&a,&b)||sigaction(SIGUSR1,0,&b)||b.sa_flags!=a.sa_flags||b.sa_handler!=h)return 8;
if(write(1,"x",1)!=-1||errno!=EPIPE||strcmp(strerror(EPIPE),"Broken pipe"))return 9;
return 42;}
'''
class Model(Kernel):
 def __init__(self,c):
  super().__init__(c);self.real=self.effective=0;self.groups=[];self.flags=1;self.fdflags={1:0};self.action=(0,0,0,0);self.files['/etc/group']=bytearray(b'users:x:200:guest,other\nprimary:x:100:guest\n');self.ids['/etc/group']=9
 def call(self,c,n,a,b,d):
  if n==ABI['SETGROUPS']:
   if self.effective:return -13
   self.groups=[c.read(b+4*i) for i in range(a)];return 0
  if n==ABI['GETGROUPS']:
   if a and a<len(self.groups):return -22
   if a:
    for i,g in enumerate(self.groups):c.write(b+4*i,g)
   return len(self.groups)
  if n==ABI['GETCRED']:return self.real if a==2 else self.effective
  if n in (ABI['SETEID'],ABI['SETCRED']):
   if self.effective and b!=self.real:return -13
   if n==ABI['SETCRED'] and not self.effective:self.real=b
   self.effective=b;return 0
  if n==ABI['FCTL']:
   if a not in self.fdflags:return -9
   if b==1:return self.fdflags[a]
   if b==2:self.fdflags[a]=d;return 0
   if b==5:self.fdflags[d]=1;return d
   if b==3:return self.flags
   if b==4:self.flags=1|d;return 0
   return -22
  if n==ABI['SIGACTIONX']:
   if d:
    for i,v in enumerate(self.action):c.write(d+4*i,v)
   if b:self.action=tuple(c.read(b+4*i) for i in range(4))
   return 0
  if n==ABI['WRITE'] and a==1:return -32
  return super().call(c,n,a,b,d)

def main():
 with tempfile.TemporaryDirectory() as t:
  d=Path(t);s=(ROOT/'kernel/proc.c').read_text();f=(ROOT/'kernel/fs.c').read_text()
  code='\n'.join([function(s,'credential'),function(s,'groupop'),function(f,'permitted'),function(f,'filectl'),f[f.index('void closeexec('):f.index('void closeall(')]]);p=d/'h.c';p.write_text(HARNESS.replace('@CODE@',code));subprocess.run(['cc','-no-pie','-Wno-int-to-pointer-cast','-I',str(ROOT),str(p),'-o',str(d/'h')],check=True);subprocess.run([str(d/'h')],check=True)
  sh=SIGNAL_HARNESS.replace('static uint input_mask,output_mask;', 'static uint input_mask,output_mask;static uint actionx[4],outx[4];').replace('return (a==(uint)(uintptr_t)&input_action', 'if((a==(uint)(uintptr_t)actionx||a==(uint)(uintptr_t)outx)&&n==16)return 1;return (a==(uint)(uintptr_t)&input_action')
  sh=sh.replace('puts("Kernel signal helper:', '''cur->state=RUN;cur->sigpending=0;cur->sigmask=0;frame.esp=PTR(stack+128);
  actionx[0]=0x40000000;actionx[1]=0;actionx[2]=0x40001000;actionx[3]=SA_RESTART_K|SA_NODEFER_K|SA_RESETHAND_K;
  assert(signal_action_common(10,PTR(actionx),0,1)==0);assert(signal_action_common(10,0,PTR(outx),1)==0&&outx[3]==actionx[3]);
  cur->state=BLOCK;cur->retrying=1;cur->wakeio=1;frame.eip=100;frame.eax=READ;signal_queue(cur,10);assert(cur->state==RUN&&!cur->retrying&&frame.eip==100&&frame.eax==READ);
  signal_deliver();assert(!cur->sigmask&&!cur->sigaction[10].handler&&!cur->sigflags[10]);assert(signal_return()==READ&&frame.eip==100);
  cur->state=STOPPED;cur->stopped_from=BLOCK;cur->retrying=1;signal_queue(cur,12);assert(cur->state==STOPPED);signal_queue(cur,18);assert(cur->state==RUN);
  puts("Kernel signal helper:''')
  code=s[s.index('#define SIGBIT'):s.index('char hostname[65]')];p=d/'sig.c';p.write_text(sh.replace('@CODE@',code));subprocess.run(['cc','-fno-builtin','-no-pie','-Wno-int-to-pointer-cast','-I',str(ROOT),str(p),'-o',str(d/'sig')],check=True);subprocess.run([str(d/'sig')],check=True)
  kcc,crt,lib=build(d);p=d/'t.c';p.write_text(SRC);invoke(kcc,'-c','-I',ROOT/'libc/include',p,'-o',d/'t.o');invoke(kcc,'--link',d/'t.o',crt,lib,'-o',d/'t.elf');c=CPU((d/'t.elf').read_bytes());k=Model(c);r=c.run(limit=12000000,syscall=k.call);assert r==(42,b''),r;print('New libc credential, group, descriptor and signal API: 9 checks PASS (syscall model)')
if __name__=='__main__':main()
