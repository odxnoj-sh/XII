#!/usr/bin/env python3
"""KCC compiler/linker regression; bounded emitted-code interpreter, not QEMU."""
import argparse, os, random, runpy, struct, subprocess, tempfile
from pathlib import Path
from kccemu import execute, CPU
ROOT=Path(__file__).resolve().parent.parent
WIDE=['int main(void){long long x=0x100000000LL;return '
 'sizeof(x)==8&&x+42==0x10000002aLL?42:1;}',
 'int main(void){unsigned long long x=0xffffffffffffffffULL;return '
 'x+1==0?42:1;}',
 'int main(void){long long x=-0x100000000LL;return x-42==-0x10000002aLL?42:1;}',
 'int main(void){unsigned long long x=0xffffffffULL;return '
 'x*x==0xfffffffe00000001ULL?42:1;}',
 'int main(void){unsigned long long x=0xffffffffffffffffULL;return '
 'x/0x100000001ULL==0xffffffffULL&&x%0x100000001ULL==0?42:1;}',
 'int main(void){long long x=-0x100000000LL;return '
 'x/3==-1431655765LL&&x%3==-1?42:1;}',
 'int main(void){long long x=-1;return (x>>33)==-1&&((1ULL<<63)>>63)==1?42:1;}',
 'int main(void){unsigned long long x=1ULL<<40;return '
 '(x&0xffffffff00000000ULL)==x&&(x|42)==x+42&&(x^x)==0?42:1;}',
 'int main(void){long long x=-1;unsigned y=0xffffffffu;return '
 'x<y&&x<0&&y<0x100000000LL?42:1;}',
 'int main(void){long long x=0x100000000LL;return '
 'x&&!!x&&!0ULL&&((x?1:0)==1)?42:1;}',
 'int main(void){long long x=0x100000000LL;return '
 'x++==0x100000000LL&&x==0x100000001LL&&--x==0x100000000LL?42:1;}',
 'int main(void){long long x=0x100000000LL;x+=42;x*=2;x/=2;return '
 'x==0x10000002aLL?42:1;}',
 'int main(void){long long x=0x100000000LL;_Bool b=x;return '
 'b&&(_Bool)x&&(int)x==0?42:1;}',
 'long long x=0x123456789abcdefLL;int main(void){return '
 'x==0x123456789abcdefLL?42:1;}',
 'unsigned long long x=(1ULL<<63)|42;int main(void){return '
 'x==0x800000000000002aULL?42:1;}',
 'long long x=-4294967296LL/3;int main(void){return x==-1431655765LL?42:1;}',
 'long long f(long long a,int b,unsigned long long c){return a+b+c;}int '
 'main(void){return f(0x100000000LL,42,0x100000000ULL)==0x20000002aLL?42:1;}',
 'long long f(long long x){return x+42;}int main(void){long long (*p)(long '
 'long)=f;return p(0x100000000LL)==0x10000002aLL?42:1;}',
 'int main(void){int x=0;long long a=x?0x100000000LL:-1;return a==-1?42:1;}',
 'int main(void){int x=1;long long a=x?-1:0x100000000LL;return a==-1?42:1;}',
 'int main(void){long long x=0x100000000LL;switch(x){case 0:return 1;case '
 '0x100000000LL:return 42;default:return 2;}}',
 'int main(void){long long x=0x100000000LL;long long y=~x;return '
 'y==0xfffffffeffffffffULL&&-x==-4294967296LL?42:1;}',
 'int main(void){int x=1;long long y=0x100000000LL;x+=y;return x+41;}',
 'struct S{char c;long long x;};int main(void){struct S '
 's={42,0x123456789abcdefLL};return '
 'sizeof(s)==12&&s.x==0x123456789abcdefLL?s.c:1;}',
 'struct S{long long x;};struct S f(struct S a){a.x+=2;return a;}int '
 'main(void){struct S a={0x100000028LL};return f(a).x==0x10000002aLL?42:1;}',
 'int main(void){long long x=0x100000000LL;return '
 'sizeof(x*x)==8&&x==0x100000000LL?42:1;}',
 'int main(void){unsigned long long x=0x8000000000000000ULL;return '
 'x/2==0x4000000000000000ULL?42:1;}',
 'int main(void){int x=42;long long '
 'a=1;while(a){a<<=32;if(a==0x100000000LL)break;}return x;}']
