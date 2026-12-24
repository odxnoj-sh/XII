#!/usr/bin/env python3
"""Host tests of the actual ed and kcc sources with a POSIX I/O shim.
This does not execute generated XII machine code or test its kernel.
"""
from pathlib import Path
import subprocess, tempfile, struct, os
ROOT = Path(__file__).resolve().parent.parent
SHIM = r'''
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
/* Mirror the native stat structure, retaining the host stat for POSIX I/O. */
typedef unsigned int uint;
typedef unsigned char uchar;
enum { REG=1, DIR, DEV, INFO, FIFO };
enum { RD=0, WR=1, RW=2, CREATE=4, TRUNC=8, APPEND=16, EXCL=32 };
enum { GETPID=9, WRITE=2, EXIT=8, CHMOD=21, UNLINK=16, RENAME=26, ISATTY=24 };
struct mxstat { int type,mode,size,links,ino; };
static int mxstat(const char*p,struct mxstat*s){struct stat st;if(stat(p,&st)<0)return -1;*s=(struct mxstat){S_ISREG(st.st_mode)?REG:DIR,st.st_mode,st.st_size,st.st_nlink,st.st_ino};return 0;}
static int mxopen(const char*p,int f){int x=(f&3);if(f&CREATE)x|=O_CREAT;if(f&TRUNC)x|=O_TRUNC;if(f&APPEND)x|=O_APPEND;if(f&EXCL)x|=O_EXCL;return open(p,x,0644);}
static int mxsend(int fd,const void *s,int n){if(fd>2&&getenv("MX_FAIL_WRITE"))return -1;while(n){int k=write(fd,s,n);if(k<=0)return -1;s=(const char*)s+k;n-=k;}return 0;}
static int mxsys(int n,uintptr_t a,uintptr_t b,uintptr_t c){(void)c;switch(n){case GETPID:return getpid();case CHMOD:return chmod((const char*)a,b);case UNLINK:return unlink((const char*)a);case RENAME:return rename((const char*)a,(const char*)b);default:return -1;}}
#define S(n,a,b,c) mxsys(n,(uintptr_t)(a),(uintptr_t)(b),(uintptr_t)(c))
#define open(p,f) mxopen(p,f)
#define stat(p,s) mxstat(p,s)
#define getline mxgetline
#define send mxsend
static int len(const char*s){return strlen(s);}
static int eq(const char*a,const char*b){return !strcmp(a,b);}
static int put(int fd,const char*s){return mxsend(fd,s,strlen(s));}
static void number(int fd,uint n){char b[16];snprintf(b,sizeof b,"%u",n);put(fd,b);}
'''

