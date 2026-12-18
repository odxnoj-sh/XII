#!/usr/bin/env python3
"""Actual kernel helper harness and MCC ABI wrapper execution, not QEMU."""
from pathlib import Path as _Path
import sys as _sys
_sys.path.append(str(_Path(__file__).resolve().parent.parent / "tools"))
import subprocess, tempfile
from pathlib import Path
from mxlibc import ROOT, build, invoke
from mxlibctest import Kernel, ABI
from mccemu import CPU, sx

HARNESS = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "abi.h"
#define NP 5
enum { UNUSED,RUN,BLOCK,ZOMBIE,STOPPED };
struct proc {int pid,pgid,state,nice,quantum_left,parent,status,waitstatus,jobevent;uint uid,ruid,ticks,ticks_hi;unsigned long long child_ticks;};
static struct proc procs[NP],*cur=procs;
static struct mxcputime output;
static int valid(uint a,uint n,int wr){return a==(uint)(uintptr_t)&output&&n==sizeof(output)&&wr;}
static void unproc(int pid){(void)pid;}
static int retry(void){return -99;}
@CODE@
int main(void){
 procs[0]=(struct proc){.pid=2,.pgid=2,.state=RUN,.uid=100,.ruid=100,.nice=0};
 procs[1]=(struct proc){.pid=3,.pgid=2,.state=RUN,.uid=100,.ruid=100,.nice=10,.parent=2};
 procs[2]=(struct proc){.pid=4,.pgid=2,.state=BLOCK,.uid=200,.ruid=200,.nice=-5};
 assert(quantum(-20)==5&&quantum(0)==3&&quantum(19)==1);
 for(int n=-20;n<19;n++)assert(quantum(n)>=quantum(n+1));
 assert(priority_op(GETPRIO,0,0,0)==20);
 assert(priority_op(GETPRIO,1,0,0)==15);
 assert(priority_op(GETPRIO,2,0,0)==20);
 assert(priority_op(GETPRIO,3,0,0)==-22);
 assert(priority_op(GETPRIO,0,999,0)==-3);
 assert(priority_op(SETPRIO,0,0,-1)==-13);
 assert(priority_op(SETPRIO,1,0,19)==-1);
 assert(procs[0].nice==0&&procs[1].nice==10&&procs[2].nice==-5);
 procs[0].quantum_left=3;
 assert(priority_op(SETPRIO,0,0,99)==0&&procs[0].nice==19&&procs[0].quantum_left==1);
 assert(priority_op(SETPRIO,2,0,19)==0&&procs[1].nice==19);
 cur->uid=0;assert(priority_op(SETPRIO,1,0,-99)==0);
 assert(procs[0].nice==-20&&procs[1].nice==-20&&procs[2].nice==-20);
 procs[1].state=ZOMBIE;procs[1].ticks=5;procs[1].ticks_hi=1;procs[1].child_ticks=7;
 assert(waitchild(3,0,1,0)==3&&cur->child_ticks==4294967308ULL);
 assert(waitchild(3,0,1,1)==-10&&cur->child_ticks==4294967308ULL);
 cur->ticks=123;cur->ticks_hi=2;
 assert(cpu_time(0)==-14);assert(cpu_time((uint)(uintptr_t)&output)==0);
 assert(output.self_lo==123&&output.self_hi==2&&output.child_lo==12&&output.child_hi==1);
 puts("Kernel priority permissions, bounded quantum, reap accounting and ABI copyout PASS (host)");
}
'''
SRC = r'''
#include <sys/resource.h>
#include <sys/times.h>
#include <errno.h>
#include <minixel.h>
#include <mxabi.h>
int main(void){
 struct rusage u;struct tms t;
 errno=0;if(getpriority(PRIO_PROCESS,0)!=-1||errno)return 1;
 if(setpriority(PRIO_PROCESS,0,10))return 2;
 if(getpriority(PRIO_PROCESS,0)!=10)return 3;
 if(setpriority(PRIO_PROCESS,999,10)!=-1||errno!=EPERM)return 4;
 if(getpriority(99,0)!=-1||errno!=EINVAL)return 5;
 if(times(&t)!=12345||t.tms_utime!=123||t.tms_cutime!=12)return 6;
 if(t.tms_stime||t.tms_cstime)return 7;
 if(times(0)!=12345)return 8;
 if(getrusage(RUSAGE_CHILDREN,&u))return 9;
 if(u.ru_utime.tv_sec!=42949673LL||u.ru_utime.tv_usec!=80000)return 10;
 if(getrusage(RUSAGE_SELF,&u))return 11;
 if(u.ru_utime.tv_sec!=1||u.ru_utime.tv_usec!=230000)return 12;
 if(getrusage(7,&u)!=-1||errno!=EINVAL)return 13;
 if(getrusage(RUSAGE_SELF,0)!=-1||errno!=EINVAL)return 14;
 return 42;
}
'''
class Model(Kernel):
    nice = -1
    def call(self,c,n,a,b,d):
        if n==ABI['GETPRIO']: return self.nice+20 if a==0 and b==0 else -22
        if n==ABI['SETPRIO']:
            if b==999:return -1
            assert a==0 and b==0
            self.nice=sx(d);return 0
        if n==ABI['CPUTIME']:
            for i,x in enumerate((123,0,12,1)):c.write(a+4*i,x)
            return 0
        return super().call(c,n,a,b,d)

def main():
    s=(ROOT/'kernel/proc.c').read_text()
    code=s[s.index('static int waitchild('):s.index('void procinit(')]
    code+=s[s.index('static int quantum('):s.index('static int dispatch(')]
    with tempfile.TemporaryDirectory() as tmp:
        p=Path(tmp);h=p/'h.c';h.write_text(HARNESS.replace('@CODE@',code))
        subprocess.run(['cc','-no-pie','-Wno-int-to-pointer-cast','-fsanitize=undefined','-I',str(ROOT),str(h),'-o',str(p/'h')],check=True)
        subprocess.run([str(p/'h')],check=True)
        mcc,crt,lib=build(p);(p/'t.c').write_text(SRC)
        invoke(mcc,'-c','-I',ROOT/'libc/include',p/'t.c','-o',p/'t.o')
        invoke(mcc,'--link',p/'t.o',crt,lib,'-o',p/'t.elf')
        cpu=CPU((p/'t.elf').read_bytes());k=Model(cpu)
        result=cpu.run(limit=5000000,syscall=k.call);assert result==(42,b''),result
    print('MCC priority and CPU time wrappers PASS (syscall model)')
if __name__=='__main__':main()
