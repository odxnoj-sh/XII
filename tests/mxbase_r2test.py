#!/usr/bin/env python3
"""Exercise the additional sbase commands and Picolibc branches on MCC i386."""
from pathlib import Path as _Path
import sys as _sys
_sys.path.append(str(_Path(__file__).resolve().parent.parent / "tools"))
from mxlibctest import Kernel, ABI
from mccemu import CPU
from mxlibc import ROOT,build,invoke
from pathlib import Path
import tempfile

class Filesystem(Kernel):
    def __init__(self,cpu):
        super().__init__(cpu)
        self.files['/a']=bytearray(b'alpha\n');self.ids['/a']=10
        self.dirs={'/':1,'/tmp':20,'/tmp/sub':21,'/alias':20}
        self.cwd='/tmp';self.stop_after=None
    def call(self,c,n,a,b,d):
        if n==13:
            data=self.cwd.encode()+b'\0'
            if b<len(data):return -1
            mem,i=c.region(a,len(data),2);mem[i:i+len(data)]=data;return 0
        if n==14:
            p=self.cstr(c,a)
            if p in self.dirs:
                for i,x in enumerate((2,0o755,0,1,self.dirs[p])):c.write(b+i*4,x)
                return 0
        if n==ABI['LINK']:
            p,q=self.cstr(c,a),self.cstr(c,b)
            if p not in self.files or q in self.files or q in self.dirs:return -1
            self.files[q]=self.files[p];self.ids[q]=self.ids[p];return 0
        if n==16:
            p=self.cstr(c,a)
            if p not in self.files:return -1
            del self.files[p];del self.ids[p];return 0
        if n==22:
            p=self.cstr(c,a)
            if p=='/' or p not in self.dirs or any(q.startswith(p+'/') for q in (*self.dirs,*self.files)):return -1
            del self.dirs[p];return 0
        if n==2 and a==1 and self.stop_after is not None:
            remaining=self.stop_after-len(c.out)
            if remaining<=0:raise Halt
            d=min(d,remaining)
        return super().call(c,n,a,b,d)

class Halt(Exception):
    pass

def extended(out):
    count=0
    def test(name,args,rc=0,want=None,env=(),stop=None,verify=None,infinite=False):
        nonlocal count
        cpu=CPU(out['sbase-'+name].read_bytes(),argv=[name.encode(),*[x.encode() for x in args]],env=[x.encode() for x in env]);k=Filesystem(cpu);k.stop_after=stop
        try:
            status,stdout=cpu.run(limit=5000000,syscall=k.call)
        except Halt:
            status,stdout=None,bytes(cpu.out)
            assert infinite,(name,args,'unexpected write halt')
        assert status==rc,(name,args,status,stdout)
        if want is not None:assert stdout==want,(name,args,stdout,want)
        if verify:assert verify(k),(name,args,k.files,k.dirs)
        count+=1
    test('pwd',[],want=b'/tmp\n')
    test('pwd',['-P'],env=['PWD=/alias'],want=b'/tmp\n')
    test('pwd',['-L'],env=['PWD=/alias'],want=b'/alias\n')
    test('pwd',[],env=['PWD=/bad'],want=b'/tmp\n')
    # Upstream pwd.c has no operand check at this pinned commit and ignores
    # extra arguments; the former adapted copy rejected them.
    test('pwd',['extra'],want=b'/tmp\n')
    test('printenv',[],env=['X=1','Y=2'],want=b'X=1\nY=2\n')
    test('printenv',['Y','X'],env=['X=1','Y=2'],want=b'2\n1\n')
    test('printenv',['MISSING'],rc=1,want=b'')
    test('printenv',['X'],env=['X='],want=b'\n')
    test('unlink',['/a'],verify=lambda k:'/a' not in k.files)
    test('unlink',['/missing'],rc=1)
    test('unlink',['/tmp'],rc=1,verify=lambda k:'/tmp' in k.dirs)
    test('unlink',[],rc=1)
    test('link',['/a','/b'],verify=lambda k:k.files['/a'] is k.files['/b'] and k.ids['/a']==k.ids['/b'])
    test('link',['/a','/a'],rc=1)
    test('link',['/missing','/b'],rc=1)
    test('link',['/tmp','/b'],rc=1)
    test('rmdir',['/tmp/sub'],verify=lambda k:'/tmp/sub' not in k.dirs and '/tmp' in k.dirs)
    test('rmdir',['-p','/tmp/sub'],verify=lambda k:'/tmp/sub' not in k.dirs and '/tmp' not in k.dirs)
    test('rmdir',['/tmp'],rc=1,verify=lambda k:'/tmp/sub' in k.dirs)
    test('rmdir',['/missing'],rc=1)
    test('rmdir',['/'],rc=1)
    # Upstream yes intentionally never exits and does not stop on a failed
    # write.  The model halts at the write boundary to inspect the prefix.
    test('yes',[],infinite=True,stop=10,want=b'y\n'*5,rc=None)
    test('yes',['abc'],infinite=True,stop=16,want=b'abc\n'*4,rc=None)
    test('yes',['a','b'],infinite=True,stop=6,want=b'a\n'*3,rc=None)
    print(f'sbase r2: {count} additional execution/error scenarios PASS (syscall model)',flush=True)

