#!/usr/bin/env python3
"""KCC-generated machine-code libc tests with bounded syscall simulation.
Not a XII kernel or QEMU test. Every library object is compiled with KCC.
"""
from pathlib import Path as _Path
import sys as _sys
_sys.path.append(str(_Path(__file__).resolve().parent.parent / "tools"))
import argparse, tempfile, struct, re
from pathlib import Path
from mxlibc import ROOT,build,invoke
from kccemu import CPU,sx
ABI={k:int(v) for k,v in re.findall(r"^#define MX_SYS_(\w+) (\d+)$",(ROOT/"libc/include/mxabi.h").read_text(),re.M)}
class Kernel:
    def __init__(self,cpu):
        self.hostname=b"xii"
        self.files={'/data':bytearray(b'abcdef\nxyz'),'/kern/rtc':bytearray(b'2024-02-29 12:34:56\n'),'/proc/self/stat':bytearray(b'pid 2\ncpu_ticks 42\n')}
        self.ids={p:i+1 for i,p in enumerate(self.files)};self.fds={};self.closed=set();self.written=bytearray();self.short=3;self.failwrite=False
        self.base=(max(hi for lo,hi,b,f in cpu.mem if hi<0x43ff0000)+4095)&~4095;self.brk=self.base;self.cap=65536
        self.heap=bytearray(self.cap);cpu.mem.append((self.base,self.base+self.cap,self.heap,6))
    def cstr(self,c,a):
        b=bytearray()
        for i in range(192):
            x=c.read(a+i,1)
            if not x:return b.decode()
            b.append(x)
        raise AssertionError('unterminated path')
    def call(self,c,n,a,b,d):
        if n==ABI.get("HOSTNAME"):
            if d==1:
                if not 1<=b<=64:return -22
                m,i=c.region(a,b,4);name=bytes(m[i:i+b])
                if any(x<33 or x>126 for x in name):return -22
                self.hostname=name;return 0
            if d:return -22
            name=self.hostname+b"\0"
            if b<len(name):return -36
            m,i=c.region(a,len(name),2);m[i:i+len(name)]=name;return 0
        if n in (ABI.get("STATX"),ABI.get("FSTATX"),ABI.get("LSTATX")):
            rc=self.call(c,14 if n in (ABI.get("STATX"),ABI.get("LSTATX")) else ABI["FSTAT"],a,b,d)
            if not rc:c.write(b+20,0);c.write(b+24,0)
            return rc
        if n==ABI.get("ACCESSX"):
            addr=self.base+self.cap-32;old=[c.read(addr+i*4,4) for i in range(5)]
            try:
                rc=self.call(c,14,a,addr,0)
                return rc if rc else (0 if ((c.read(addr+4,4)>>6)&b)==b else -13)
            finally:
                for i,x in enumerate(old):c.write(addr+i*4,x)
        if n==ABI.get("GETCRED"):return 0
        if n==23:
            old=self.brk;new=old+sx(a)
            if not self.base<=new<=self.base+self.cap:return -1
            if new>old:self.heap[old-self.base:new-self.base]=bytes(new-old)
            self.brk=new;return old
        if n in (3,ABI.get("OPENMODE")):
            p=self.cstr(c,a)
            if p not in self.files:
                if not b&4:return -1
                self.files[p]=bytearray();self.ids[p]=max(self.ids.values())+1
            elif b&32:return -1
            if b&8:self.files[p].clear()
            f=next((i for i in range(3,24) if i not in self.fds),-1)
            if f<0:return -1
            self.fds[f]=[p,0,b];return f
        if n==ABI.get("FCTL") and b==3:return self.call(c,ABI["GETFL"],a,0,0)
        if n==ABI.get("GETFL"):return self.fds[a][2]&19 if a in self.fds else -1
        if n==4:
            if a in (0,1,2):
                if a in self.closed:return -1
                self.closed.add(a);return 0
            return 0 if self.fds.pop(a,None) is not None else -1
        if n==14:
            p=self.cstr(c,a)
            if p not in self.files:return -1
            for i,x in enumerate((1,0o644,len(self.files[p]),1,self.ids[p])):c.write(b+i*4,x)
            return 0
        if n==1:
            if a in self.closed:return -1
            if a not in self.fds:return -1
            p,pos,flags=self.fds[a]
            if flags&3==1:return -1
            data=self.files[p][pos:pos+min(d,self.short)]
            if data:
                mem,i=c.region(b,len(data),2);mem[i:i+len(data)]=data
            self.fds[a][1]+=len(data);return len(data)
        if n==2:
            if a in self.closed:return -1
            if self.failwrite:return -1
            count=min(d,self.short)
            if not count:return 0
            mem,i=c.region(b,count,4);data=mem[i:i+count]
            if a in (1,2):c.out+=data;return count
            if a not in self.fds:return -1
            p,pos,flags=self.fds[a]
            if not flags&3:return -1
            if flags&16:pos=len(self.files[p])
            self.files[p][pos:pos+count]=data;self.fds[a][1]=pos+count;return count
        if n==ABI["LSEEK"]:
            if a not in self.fds or d not in (0,1,2):return -1
            p,pos,flags=self.fds[a]
            pos=(0,pos,len(self.files[p]))[d]+sx(b)
            if not 0<=pos<=32*1024*1024:return -1
            self.fds[a][1]=pos;return pos
        if n==ABI["MONOTICKS"]:return 12345
        if n==ABI["UNLINK"]:
            p=self.cstr(c,a)
            return 0 if self.files.pop(p,None) is not None else -1
        if n==ABI["RENAME"] and n:
            old=self.cstr(c,a);new=self.cstr(c,b)
            if old not in self.files:return -1
            self.files[new]=self.files.pop(old);self.ids[new]=self.ids.pop(old);return 0
        if n==9:return 2
        if n==19:return 0
        if n==24:return int(a<3)
        return -1

