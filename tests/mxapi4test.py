#!/usr/bin/env python3
"""Run real kernel signal helpers in host harness; run KCC wrappers in model."""
from pathlib import Path as _Path
import sys as _sys
_sys.path.append(str(_Path(__file__).resolve().parent.parent / "tools"))
from pathlib import Path
import tempfile,subprocess
from mxlibc import ROOT,build,invoke
from mxapi2test import Model
from mxlibctest import ABI
from kccemu import CPU
HARNESS=r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef unsigned int uint;
/* Include real ABI/frame/FP layout, with host-only substitutes for hardware. */
#define memset kernel_memset
#define memcpy kernel_memcpy
#define memcmp kernel_memcmp
#include "kernel/k.h"
#undef memset
#undef memcpy
#undef memcmp
struct proc procs[NP], *cur=procs;
static struct frame frame;
static uint stack[128];
static struct sigaction_k input_action, output_action;
static uint input_mask,output_mask;
static unsigned char livefp[512];
static int deaths;
void wakeio(void){}
int valid(unsigned long a,unsigned long n,int wr){(void)wr;uint lo=(uint)(uintptr_t)stack;uint hi=lo+sizeof(stack);if(a>=lo&&a<=hi&&n<=hi-a)return 1;if(a==0x40000000||a==0x40001000)return n==1;
return (a==(uint)(uintptr_t)&input_action||a==(uint)(uintptr_t)&output_action)&&n==sizeof(input_action) || (a==(uint)(uintptr_t)&input_mask||a==(uint)(uintptr_t)&output_mask)&&n==4;}
void fpsave(struct proc*p){memcpy(p->fp,livefp,512);}void fprestore(struct proc*p){memcpy(livefp,p->fp,512);}
void fifo_cancel(struct proc*p){(void)p;}
static void die(struct proc*p,int rc){p->state=ZOMBIE;p->status=rc;deaths++;}
@CODE@
#define PTR(x) ((uint)(uintptr_t)(x))
int main(void){cur->state=RUN;cur->pid=2;cur->f=&frame;frame.esp=PTR(stack+128);frame.eip=12345;frame.eax=77;frame.flags=0x202;
input_action=(struct sigaction_k){0x40000000,SIGBIT(12),0x40001000};
assert(signal_action(10,PTR(&input_action),PTR(&output_action))==0&&!output_action.handler);
assert(signal_action(9,PTR(&input_action),0)==-22);assert(signal_action(19,PTR(&input_action),0)==-22);
assert(signal_action(10,7,0)==-22);input_mask=SIGBIT(10)|SIGBIT(9);assert(signal_mask(0,PTR(&input_mask),PTR(&output_mask))==0&&!output_mask&&cur->sigmask==SIGBIT(10));
signal_queue(cur,10);signal_deliver();assert(frame.eip==12345&&cur->sigpending==SIGBIT(10));
assert(signal_mask(1,PTR(&input_mask),0)==0);livefp[0]=7;signal_deliver();assert(cur->sigdepth==1&&frame.eip==0x40001000&&cur->sigmask==(SIGBIT(10)|SIGBIT(12)));assert(((uint*)(uintptr_t)frame.esp)[1]==10&&((uint*)(uintptr_t)frame.esp)[2]==0x40000000);
frame.eax=5;livefp[0]=9;input_action.mask=0;assert(signal_action(2,PTR(&input_action),0)==0);signal_queue(cur,2);signal_deliver();assert(cur->sigdepth==2);livefp[0]=11;assert(signal_return()==5&&livefp[0]==9&&cur->sigdepth==1);assert(signal_return()==77&&livefp[0]==7&&frame.eip==12345&&frame.esp==PTR(stack+128)&&!cur->sigmask);assert(signal_return()==-22);
cur->state=BLOCK;cur->retrying=1;cur->wakeio=1;frame.eip=100;signal_queue(cur,10);assert(cur->state==RUN&&!cur->retrying&&!cur->wakeio&&frame.eip==102&&(int)frame.eax==-4);signal_deliver();assert((int)signal_return()==-4);
input_action.handler=1;assert(signal_action(12,PTR(&input_action),0)==0);signal_queue(cur,12);assert(!cur->sigpending);signal_exec(cur);assert(cur->sigaction[12].handler==1&&!cur->sigaction[10].handler&&!cur->sigdepth);
signal_queue(cur,17);signal_queue(cur,MX_SIGWINCH);assert(!cur->sigpending);signal_queue(cur,19);assert(cur->state==STOPPED&&cur->jobevent==(19<<8|127));signal_queue(cur,18);assert(cur->state==RUN&&cur->jobevent==0xffff);signal_queue(cur,20);signal_deliver();assert(cur->state==STOPPED);signal_queue(cur,18);assert(cur->state==RUN);signal_queue(cur,15);signal_deliver();assert(deaths==1&&cur->waitstatus==15&&cur->state==ZOMBIE);
puts("Kernel signal helper: PASS (mask, nesting, context, EINTR, exec, defaults)");}
'''
SRC=r'''
#include <signal.h>
#include <errno.h>
#include <unistd.h>
#include <string.h>
static void h(int s){(void)s;}
int main(void){sigset_t s,old;struct sigaction a,b;
if(sigemptyset(&s)||sigaddset(&s,SIGUSR1)||sigaddset(&s,SIGKILL))return 1;
if(sigismember(&s,SIGUSR1)!=1||sigismember(&s,SIGUSR2)!=0)return 2;
if(sigprocmask(SIG_BLOCK,&s,&old)||old||sigprocmask(SIG_SETMASK,0,&old)||sigismember(&old,SIGKILL)||!sigismember(&old,SIGUSR1))return 3;
a.sa_handler=h;a.sa_mask=s;a.sa_flags=0;if(sigaction(SIGUSR1,&a,&b)||b.sa_handler!=SIG_DFL)return 4;
if(sigaction(SIGUSR1,0,&b)||b.sa_handler!=h||b.sa_mask!=(s&~(1U<<(SIGKILL-1))))return 5;
if(raise(SIGUSR1)||sigpending(&old)||!sigismember(&old,SIGUSR1))return 6;
if(signal(SIGUSR1,SIG_IGN)!=h||sigpending(&old)||old)return 7;
if(signal(SIGKILL,h)!=SIG_ERR||errno!=EINVAL)return 8;
if(sigaddset(&s,0)!=-1||errno!=EINVAL||sigdelset(&s,SIGUSR1)||sigismember(&s,SIGUSR1))return 9;
if(strcmp(strerror(EINTR),"Interrupted system call"))return 10;
return 42;}
'''
class SigModel(Model):
 def __init__(self,c):super().__init__(c);self.mask=0;self.pending=0;self.actions={}
 def call(self,c,n,a,b,d):
  if n in (ABI['SIGACTION'],ABI['SIGACTIONX']):
   if a==9:return -22
   if d:
    for i,v in enumerate(self.actions.get(a,(0,0,0,0))):c.write(d+4*i,v)
   if b:
    self.actions[a]=(c.read(b),c.read(b+4)&~((1<<8)|(1<<18)),c.read(b+8),c.read(b+12) if n==ABI['SIGACTIONX'] else 0)
    if self.actions[a][0]==1:self.pending&=~(1<<(a-1))
   return 0
  if n==ABI['SIGMASK']:
   if d:c.write(d,self.mask)
   if b:
    v=c.read(b);self.mask=((self.mask|v) if a==0 else (self.mask&~v) if a==1 else v)&~(1<<8)
   return 0
  if n==ABI['SIGPENDING']:c.write(a,self.pending);return 0
  if n==ABI['SIGSEND'] and b==10:self.pending|=1<<(b-1);return 0
  return super().call(c,n,a,b,d)
def init_test(d):
 source=(ROOT/'user/init.c').read_text();fn=source[source.index('static uint backoff'):source.index('static void cooloff')];p=d/'init-test.c';p.write_text('#include <assert.h>\n#include <stdio.h>\ntypedef unsigned int uint;\n'+fn+'\nint main(void){assert(backoff(0,0,1)==25);assert(backoff(25,0,1)==50);assert(backoff(400,0,1)==400);assert(backoff(100,500,0)==0);assert(backoff(0,499,0)==25);puts("PID 1 respawn policy: 5 checks PASS");}');subprocess.run(['cc',str(p),'-o',str(d/'init-test')],check=True);subprocess.run([str(d/'init-test')],check=True)
def main():
 with tempfile.TemporaryDirectory() as t:
  d=Path(t);init_test(d);s=(ROOT/'kernel/proc.c').read_text();code=s[s.index('#define SIGBIT'):s.index('char hostname[65]')];p=d/'h.c';p.write_text(HARNESS.replace('@CODE@',code));subprocess.run(['cc','-fno-builtin','-no-pie','-Wno-int-to-pointer-cast','-I',str(ROOT),str(p),'-o',str(d/'h')],check=True);subprocess.run([str(d/'h')],check=True)
  kcc,crt,lib=build(d);p=d/'t.c';p.write_text(SRC);o=d/'t.o';e=d/'t.elf';invoke(kcc,'-c','-I',ROOT/'libc/include',p,'-o',o);invoke(kcc,'--link',o,crt,lib,'-o',e);cpu=CPU(e.read_bytes());model=SigModel(cpu);res=cpu.run(limit=8000000,syscall=model.call);assert res==(42,b''),res;print('KCC signal wrapper: 10 checks PASS (syscall model)')
if __name__=='__main__':main()
