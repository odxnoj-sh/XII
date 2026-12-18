#!/usr/bin/env python3
"""Differential binary64 and wide string checks with MCC machine code."""
from pathlib import Path as _Path
import sys as _sys
_sys.path.append(str(_Path(__file__).resolve().parent.parent / "tools"))
import math,random,struct,tempfile
from pathlib import Path
from mxlibc import ROOT,build,invoke
from mxlibctest import Kernel,ABI
from mccemu import CPU

def bits(x):return f'0x{struct.unpack("<Q",struct.pack("<d",x))[0]:016x}ULL'
SRC=r'''
#include <wchar.h>
#include <stdlib.h>
#include <math.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
union B {double d;unsigned long long u;};
static double d(unsigned long long x){union B b;b.u=x;return b.d;}
static unsigned long long u(double x){union B b;b.d=x;return b.u;}
static int wide(void){
 wchar_t a[12]={0x259,0x15f,0x1f600,0}, b[12], c[3]={0x15f,0x1f600,0};
 wchar_t sep[2]={0x15f,0},*save=0,*p;
 if(wcslen(a)!=3||wcsnlen(a,2)!=2)return 1;
 if(wcscpy(b,a)!=b||wcscmp(a,b)||wcsncmp(a,c,1)<=0)return 2;
 if(wcsstr(a,c)!=a+1||wcschr(a,0)!=a+3||wcsrchr(a,0x259)!=a)return 3;
 if(wcsspn(a,c)!=0||wcscspn(a,c)!=1||wcspbrk(a,c)!=a+1)return 4;
 if(wcsncpy(b,a,5)!=b||b[4])return 5;
 if(wmemmove(b+1,b,4)!=b+1||b[1]!=0x259||b[4])return 6;
 if(wmemset(b,0,12)!=b||wmemchr(b,0,12)!=b)return 7;
 wmemcpy(b,a,4);if(wmemcmp(b,a,4))return 8;
 wcscat(b,c);if(wcslen(b)!=5)return 9;
 wcsncat(b,c,1);if(wcslen(b)!=6)return 10;
 p=wcstok(b,sep,&save);if(!p||p[0]!=0x259||p[1])return 11;
 p=wcstok(0,sep,&save);if(!p||p[0]!=0x1f600||p[1])return 12;
 p=wcstok(0,sep,&save);if(!p||p[0]!=0x1f600||p[1]||wcstok(0,sep,&save))return 13;
 p=wcsdup(a);if(!p||wcscmp(p,a))return 14;free(p);
 return 0;
}
int main(void){int r=wide();if(r)return r;
 errno=0;if(!isnan(sqrt(-1))||errno!=EDOM)return 20;
 errno=0;if(kill(123,0)!=-1||errno!=ESRCH)return 21;
 errno=0;if(kill(1,15)!=-1||errno!=EPERM)return 22;
'''
class Model(Kernel):
 def call(self,c,n,a,b,d):
  if n==ABI['SIGSEND']:return -1 if a==1 else -3
  return super().call(c,n,a,b,d)
def main():
 rng=random.Random(73);vals=[0.,-0.,1.,-1.,5e-324,-5e-324,2.2250738585072014e-308,1.7976931348623157e308,math.inf,-math.inf]
 vals += [math.ldexp(rng.uniform(-1,1),rng.randrange(-1020,1024)) for _ in range(12)]
 pairs=[(x,y) for x in vals for y in (0.,-1.,math.inf,-math.inf)]
 rems=[(5.,2.),(7.,2.),(-5.,2.),(-7.,2.),(0.,2.),(-0.,2.),(5e-324,1e-323),(1.7976931348623157e308,1e308),(1.0,math.inf)]+[(rng.uniform(-100,100),rng.uniform(.01,100)) for _ in range(20)]
 tests=[('nextafter',x,y,math.nextafter(x,y)) for x,y in pairs]+[('remainder',x,y,math.remainder(x,y)) for x,y in rems]
 src=SRC+'\n'.join(f'if(u({fn}(d({bits(x)}),d({bits(y)})))!={bits(z)}){{printf("math case {i}\\n");return 30;}}' for i,(fn,x,y,z) in enumerate(tests))+'\nreturn 42;}'
 with tempfile.TemporaryDirectory() as t:
  p=Path(t);mcc,crt,lib=build(p);(p/'t.c').write_text(src);invoke(mcc,'-c','-I',ROOT/'libc/include',p/'t.c','-o',p/'t.o');invoke(mcc,'--link',p/'t.o',crt,lib,'-o',p/'t.elf');cpu=CPU((p/'t.elf').read_bytes());k=Model(cpu);got=cpu.run(limit=12000000,syscall=k.call);assert got==(42,b''),got
 print(f'MCC: 14 wide-string, 3 errno and {len(tests)} binary64 differential checks PASS')
if __name__=='__main__':main()