CASES=[('strings',r'''#include <string.h>
#include <ctype.h>
int main(void){char a[12]="abcdef";memmove(a+2,a,6);if(strcmp(a,"ababcdef"))return 1;memmove(a,a+2,6);a[6]=0;if(strcmp(a,"abcdef"))return 2;char b[8];memset(b,255,8);if(memcmp(b,"x",1)<=0||memchr(b,255,8)!=b)return 3;strncpy(b,"a",4);if(b[3]||strchr(a,'f')!=a+5||strrchr("aba",'a')[1])return 4;if(!isxdigit('F')||isalpha(255)||tolower('A')!='a'||strcasecmp("abc","ABC"))return 5;char z[]="a,,b";if(strcmp(strtok(z,","),"a")||strcmp(strtok(0,","),"b")||strtok(0,","))return 6;return 42;}''',b''),
('allocator',r'''#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
int main(void){void*base=sbrk(0);char*a=malloc(17),*b=calloc(16,2);if(!a||!b||((unsigned)a&7))return 1;for(int i=0;i<32;i++)if(b[i])return 2;memset(a,42,17);char*c=realloc(a,100);if(!c||c[16]!=42)return 3;char*d=realloc(c,1000000);if(d||c[0]!=42||errno!=ENOMEM)return 4;free(b);free(c);if(sbrk(0)!=base)return 5;if(calloc(0xffffffffU,2))return 6;for(int i=0;i<100;i++){char*p=malloc(i+1);if(!p)return 7;free(p);}if(sbrk(0)!=base)return 8;return 42;}''',b''),
('format',r'''#include <stdio.h>
#include <string.h>
#include <limits.h>
#include <errno.h>
int main(void){char b[128];int n=snprintf(b,sizeof(b),"%s %04d %#x %lld %.3s", "ok",-12,42,1234567890123LL,"abcd");if(n!=30||strcmp(b,"ok -012 0x2a 1234567890123 abc"))return 1;if(snprintf(b,4,"abcdef")!=6||strcmp(b,"abc"))return 2;if(snprintf(0,0,"%u",42U)!=2)return 3;sprintf(b,"%+d|%-5s|%#.0o|%llu",42,"x",0U,ULLONG_MAX);if(strcmp(b,"+42|x    |0|18446744073709551615"))return 4;if(snprintf(b,sizeof(b),"%f",1.0)!=8||strcmp(b,"1.000000"))return 5;if(printf("%d %s\n",42,"ok")!=6)return 6;return 42;}''',b'42 ok\n'),
('file',r'''#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
int main(void){char b[32];FILE*f=fopen("/data","rb");if(!f)return 1;struct stat st;if(stat("/data",&st)||!S_ISREG(st.st_mode))return 2;if(fread(b,2,2,f)!=2||memcmp(b,"abcd",4)||ftell(f)!=4)return 3;if(fseek(f,-2,SEEK_END)||fgetc(f)!='y'||ftell(f)!=9)return 4;if(fgetc(f)!='z'||fgetc(f)!=EOF||!feof(f))return 5;rewind(f);if(feof(f)||!fgets(b,sizeof(b),f)||strcmp(b,"abcdef\n"))return 6;if(fseek(f,100,SEEK_SET)||ftell(f)!=100||fgetc(f)!=EOF)return 7;if(fclose(f))return 8;f=fopen("/out","wb");if(!f||fwrite("123456",2,3,f)!=3||fseek(f,0,SEEK_SET)||ftell(f)!=0||fclose(f))return 9;f=fopen("/out","rb");if(!f||fread(b,1,10,f)!=6||memcmp(b,"123456",6)||!feof(f)||fclose(f))return 10;return 42;}''',b''),
('stdlib',r'''#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <limits.h>
static int cmp(const void*a,const void*b){int x=*(const int*)a,y=*(const int*)b;return (x>y)-(x<y);}
int main(void){char*e;int a[]={9,1,7,2,2,4};qsort(a,6,sizeof(int),cmp);int key=7;if(a[0]!=1||a[5]!=9||!bsearch(&key,a,6,4,cmp))return 1;if(strtol(" -0x2a!",&e,0)!=-42||*e!='!')return 2;if(strtol("2147483648",&e,10)!=LONG_MAX||errno!=ERANGE)return 3;if(strtol("-2147483648",0,10)!=LONG_MIN)return 4;if(strtoul("4294967296",0,10)!=ULONG_MAX||errno!=ERANGE)return 5;if(strtoul("-1",0,10)!=ULONG_MAX)return 6;if(strcmp(getenv("HELLO"),"world"))return 7;srand(5);int x=rand();srand(5);if(x!=rand())return 8;return 42;}''',b''),
('time_math',r'''#include <time.h>
#include <math.h>
#include <assert.h>
int main(void){time_t t;if(time(&t)!=1709210096LL||clock()!=42)return 1;if(fabs(-42.0)!=42.0||floor(-1.2)!=-2.0||ceil(-1.2)!=-1.0||sqrt(1764.0)!=42.0)return 2;assert(t>0);return 42;}''',b''),
('startup',r'''#include <stdlib.h>
#include <stdio.h>
#include <string.h>
static void a(void){puts("a");}static void b(void){puts("b");}
int main(int n,char**v,char**e){if(n!=2||strcmp(v[1],"arg")||strcmp(getenv("HELLO"),"world")||!e)return 1;atexit(a);atexit(b);return 42;}''',b'b\na\n'),
('exit',r'''#include <stdlib.h>
#include <stdio.h>
static void a(void){puts("exit");}
int main(void){atexit(a);exit(42);return 1;}''',b'exit\n'),
('write_error',r'''#include <stdio.h>
int main(void){if(puts("no")==EOF||fflush(stdout)!=EOF||!ferror(stdout))return 1;clearerr(stdout);return ferror(stdout)?1:42;}''',b'')]

def main():
    p=argparse.ArgumentParser();p.add_argument('--sanitize',action='store_true');a=p.parse_args()
    with tempfile.TemporaryDirectory(prefix='mxlibctest-') as td:
        d=Path(td);kcc,crt,lib=build(d,a.sanitize)
        for name,s,want in CASES:
            src=d/('test-'+name+'.c');src.write_text(s);o=d/('test-'+name+'.o');exe=d/('test-'+name+'.elf')
            invoke(kcc,'-c','-I',ROOT/'libc/include',src,'-o',o);invoke(kcc,'--link',o,crt,lib,'-o',exe)
            cpu=CPU(exe.read_bytes(),argv=[b'program',b'arg'],env=[b'HELLO=world']);k=Kernel(cpu);k.failwrite=name=='write_error'
            got=cpu.run(limit=4000000,syscall=k.call)
            assert got==(42,want),(name,got);assert not k.fds,(name,k.fds)
            print(name,'PASS',flush=True)
        print(len(CASES),'KCC libc machine-code scenarios passed; syscall simulation, not guest.')
        print('archive',lib.stat().st_size,'bytes; startup',crt.stat().st_size,'bytes')
if __name__=='__main__':main()