ELISION=['struct S{unsigned a[4];int b;};int main(void){struct S s={0},t={1,2,3,4,38};return s.a[0]+s.b+t.a[3]+t.b;}',
 'struct P{int x,y;};struct S{struct P p[2];int z;};struct S g={1,2,3,4,5},h={{{1,2},{3,4}},5};int main(void){return g.p[1].y+h.p[1].y+g.z+h.z+24;}',
 'int g[][2]={1,2,3,4,5};int main(void){int l[][3]={1,2,3,4};return sizeof(g)/sizeof(g[0])*10+g[2][0]+g[2][1]+sizeof(l)/sizeof(l[0])*3+l[1][0]-3;}',
 'struct N{char n[8];int v;};struct N t[]={"ab",10,"cd",30};int main(void){return sizeof(t)==24&&t[1].n[1]==100?t[0].v+t[1].v+2:1;}',
 'struct P{int x,y;};int main(void){struct P a={20,1},b={21,0};struct{struct P p,q;int r;}s={a,b,0};struct P v[]={a,b,1,2};return s.p.x+s.q.x+s.p.y+(sizeof(v)/sizeof(v[0])==4&&v[3].x==0?0:0)+v[2].x-1;}',
 'int a[2][3]={{1,2},3,4,5};int b[3][2]={[1]=20,21,[0]={1,}};int main(void){return a[0][1]+a[1][0]+a[1][2]+b[1][0]+b[1][1]+b[0][0]-10;}',
 'union U{int i;char c[4];};struct S{union U u[2];int z;};struct S s={40,1,1};int main(void){return s.u[0].i+s.u[1].i+s.z;}',
 'int f(void){return 6;}int main(void){int n=7,m[2][2]={n,f(),n*f(),n};return m[1][0];}']
DECLS=['static int f(int),g(void),x=2;int y=1,h(int);int main(void){return f(g())+h(y)-1+x;}static int f(int n){return n*2;}static int g(void){return 20;}int h(int n){return n;}',
 'int main(void){void f(int*);int g(void);int x=0;f(&x);return x+g();}void f(int*p){*p=40;}int g(void){return 2;}',
 'int add(int a,int b){return a+b;}int call(void*p){int(*f)(int,int)=p;return f(40,2);}int main(void){void*p=add;'
 'return p==(void*)add&&call(add)==42?call(p):1;}',
 'void set();typedef void(*any)();any table[]={set};int got;int main(void){int g();set(&got,40);((void(*)(int*,int))table[0])(&got,got+1);'
 'return g()+got;}void set(int*p,int n){*p=n;}int g(){return 1;}']
FLOAT=['int main(void){float x=2.5f;return (int)(x*16.8f);}',
 'int main(void){double x=2.5;return (int)(x*16.8);}',
 'int main(void){double x=100.5,y=58.5;return (int)(x-y);}',
 'int main(void){double x=84.0,y=2.0;return (int)(x/y);}',
 'int main(void){float x=1.5f,y=2.5f;return '
 'x<y&&x<=y&&y>x&&y>=x&&x!=y&&x==1.5f?42:1;}',
 'int main(void){double x=0.0;double y=-x;return !y&&!x&&x==y?42:1;}',
 'int main(void){double x=-42.9;return -(int)x;}',
 'int main(void){float x=42.75f;return (unsigned)x;}',
 'int main(void){double x=0x1p63;unsigned long long y=(unsigned long '
 'long)x;return y==0x8000000000000000ULL?42:1;}',
 'int main(void){double x=(double)0x8000000000000000ULL;return '
 'x==0x1p63?42:1;}',
 'int main(void){unsigned long long x=0xffffffffffffffffULL;double y=x;return '
 'y==0x1p64?42:1;}',
 'int main(void){double x=0x1.fffffffffffffp62;long long y=(long long)x;return '
 'y==9223372036854774784LL?42:1;}',
 'int main(void){float x=16777217;return '
 'x==16777216.0f&&(16777217-16777216.0f)==0?42:1;}',
 'int main(void){double x=0.5;float y=41.5f;return (int)(x+y);}',
 'int main(void){float x=40.0f;return x++==40.0f&&++x==42.0f?42:1;}',
 'int main(void){double x=40.0;x+=2;x*=2;x/=2;return (int)x;}',
 'int main(void){double x=42.9;return x? (int)x:1;}',
 'int main(void){double x=-0.0;_Bool b=x;return !b&&(_Bool)0.5?42:1;}',
 'double f(float a,double b,int c){return a+b+c;}int main(void){return '
 '(int)f(20.5f,20.5,1);}',
 'double f(double x){return x+2.0;}int main(void){double (*p)(double)=f;return '
 '(int)p(40.0);}',
 'double x=1.5+2.5;float y=(float)38;int main(void){return (int)(x+y);}',
 'int g=(int)42.9;int main(void){return g;}',
 'double x=0x1.8p5;int main(void){return (int)x-6;}',
 'int main(void){double x=.5;float y=4.2e1f;return x==0.5&&(int)y==42?42:1;}',
 'int main(void){double x=0.0/0.0;return '
 'x!=x&&!(x==x)&&!(x<1)&&!(x>1)&&!(x<=1)&&!(x>=1)&&x?42:1;}',
 'int main(void){double x=1.0/0.0;return x>1e300?42:1;}',
 'int main(void){double x=0x1p-1074;return x>0&&x*2==0x1p-1073?42:1;}',
 'int main(void){float x=0x1p-149f;return x>0&&x*2==0x1p-148f?42:1;}',
 'int main(void){int n=1;double x=n?42:0.0;return (int)x;}',
 'int main(void){int n=0;double x=n?0.0:42;return (int)x;}',
 'int main(void){double x=0;while(x<42)x++;return (int)x;}',
 'int main(void){double a=42;return '
 'sizeof(a)==8&&sizeof(float)==4&&_Alignof(double)==4?(int)a:1;}',
 'int main(void){double x=0x1p64-2048.0;unsigned long long y=(unsigned long '
 'long)x;return y==0xfffffffffffff800ULL?42:1;}',
 'int main(void){double x=2147483648.75;unsigned y=x;return '
 'y==2147483648u?42:1;}',
 'int main(void){long long x=-9223372036854775807LL-1;double y=x;return '
 'y==-0x1p63?42:1;}',
 'int main(void){float x=-0.0f;union U {float f;unsigned u;} a={x};return '
 'a.u==0x80000000u?42:1;}']
