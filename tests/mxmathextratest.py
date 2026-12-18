#!/usr/bin/env python3
"""Independent binary64 oracle tests plus Picolibc bytewise port checks."""
from pathlib import Path as _Path
import sys as _sys
_sys.path.append(str(_Path(__file__).resolve().parent.parent / "tools"))
import math, random, struct, tempfile
from pathlib import Path
from mxlibc import ROOT, build, invoke
from mxlibctest import Kernel
from mccemu import CPU

def lit(x):return f'0x{struct.unpack("<Q",struct.pack("<d",x))[0]:016x}ULL'
SOURCE=r'''#include <math.h>
#include <string.h>
#include <errno.h>
#include <stdio.h>
union B {double d;unsigned long long u;};
static double d(unsigned long long u){union B b;b.u=u;return b.d;}
static int closeval(double a,double b){
 if(a==b)return a!=0||signbit(a)==signbit(b);
 if(isnan(b))return isnan(a);
 if(!isfinite(a)||!isfinite(b))return 0;
 double e=fabs(a-b),m=fabs(b);
 return e<=4.0e-15*m||e<=d(2ULL);
}
static int strings(void){
 char b[10],s[]="abc";memset(b,'X',sizeof(b));
 if(stpcpy(b,s)!=b+3||strcmp(b,s)||b[4]!='X')return 1;
 memset(b,'X',sizeof(b));if(stpncpy(b,"a",4)!=b+1||memcmp(b,"a\0\0\0X",5))return 2;
 if(stpncpy(b,"abc",2)!=b+2||memcmp(b,"ab",2))return 3;
 b[0]='X';if(stpncpy(b,"abc",0)!=b||b[0]!='X')return 4;
 if(strchrnul(s,'b')!=s+1||strchrnul(s,'z')!=s+3||strchrnul(s,0)!=s+3)return 5;
 return 0;
}
int main(void){
 if(strings())return 1;
 errno=0;if(!isnan(log(-1.0))||errno!=EDOM)return 2;
 errno=0;if(!isinf(log(0.0))||log(0.0)>0||errno!=ERANGE)return 3;
 errno=0;if(!isinf(exp(1000.0))||errno!=ERANGE)return 4;
 errno=0;if(exp(-1000.0)!=0.0||errno!=ERANGE)return 5;
 if(!signbit(cbrt(-0.0))||!signbit(expm1(-0.0))||!signbit(log1p(-0.0)))return 6;
 if(!isinf(hypot(d(0x7ff8000000000000ULL),HUGE_VAL)))return 7;
'''
def generate():
 rng=random.Random(3892);rows=[]
 def add(name,args,ref):rows.append((name,args,ref))
 for x in [-745,-744,-700,-20,-1,-0.5,-1e-20,-0.0,0.0,1e-20,0.5,1,20,700,709]+[rng.uniform(-709,709) for _ in range(48)]:
  add('exp',[x],math.exp(x));add('expm1',[x],math.expm1(x))
 for x in [5e-324,1e-310,1e-300,0.5,0.9999999999999999,1.0,1.0000000000000002,2,10,1e300]+[math.ldexp(rng.uniform(.5,1),rng.randrange(-1070,1024)) for _ in range(48)]:
  for name in ('log','log2','log10'):add(name,[x],getattr(math,name)(x))
 for x in [-.9999999999999999,-.5,-.25,-1e-20,-5e-324,-0.0,0.0,5e-324,1e-20,.25,.5,1,1e300]+[rng.uniform(-.99,10) for _ in range(30)]:add('log1p',[x],math.log1p(x))
 for x in [-1e308,-1e-300,-5e-324,-27,-0.0,0.0,5e-324,27,1e308]+[math.ldexp(rng.uniform(-1,1),rng.randrange(-1070,1024)) for _ in range(40)]:add('cbrt',[x],math.cbrt(x))
 for x,y in [(0,0),(3,4),(1e308,1e308),(5e-324,5e-324),(1e-300,1e300)]+[(math.ldexp(rng.uniform(-1,1),rng.randrange(-1070,1024)),math.ldexp(rng.uniform(-1,1),rng.randrange(-1070,1024))) for _ in range(40)]:add('hypot',[x,y],math.hypot(x,y))
 return rows

def main():
 rows=generate()
 # Keep MCC translation units and stack frames bounded.
 with tempfile.TemporaryDirectory() as tmp:
  p=Path(tmp);mcc,crt,lib=build(p)
  for off in range(0,len(rows),48):
   src=SOURCE
   for i,(name,args,ref) in enumerate(rows[off:off+48],off):
    params=','.join('d('+lit(a)+')' for a in args)
    src+=f'if(!closeval({name}({params}),d({lit(ref)}))){{printf("case {i} {name}\\n");return 8;}}\n'
   src+='return 42;}\n';(p/'t.c').write_text(src)
   (p/'t.o').unlink(missing_ok=True);(p/'t.elf').unlink(missing_ok=True)
   invoke(mcc,'-c','-I',ROOT/'libc/include',p/'t.c','-o',p/'t.o');invoke(mcc,'--link',p/'t.o',crt,lib,'-o',p/'t.elf');c=CPU((p/'t.elf').read_bytes());k=Kernel(c);got=c.run(limit=20000000,syscall=k.call);assert got==(42,b''),got
 print(f'MCC additional libm: {len(rows)} independent binary64 reference cases; special values and three Picolibc string APIs PASS')
if __name__=='__main__':main()
