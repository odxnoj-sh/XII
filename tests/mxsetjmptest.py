#!/usr/bin/env python3
"""Exercise actual MCC i386 nonlocal control flow across archive objects."""
from pathlib import Path as _Path
import sys as _sys
_sys.path.append(str(_Path(__file__).resolve().parent.parent / "tools"))
import tempfile
from pathlib import Path
from mxlibc import ROOT,build,invoke
from mxlibctest import Kernel
from mccemu import CPU
SRC=r'''
#include <setjmp.h>
static jmp_buf outer, inner;
static int seen;
static void jumpdeep(jmp_buf b,int n,int v){
 volatile int local=n+19;
 if(n)jumpdeep(b,n-1,v);else longjmp(b,v);
 seen+=local;
}
int main(void){
 volatile int v=10;
 switch(setjmp(outer)){
 case 0:
   v=20;
   if(setjmp(inner)==0)jumpdeep(inner,8,0);
   if(v!=20||seen)return 1;
   if(setjmp(inner)==0)jumpdeep(inner,2,-9);
   longjmp(outer,7);
   return 2;
 case 7:
   if(v!=20||seen)return 3;
   break;
 default:return 4;
 }
 if(setjmp(inner)==0)jumpdeep(inner,12,1);
 if(setjmp(outer)==0)longjmp(outer,42);
 return 42;
}
'''
# Explicitly observe negative and zero normalization rather than just branch.
SRC=SRC.replace('if(setjmp(inner)==0)jumpdeep(inner,8,0);','switch(setjmp(inner)){case 0:jumpdeep(inner,8,0);return 5;case 1:break;default:return 6;}').replace('if(setjmp(inner)==0)jumpdeep(inner,2,-9);','switch(setjmp(inner)){case 0:jumpdeep(inner,2,-9);return 7;case -9:break;default:return 8;}')
def main():
 with tempfile.TemporaryDirectory() as t:
  p=Path(t);mcc,crt,lib=build(p);(p/'test.c').write_text(SRC)
  invoke(mcc,'-c','-I',ROOT/'libc/include',p/'test.c','-o',p/'test.o');invoke(mcc,'--link',p/'test.o',crt,lib,'-o',p/'test.elf')
  cpu=CPU((p/'test.elf').read_bytes());k=Kernel(cpu);got=cpu.run(limit=1000000,syscall=k.call);assert got==(42,b''),got
 print('MCC setjmp/longjmp: nested buffers, recursion, zero normalization, negative return, volatile local PASS')
if __name__=='__main__':main()