AGG=['struct S{char x[3];};int f(struct S a){a.x[0]=1;return a.x[1]+a.x[2];}int '
 'main(void){struct S s={{2,20,20}};return f(s)+s.x[0];}',
 'struct S{int a,b;};struct S f(struct S a,int n){a.a+=n;return a;}int '
 'main(void){struct S a={10,20};return f(f(a,4),8).a+20;}',
 'union U{int x;char c[4];};union U f(union U a){a.x+=2;return a;}int '
 'main(void){union U a={40};return f(a).x;}',
 'struct S{int x;};struct S f(struct S a){a.x+=2;return a;}int '
 'main(void){struct S (*p)(struct S)=f;struct S a={40};return p(a).x;}',
 'struct S{int x;};struct S f(int n){struct S a={42};if(n)return f(n-1);return '
 'a;}int main(void){return f(5).x;}',
 'struct S{int x;};int f(struct S a,int b,struct S c){return a.x+b+c.x;}int '
 'main(void){struct S a={10},b={20};return f(a,12,b);}',
 'struct S{int x;};int main(void){struct S a={1},b={42},c; c=1?b:a;return '
 'c.x;}',
 'int main(void){int x=0;return (x=40,x+=2,x);}',
 'int main(void){struct S{int x;};struct S a={42};{struct S{char x;};struct S '
 'b={1};if(sizeof(b)!=1)return 1;}return a.x;}',
 'struct S{int x;};int f(struct S *p){return p->x;}int main(void){return '
 'f(&(struct S){42});}',
 '_Static_assert(sizeof(long long)==8,"wide");struct S{char a;double '
 'b;};_Static_assert(__builtin_offsetof(struct S,b)==4,"layout");int '
 'main(void){return 42;}',
 'int a[3]={1,42,3};int *p=a+1;int main(void){return *p;}',
 'struct S{int a,b;};struct S s={1,42};int *p=&s.b;int main(void){return *p;}',
 'int f(int n,...){char *p=(char*)&n+4;return (int)*(double*)p+(int)*(long '
 'long*)(p+8)+n;}int main(void){return f(2,20.0f,20LL);}']

