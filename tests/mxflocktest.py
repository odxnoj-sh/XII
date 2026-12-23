#!/usr/bin/env python3
"""Compile actual VFS lock helper and run KCC wrapper against syscall model."""
from pathlib import Path as _Path
import sys as _sys
_sys.path.append(str(_Path(__file__).resolve().parent.parent / "tools"))
import tempfile,subprocess
from pathlib import Path
from mxlibc import ROOT,build,invoke
from mxapitest import function
from mxapi2test import Model
from mxlibctest import ABI
from kccemu import CPU
HARNESS=r'''
#include <assert.h>
#include <stdio.h>
typedef unsigned int uint;
#define NF 8
#define NOPEN 8
#define REG 1
struct inode {int type;};
struct file {int refs,node,lock;};
struct proc {int fd[NF];};
static struct inode nodes[4]={{0},{REG},{REG},{2}};
#define NODE(i) nodes[i]
static struct file files[NOPEN];
static struct proc proc,*cur=&proc;
static int wakes;
static void wakeio(void){wakes++;}
static int retry(void){return -99;}
@CODE@
int main(void){
 for(int i=0;i<NF;i++)cur->fd[i]=-1;
 cur->fd[0]=0;cur->fd[1]=1;cur->fd[2]=0;cur->fd[3]=2;cur->fd[4]=3;
 files[0]=(struct file){2,1,0};files[1]=(struct file){1,1,0};files[2]=(struct file){1,2,0};files[3]=(struct file){1,3,0};
 assert(lockfile(-1,1)==-22&&lockfile(4,1)==-22&&lockfile(0,3)==-22);
 assert(lockfile(0,1)==0&&lockfile(1,1)==0);
 assert(lockfile(2,2|4)==-11&&files[0].lock==0);
 assert(lockfile(0,2)==-99);
 assert(lockfile(3,2)==0);assert(lockfile(1,8)==0&&wakes);
 assert(lockfile(2,2)==0&&files[0].lock==2);
 assert(lockfile(1,1|4)==-11&&lockfile(0,2)==0);
 files[0].refs--;assert(lockfile(1,2|4)==-11);
 files[0].refs--;assert(lockfile(1,2|4)==0);
 assert(lockfile(1,8)==0&&lockfile(3,8)==0);
 puts("VFS advisory lock helper: PASS");
}
'''
SRC=r'''
#include <sys/file.h>
#include <errno.h>
int main(void){if(flock(3,LOCK_EX))return 1;
if(flock(4,LOCK_SH|LOCK_NB)!=-1||errno!=EWOULDBLOCK)return 2;
if(flock(3,LOCK_UN)||flock(4,LOCK_SH))return 3;
if(flock(-1,LOCK_EX)!=-1||errno!=EINVAL)return 4;
return 42;}
'''
class LockModel(Model):
 def call(self,c,n,a,b,d):
  if n==ABI['FLOCK']:
   if a==3 and b in (2,8):return 0
   if a==4 and b==5:return -11
   if a==4 and b==1:return 0
   return -22
  return super().call(c,n,a,b,d)
def main():
 with tempfile.TemporaryDirectory() as t:
  d=Path(t);p=d/'h.c';p.write_text(HARNESS.replace('@CODE@',function((ROOT/'kernel/fs.c').read_text(),'lockfile')));subprocess.run(['cc','-Wall','-Wextra',str(p),'-o',str(d/'h')],check=True);subprocess.run([str(d/'h')],check=True)
  kcc,crt,lib=build(d);p=d/'test.c';p.write_text(SRC);o=d/'test.o';e=d/'test.elf';invoke(kcc,'-c','-I',ROOT/'libc/include',p,'-o',o);invoke(kcc,'--link',o,crt,lib,'-o',e);cpu=CPU(e.read_bytes());k=LockModel(cpu);res=cpu.run(limit=8000000,syscall=k.call);assert res==(42,b''),res;print('KCC flock wrapper PASS (syscall model)')
if __name__=='__main__':main()