def run():
    os.environ['ASAN_OPTIONS']='detect_leaks=0'
    with tempfile.TemporaryDirectory() as td:
        d = Path(td)
        rt=(ROOT/'user/rt.c').read_text()
        shared=''.join(rt[(i:=rt.index(start)):rt.index('\n}\n',i)+3] for start in ('int copystr(','void copybytes(','int reserve(','char *duplicate(','char *readfile('))
        (d/'shim.h').write_text(SHIM+shared)
        for name in ('ed','kcc'):
            s=(ROOT/'user'/f'{name}.c').read_text().replace('#include "u.h"','#include "shim.h"').replace('#include "../ports/kcc-version.h"',f'#include "{ROOT}/ports/kcc-version.h"').replace('struct stat ', 'struct mxstat ')
            (d/f'{name}.c').write_text(s)
            subprocess.run(['gcc','-O1','-g','-fsanitize=address,undefined','-fno-sanitize-recover=all','-w',str(d/f'{name}.c'),'-o',str(d/name)],check=True)
        def ed(script, env=None):
            return subprocess.run([str(d/'ed'),str(d/'text')],input=script,text=True,capture_output=True,env=env)
        (d/'text').write_bytes(b'first\nsecond\n')
        r=ed('1,2n\n2c\nnew\n.\nw\nq\n')
        assert r.returncode==0 and r.stdout=='1\tfirst\n2\tsecond\n10\n' and (d/'text').read_bytes()==b'first\nnew\n',r
        r=ed('a\nthird\n.\nw\nq\nQ\n',dict(os.environ,MX_FAIL_WRITE='1'))
        assert r.returncode==0 and r.stderr=='?\n?\n' and (d/'text').read_bytes()==b'first\nnew\n' and not list(d.glob('.ed-*')),r
        (d/'text').write_bytes(b'last')
        r=ed('a\nnext\n.\nw\nq\n')
        assert r.returncode==0 and (d/'text').read_bytes()==b'last\nnext\n',r
        r=ed('a\nbad\0line\nq\n.\nQ\n')
        assert r.returncode==0 and r.stderr=='?\n' and (d/'text').read_bytes()==b'last\nnext\n',r
        r=ed('1c\nbad\0line\n.\nw\nq\n')
        assert r.returncode==0 and r.stderr=='?\n' and (d/'text').read_bytes()==b'last\nnext\n',r
        big=''.join(f'{i}\n' for i in range(100000))+'y'*300000
        (d/'text').write_text(big)
        r=ed('1,10d\n99990p\n$i\nlast but one\n.\n99989,$n\nw\nq\n')
        assert r.returncode==0 and r.stdout.startswith('99999\n') and '99991\tlast but one\n' in r.stdout,r.stdout[-200:]
        assert (d/'text').read_text()==big[20:].replace('y'*300000,'last but one\n'+'y'*300000),'100000 lines saved wrong'
        print('ed: line replacement, numbered output, safe save failure, unterminated line, NULs, 100000 lines and edit rollback: PASS')
        good=[
            'int main(void){return 42;}',
            'int f(int n){if(n<2)return 1;return n*f(n-1);}int main(void){return f(5);}',
            "int main(void){int a[64],i,s=0;for(i=0;i<64;i=i+1)a[i]=i&0xf;for(i=0;i<64;i=i+1){if(i==2)continue;if(i==5)break;s=s+a[i];}if(s==8&&(a[63]^0xf)==0&&('A'|1)==65&&~0==-1)return 43;return 99;}",
            'int main(void){int a[1023],i=1;a[0]=2;a[i]=a[a[0]-1];return a[1];}',
            'int main(void){int i=0,j=0;for(;;){i=i+1;while(j<4){j=j+1;continue;}if(i==3)break;}return i+j;}',
        ]
        bad=['int main(void){break;}', 'int main(void){continue;}', 'int main(void){int a[0];return 0;}', 'int main(void){int a[4097];return 0;}', 'int main(void){int a[4];a=1;return 0;}', 'int main(void){int a;return a[0];}', 'int main(void){int a[2];return a[1;}', "int main(void){return 'ab';}", 'int main(void){return 0x;}', 'int main(void){return 0x10000000000000000ULL;}', 'int main(void){int a[2]=1;return 0;}', 'int main(void){return missing;}']
        def cc(s, outfile):
            (d/'test.c').write_text(s)
            return subprocess.run([str(d/'kcc'),str(d/'test.c'),'-o',str(outfile)],capture_output=True)
        for i,s in enumerate(good):
            dest=d/f'good{i}';r=cc(s,dest);assert r.returncode==0,r.stderr
            b=dest.read_bytes();assert b[:7]==b'\x7fELF\x01\x01\x01' and struct.unpack_from('<H',b,18)[0]==3
            assert struct.unpack_from('<I',b,68)[0]==len(b)
            assert 0x40000054<=struct.unpack_from('<I',b,24)[0]<0x40000000+len(b)
            assert cc(s,dest).returncode==1 and dest.read_bytes()==b
        for i,s in enumerate(bad):
            dest=d/f'bad{i}';r=cc(s,dest);assert r.returncode==1 and not dest.exists(),(s,r)
        print(f'kcc: {len(good)} valid and {len(bad)} invalid sources; ELF headers and output protection: PASS')
        print('Generated i386 code execution remains a guest acceptance test.')

if __name__=='__main__':run()
