#!/usr/bin/env python3
"""Differential tests of MCC-built binary64 helpers, not a full libm test."""
from pathlib import Path as _Path
import sys as _sys
_sys.path.append(str(_Path(__file__).resolve().parent.parent / "tools"))
import math, random, struct, tempfile
from pathlib import Path
from mxlibc import ROOT,build,invoke
from mxlibctest import Kernel
from mccemu import CPU

def bits(x):return struct.unpack('<Q',struct.pack('<d',x))[0]
def lit(x):return f'0x{bits(x):016x}ULL'
def main():
 rng=random.Random(3128);rows=[]
 vals=[-0.0,0.0,1.0,-1.0,0.5,-0.5,1.5,-2.5,2.2250738585072014e-308,5e-324,1.7976931348623157e308,-1e-320,math.inf,-math.inf]
 vals += [math.ldexp(rng.uniform(-1,1),rng.randrange(-1020,1024)) for _ in range(30)]
 for x in vals:
  f,e=math.frexp(x);frac,whole=math.modf(x)
  rows.append(f'check({lit(x)}, {lit(f)}, {e}, {lit(frac)}, {lit(whole)})')
 scales=[]
 for x in vals[:12]+vals[14:24]:
  for n in (-54, -1, 1, 54):
   try:y=math.ldexp(x,n)
   except OverflowError:y=math.copysign(math.inf,x)
   scales.append(f'scale({lit(x)}, {n}, {lit(y)})')
 mods=[]
 for x,y in [(5.5,2),(-5.5,2),(5.5,-2),(1e308,3),(1e-300,5e-324),(1.0,math.inf),(5e-324,5e-324),(-0.0,1.0)]+[(rng.uniform(-10000,10000),rng.uniform(0.001,1000)) for _ in range(18)]:mods.append(f'rem({lit(x)}, {lit(y)}, {lit(math.fmod(x,y))})')
 pre=r'''#include <math.h>
#include <stdio.h>
#include <errno.h>
union B {double d; unsigned long long u;};
static double d(unsigned long long u){union B b;b.u=u;return b.d;}
static unsigned long long u(double x){union B b;b.d=x;return b.u;}
static int check(unsigned long long x,unsigned long long f,int e,unsigned long long frac,unsigned long long whole){int exp=999;double ip;double y=frexp(d(x),&exp);if(u(y)!=f||exp!=e)return 1;y=modf(d(x),&ip);if(u(y)!=frac||u(ip)!=whole)return 2;return 0;}
static int scale(unsigned long long x,int n,unsigned long long y){return u(ldexp(d(x),n))!=y;}
static int rem(unsigned long long x,unsigned long long y,unsigned long long z){return u(fmod(d(x),d(y)))!=z;}
int main(void){int r;
'''
 tests=rows+scales+mods
 src=pre+'\n'.join(f'if((r={t})){{printf("case {i} detail %d\\n",r);return 1;}}' for i,t in enumerate(tests))+r'''
 if(round(0.49999999999999994)!=0.0||round(-0.5)!=-1.0||round(2.5)!=3.0||lround(-2.5)!=-3||!signbit(round(-0.1)))return 3;
 if(!signbit(fmin(0.0,-0.0))||signbit(fmax(0.0,-0.0))||fdim(1,2)!=0||fdim(2,1)!=1)return 4;
 errno=0;if(!isnan(fmod(1,0))||errno!=EDOM)return 5;
 return 42;}
'''
 with tempfile.TemporaryDirectory() as tmp:
  p=Path(tmp);mcc,crt,lib=build(p);(p/'t.c').write_text(src);invoke(mcc,'-c','-I',ROOT/'libc/include',p/'t.c','-o',p/'t.o');invoke(mcc,'--link',p/'t.o',crt,lib,'-o',p/'t.elf');c=CPU((p/'t.elf').read_bytes());k=Kernel(c);got=c.run(limit=12000000,syscall=k.call);assert got==(42,b''),got
 print(f'MCC libm: {len(tests)} binary64 reference cases and rounding/NaN checks PASS')
if __name__=='__main__':main()
