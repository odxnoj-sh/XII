#!/usr/bin/env python3
"""MCC runtime timer boundaries, wraparound and interrupted sleep (syscall model)."""
from pathlib import Path as _Path
import sys as _sys
_sys.path.append(str(_Path(__file__).resolve().parent.parent / "tools"))
import tempfile
from pathlib import Path
from mxlibc import ROOT, build, invoke
from mxlibctest import Kernel, ABI
from mccemu import CPU

SRC = r'''
#include <time.h>
#include <sys/resource.h>
#include <errno.h>
int main(void){
 struct timespec t,r;
 if(clock_getres(CLOCK_REALTIME,&r)||r.tv_sec!=1||r.tv_nsec)return 1;
 if(clock_getres(CLOCK_MONOTONIC,&r)||r.tv_sec||r.tv_nsec!=10000000L)return 2;
 t.tv_sec=0;t.tv_nsec=1;if(nanosleep(&t,0))return 3;
 t.tv_sec=0;t.tv_nsec=10000001;if(nanosleep(&t,0))return 4;
 t.tv_sec=21474836;t.tv_nsec=470000000;if(nanosleep(&t,0))return 5;
 t.tv_nsec=480000000;if(nanosleep(&t,0)!=-1||errno!=EINVAL)return 6;
 t.tv_sec=9223372036854775807LL;t.tv_nsec=0;if(nanosleep(&t,0)!=-1||errno!=EINVAL)return 7;
 t.tv_sec=1;t.tv_nsec=0;if(nanosleep(&t,&r)!=-1||errno!=EINTR||r.tv_sec!=0||r.tv_nsec!=700000000L)return 8;
 t.tv_sec=0;t.tv_nsec=0;if(nanosleep(&t,0))return 9;
 struct rlimit l;if(getrlimit(RLIMIT_FSIZE,&l)||l.rlim_cur!=33554432UL)return 10;
 if(setrlimit(RLIMIT_FSIZE,0)!=-1||errno!=EINVAL)return 11;
 return 42;
}
'''
class Model(Kernel):
    def __init__(self, cpu):
        super().__init__(cpu)
        self.ticks = 0xfffffff0
        self.sleeps = []
    def call(self,c,n,a,b,d):
        if n == ABI['MONOTICKS']:
            return self.ticks & 0xffffffff
        if n == ABI['SLEEP']:
            self.sleeps.append(a)
            if a == 100:
                self.ticks += 30
                return -4
            return 0
        return super().call(c,n,a,b,d)

with tempfile.TemporaryDirectory() as tmp:
    p = Path(tmp)
    mcc,crt,lib = build(p)
    (p/'t.c').write_text(SRC)
    invoke(mcc,'-c','-I',ROOT/'libc/include',p/'t.c','-o',p/'t.o')
    invoke(mcc,'--link',p/'t.o',crt,lib,'-o',p/'t.elf')
    cpu=CPU((p/'t.elf').read_bytes()); k=Model(cpu)
    assert cpu.run(limit=3000000,syscall=k.call)==(42,b'')
    assert k.sleeps==[1,2,2147483647,100],k.sleeps
print('MCC timer boundaries, tick wrap, EINTR remaining time and resource limits PASS (syscall model)')