def run(sanitize=False):
    with tempfile.TemporaryDirectory(prefix='kcc-full-') as td:
        d=Path(td)
        (d/'shim.h').write_text(runpy.run_path(str(ROOT/'tests/editorcompilertest.py'))['SHIM'])
        (d/'host.c').write_text((ROOT/'user/kcc.c').read_text().replace('#include "u.h"','#include "shim.h"').replace('#include "../ports/kcc-version.h"',f'#include "{ROOT}/ports/kcc-version.h"').replace('struct stat ','struct mxstat '))
        flags=['-O2'] if not sanitize else ['-O1','-g','-fsanitize=address,undefined','-fno-sanitize-recover=all','-fno-omit-frame-pointer','-no-pie']
        subprocess.run(['cc',*flags,str(d/'host.c'),'-o',str(d/'kcc')],check=True)
        env=dict(os.environ,ASAN_OPTIONS='detect_leaks=0:abort_on_error=1',UBSAN_OPTIONS='halt_on_error=1')
        def cmd(*args,ok=True):
            p=subprocess.run([str(d/'kcc'),*args],cwd=d,env=env,capture_output=True,timeout=15)
            assert p.returncode in (0,1,2) and (p.returncode==0)==ok and b'runtime error:' not in p.stderr and b'AddressSanitizer' not in p.stderr,(args,p.returncode,p.stderr)
            return p.stdout
        def compile(name,s,obj=False,ok=True):
            (d/(name+'.c')).write_text(s);out=name+('.o' if obj else '.elf');cmd(*(['-c'] if obj else []),name+'.c','-o',out,ok=ok)
            assert (d/out).exists()==ok
            return out
        def result(p,want=42):
            assert CPU((d/p).read_bytes()).run(limit=2000000)==(want,b''),p
        for group,cases in [('wide',WIDE),('float',FLOAT),('aggregate',AGG),('declaration',DECLS),('elision',ELISION)]:
            for i,s in enumerate(cases):
                try: result(compile(group+str(i),s))
                except Exception as e:raise AssertionError((group,i,s)) from e
            print(group,len(cases),'generated ELF32 programs: PASS',flush=True)
        result(compile('staticstr','int f(int i){static const char *s[]={"abc","xyz"};static const char *p="hello";return s[i][0]+p[0]-182;}int main(void){return f(1);}'))
        print('Block-scope static string pointer initializers: PASS',flush=True)


        for i, source in enumerate((
            'static unsigned long long dead(unsigned long long x){return x*3ULL;}'
            'unsigned long long keep(unsigned long long x){return x+2ULL;}'
            'int main(void){return keep(40ULL)==42ULL?42:1;}',
            'unsigned long long first(unsigned long long x){return x+1ULL;}'
            'static int dead(int x){return x*23+19;}'
            'unsigned long long last(unsigned long long x){return x*2ULL;}'
            'int main(void){return last(first(20ULL))==42ULL?42:1;}'
        )):
            obj=compile('wideprune'+str(i),source,True)
            out='wideprune'+str(i)+'.elf'
            cmd('--link',obj,'-o',out);result(out)
            cmd('--archive',obj,'-o','wideprune'+str(i)+'.mxa')
            cmd('--link','wideprune'+str(i)+'.mxa','-o',out+'.archive');result(out+'.archive')
        print('Shared 64-bit helper relocation after object pruning and archive linking: PASS',flush=True)
        a=compile('main','struct S{int x;};struct S f(struct S,int);extern int arr[];int main(void){struct S s={20};return f(s,arr[1]).x;}',True)
        b=compile('f','struct S{int x;};int g(int);struct S f(struct S s,int n){s.x=g(s.x+n);return s;}',True)
        c=compile('g','int arr[]={0,20};int g(int n){return n+2;}',True)
        u=compile('unused','int missing(void);int unused(void){return missing();}',True)
        cmd('--archive',c,u,'-o','first.mxa');cmd('--archive',b,'-o','second.mxa')
        for i,order in enumerate(((a,'first.mxa','second.mxa'),('second.mxa','first.mxa',a),(a,b,c))):
            out='link'+str(i);cmd('--link',*order,'-o',out);result(out)
        t=compile('tent','int x;int main(void){return x;}',True);t2=compile('strong','int x=42;',True)
        cmd('--link',t,t2,'-o','tentative');result('tentative')
        l=compile('live','extern int (*table[])(void);extern int big[];extern int one;int main(void){static int zero[500];big[2999]=one;return table[1]()+zero[499]+big[2999]-1;}',True)
        k=compile('kept','int missing(void);int big[3000];int one=1;static int f(void){return 1;}static int g(void){return 42;}int dead(void){return missing();}int (*deadtable[])(void)={dead};int (*table[])(void)={f,g};',True)
        cmd('--link',l,k,'-o','pruned');result('pruned');raw=(d/'pruned').read_bytes();filesz,memsz=struct.unpack_from('<II',raw,100)
        assert filesz<200 and memsz>=14000,(filesz,memsz)
        cmd('--link',compile('needs','int missing(void);int main(void){return missing();}',True),'-o','undefined',ok=False)
        print('link-time pruning of unreachable code and data, zero data left out of the file: PASS',flush=True)
        for i,blob in enumerate((b'MXL1',b'MXL1\x01\0\0\0\xff\xff\xff\xff',(d/'first.mxa').read_bytes()+b'X')):
            (d/'bad.mxa').write_bytes(blob);cmd('--link',a,'bad.mxa','second.mxa','-o','bad'+str(i),ok=False);assert not (d/('bad'+str(i))).exists()
        cmd('--link',a,'second.mxa','-o','missing',ok=False)
        print('archive selection, cross-unit aggregate/incomplete array/tentative and malformed archive: PASS',flush=True)
        (d/'header.h').write_text('#pragma once\n#define VALUE 42\nint marker;\n')
        s='#line 100 "logical.c"\n#include "header.h"\n#include "./header.h"\n#define SUM(a,b) a /* hi\nthere */ + b\nint main(void){return SUM(20,22);}'
        result(compile('pp',s));(d/'line.c').write_text('#line 42 "logical.c"\n__LINE__ __FILE__\n')
        assert cmd('-E','line.c').split()==[b'42',b'"logical.c"']
        print('pragma once, physical include path, #line and multiline comments: PASS',flush=True)
        rng=random.Random(0x4d584336)
        for i in range(8):
            checks=[]
            for j in range(8):
                a=rng.getrandbits(64);op=rng.choice(['+','-','*','/','%','^','&','|','<<','>>','<','>']);b=rng.randrange(64) if op in ('<<','>>') else rng.randrange(1,2**64)
                want=eval(f'{a} {"//" if op=="/" else op} {b}')&((1<<64)-1)
                checks.append(f'if(({a}ULL {op} {b}ULL)!={want}ULL)return {j+1};')
            result(compile('rand'+str(i),'int main(void){'+''.join(checks)+'return 42;}'))
        print('64 seeded wide arithmetic comparisons: PASS',flush=True)

        for typ,suffix,limits in [('float','f',(-40,35)),('double','',(-300,300))]:
            values=['0.0','-0.0','1.0','0.1','0x1.8p-10','0x1.fffffep10']
            values += [f'{rng.randrange(1,10**12)}.{rng.randrange(10**8):08d}e{rng.randint(*limits)-12}' for _ in range(48)]
            values += ['0x1p-149','0x1.fffffep127','0x1p-150'] if typ=='float' else ['0x1p-1074','0x1.fffffffffffffp1023','0x1p-1075']
            code=f'{typ} a[]={{'+','.join(v+suffix for v in values)+'};int main(void){return 42;}'
            out=compile('lit',code);raw=(d/out).read_bytes();phoff=struct.unpack_from('<I',raw,28)[0];pn=struct.unpack_from('<H',raw,44)[0]
            for j in range(pn):
                pt,off,va,pa,fs,ms,flags,align=struct.unpack_from('<8I',raw,phoff+j*32)
                if flags&2:actual=raw[off:off+fs];break
            else:raise AssertionError('missing data segment')
            subprocess.run(['cc','-m32','-fno-pie','-fno-pic','-fno-common','-w','-c',str(d/'lit.c'),'-o',str(d/'oracle.o')],check=True)
            subprocess.run(['objcopy','--only-section=.data','-O','binary',str(d/'oracle.o'),str(d/'oracle.bin')],check=True)
            want=(d/'oracle.bin').read_bytes();assert actual[:len(want)]==want,(typ,actual.hex(),want.hex())
            (d/out).unlink()
        print('114 decimal/hex floating initializer byte comparisons with GCC i386: PASS',flush=True)
        bad=['int f();char*f(int a){return 0;}int main(void){return 0;}','int main(void){long double x=0;return 0;}','int main(void){int n=3;int a[n];return 0;}','struct S{int x;};int main(void){struct S a;return a+1;}','int main(void){return 0x10000000000000000ULL;}','int main(void){return sizeof(void);}','int main(void){return 1e999999;}']
        for i,s in enumerate(bad):compile('invalid'+str(i),s,ok=False)
        print(len(bad),'unsupported/invalid sources rejected: PASS',flush=True)
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('--sanitize',action='store_true');run(p.parse_args().sanitize)