SOURCE=r'''#include <string.h>
#include <stdlib.h>
#include <limits.h>
int main(void){
    char a[20]; unsigned char b[2],c[2]; int i,n;
    for(n=0;n<8;n++){
        memset(a,99,sizeof a);
        if(strncpy(a,"abc",n)!=a)return 1;
        for(i=0;i<20;i++)if(a[i]!=(i<n?(i<3?"abc"[i]:0):99))return 2;
    }
    strcpy(a,"ab");if(strcat(a,"cd")!=a||strcmp(a,"abcd"))return 3;
    if(strcat(a,"")!=a||strcmp(a,"abcd"))return 4;
    for(i=0;i<256;i++){
        b[0]=i;b[1]=0;c[0]=(i+1)&255;c[1]=0;
        if(strncmp((char*)b,(char*)c,0))return 5;
        if((strncmp((char*)b,(char*)c,1)>0)!=(i==255))return 6;
    }
    if(strncmp("abc","abd",2)||strncmp("abc","abd",3)>=0)return 7;
    if(strncmp("","",100))return 8;
    strcpy(a,"abcxyz");if(strpbrk(a,"zx")!=a+3||strpbrk(a,"q")||strpbrk(a,""))return 9;
    if(strpbrk("","a"))return 10;
    strcpy(a,"ab");if(strncat(a,"cdef",2)!=a||strcmp(a,"abcd"))return 11;
    if(strncat(a,"xx",0)!=a||strcmp(a,"abcd"))return 12;
    for(n=0;n<8;n++){
        memset(a,99,sizeof a);if(strlcpy(a,"abc",n)!=3)return 13;
        if(n>0&&a[n<4?n-1:3])return 14;
        if(n==0&&a[0]!=99)return 15;
        if(n<20&&a[n]!=99)return 16;
    }
    strcpy(a,"ab");if(strlcat(a,"cdef",4)!=6||strcmp(a,"abc"))return 17;
    if(strlcat(a,"x",2)!=3||strcmp(a,"abc"))return 18;
    if(strlcat(a,"",20)!=3)return 19;
    char *p=strdup("hello");if(!p||strcmp(p,"hello"))return 20;free(p);
    p=strndup("hello",2);if(!p||strcmp(p,"he"))return 21;free(p);
    p=strndup("hello",0);if(!p||*p)return 22;free(p);
    for(i=0;i<256;i++){
        b[0]=i;b[1]=(i+1)&255;
        memset(a,99,20);if(memccpy(a,b,i+256,2)!=a+1||((unsigned char*)a)[0]!=i||a[1]!=99)return 23;
        if(memccpy(a,b,(i+2)&255,2)||memcmp(a,b,2))return 24;
        if(memccpy(a,b,i,0))return 25;
        if(mempcpy(a,b,2)!=a+2||memcmp(a,b,2)||mempcpy(a,b,0)!=a)return 26;
    }
    for(i=-19;i<=19;i+=19)for(n=-3;n<=3;n++)if(n){
        div_t q=div(i,n);ldiv_t l=ldiv(i,n);lldiv_t w=lldiv(i,n);
        if(q.quot!=i/n||q.rem!=i%n||l.quot!=q.quot||l.rem!=q.rem||w.quot!=q.quot||w.rem!=q.rem)return 27;
    }
    lldiv_t big=lldiv(-1234567890123456LL,97LL);
    if(big.quot*97LL+big.rem!=-1234567890123456LL||big.rem>0||big.rem<=-97)return 28;
    return 42;
}'''
def main():
    with tempfile.TemporaryDirectory(prefix='mxbase-r2-') as t:
        d=Path(t);mcc,crt,lib=build(d);p=d/'test.c';p.write_text(SOURCE)
        invoke(mcc,'-c','-I',ROOT/'libc/include',p,'-o',d/'test.o');invoke(mcc,'--link',d/'test.o',crt,lib,'-o',d/'test')
        c=CPU((d/'test').read_bytes());k=Filesystem(c);got=c.run(limit=4000000,syscall=k.call);assert got==(42,b''),got
        print('Picolibc r2: 14 additional functions PASS, 8 copy lengths, 256 byte cases and 18 signed division cases across 3 types',flush=True)
if __name__=='__main__':main()
