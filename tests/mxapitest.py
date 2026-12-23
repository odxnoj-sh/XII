#!/usr/bin/env python3
"""KCC machine-code API tests and host test of actual VFS helper source.
Not a QEMU or native kernel execution test.
"""
from pathlib import Path as _Path
import sys as _sys
_sys.path.append(str(_Path(__file__).resolve().parent.parent / "tools"))
import re, tempfile, subprocess
from pathlib import Path
from mxlibc import ROOT,build,invoke
from mxlibctest import Kernel,ABI
from kccemu import CPU

class APIKernel(Kernel):
    def __init__(self,cpu):
        super().__init__(cpu)
        self.dirs={'/d':100}
        self.files['/d/a']=bytearray(b'a\x00b\nlast');self.ids['/d/a']=101
        self.files['/d/b']=bytearray(b'other');self.ids['/d/b']=102
    def call(self,c,n,a,b,d):
        if n==3:
            path=self.cstr(c,a)
            if path in self.dirs:
                fd=next((i for i in range(3,24) if i not in self.fds),-1)
                if fd<0:return -1
                self.fds[fd]=[path,0,b];return fd
        if n in (14,ABI['FSTAT']):
            if n==14:path=self.cstr(c,a)
            elif a not in self.fds:return -1
            else:path=self.fds[a][0]
            if path in self.dirs:vals=(2,0o755,0,1,self.dirs[path])
            elif path in self.files:vals=(1,0o644,len(self.files[path]),1,self.ids[path])
            else:return -1
            for i,x in enumerate(vals):c.write(b+4*i,x)
            return 0
        if n in (ABI['READDIRX'],ABI['DIRREWIND']):
            if a not in self.fds:return -1
            path,pos,flags=self.fds[a]
            if path not in self.dirs:return -1
            if n==ABI['DIRREWIND']:self.fds[a][1]=0;return 0
            entries=sorted(q for q in self.files if q.rsplit('/',1)[0]==path)
            if pos>=len(entries):return 0
            p=entries[pos];self.fds[a][1]+=1;c.write(b,self.ids[p]);c.write(b+4,1)
            data=p.rsplit('/',1)[1].encode().ljust(32,b'\0');mem,i=c.region(b+8,32,2);mem[i:i+32]=data
            return 1
        return super().call(c,n,a,b,d)

CASES={
'directory':r'''#include <dirent.h>
#include <errno.h>
#include <string.h>
#include <fcntl.h>
#include <sys/stat.h>
int main(void){struct stat st;DIR*d=opendir("/d");if(!d)return 1;
if(fstat(dirfd(d),&st)||!S_ISDIR(st.st_mode)||st.st_ino!=100)return 2;
struct dirent*e=readdir(d);if(!e||e->d_ino!=101||e->d_type!=DT_REG||strcmp(e->d_name,"a"))return 3;
e=readdir(d);if(!e||strcmp(e->d_name,"b"))return 4;errno=0;if(readdir(d)||errno)return 5;
rewinddir(d);e=readdir(d);if(!e||strcmp(e->d_name,"a"))return 6;if(closedir(d))return 7;
if(opendir("/d/a")||errno!=ENOTDIR)return 8;
int f=open("/d/a",O_RDONLY);if(f<0||fdopendir(f)||errno!=ENOTDIR)return 9;
if(fstat(f,&st)||st.st_size!=8||close(f))return 10;
if(fstat(-1,&st)>=0)return 11;return 42;}''',
'getopt':r'''#include <unistd.h>
#include <string.h>
int main(void){char*v[]={"x","-ab","-cfoo","-d","arg","--","-z",0};
opterr=0;if(getopt(7,v,"abc:d:")!='a'||getopt(7,v,"abc:d:")!='b')return 1;
if(getopt(7,v,"abc:d:")!='c'||strcmp(optarg,"foo"))return 2;
if(getopt(7,v,"abc:d:")!='d'||strcmp(optarg,"arg"))return 3;
if(getopt(7,v,"abc:d:")!=-1||optind!=6)return 4;
optind=0;char*w[]={"x","-z","-c",0};if(getopt(3,w,":c:")!='?'||optopt!='z')return 5;
if(getopt(3,w,":c:")!=':'||optopt!='c')return 6;return 42;}''',
'getline':r'''#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(void){FILE*f=fopen("/d/a","r");char*p=0;size_t cap=0;if(!f)return 1;
if(getline(&p,&cap,f)!=4||memcmp(p,"a\0b\n",4)||p[4])return 2;
if(getline(&p,&cap,f)!=4||strcmp(p,"last"))return 3;if(getline(&p,&cap,f)!=-1||!feof(f))return 4;
free(p);return fclose(f)?5:42;}''',
'file_api':r'''#include <unistd.h>
#include <sys/stat.h>
#include <stdio.h>
#include <errno.h>
int main(void){struct stat s;if(access("/d/a",R_OK|W_OK)||access("/d/a",F_OK))return 1;
if(access("/d/a",X_OK)!=-1||errno!=EACCES)return 2;
if(access("/d/a",8)!=-1||errno!=EINVAL)return 3;
if(rename("/d/a","/d/c")||stat("/d/a",&s)>=0||stat("/d/c",&s)||s.st_ino!=101)return 4;return 42;}'''
}


def function(s,name):
    m=re.search(r'^static int '+name+r'\([^\n]*\)\n\{',s,re.M)
    if not m:raise RuntimeError('missing '+name)
    at=m.end()-1;depth=0
    for t in re.finditer(r'/\*[\s\S]*?\*/|//[^\n]*|"(?:\\.|[^"\\])*"|[{}]',s[at:]):
        if t[0]=='{':depth+=1
        elif t[0]=='}':
            depth-=1
            if depth==0:return s[m.start():at+t.end()]
    raise RuntimeError('unterminated '+name)

HARNESS=r'''
#define _GNU_SOURCE
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#define NF 8
#define ND 32
#define NN 32
typedef unsigned int uint;
enum { REG=1,DIR,DEV,INFO,FIFO,NET,PTY,LNK };enum { FSTAT=28,READDIRX,DIRREWIND,RENAME,FSTATX=53 };enum {RD,WR,RW};
struct stat {int type,mode,size,links,ino;};struct mxstatx {struct stat st;uint uid,gid;};struct direntx{int ino,type;char name[32];};struct direntx60{int ino,type;char name[61];};
struct file{int node,flags,pos,size;char*snap;};struct inode{int type,mode,size,links,refs;uint uid,gid,diskino,disklinks;};struct dent{int ino,dir;char name[61];};
struct process{int cwd,fd[NF];uint uid,gid,ngroups,groups[16];} process,*cur=&process;
static struct inode nodes[NN];static struct dent names[ND];
#define NODE(i) nodes[i]
#define nodeat(i) (nodes+(i))
#define ENT(i) names[i]
#define nameat(i) (names+(i))
static uint nodecap=NN,namecap=ND;
static struct file files[NF];static int procroot=3;
static int diskwritable;
static int diskmove(int a,int b,int c,int v,const char*d,const char*e){assert(0);return -1;}
static void *user;static int writable=1;
static int valid(uint ptr,uint n,int wr){return writable&&wr&&ptr==(uint)(uintptr_t)user&&n<=4096;}
static int len(const char*s){return strlen(s);}
static int eq(const char*a,const char*b){return !strcmp(a,b);}
static void copy(char*d,const char*s,int n){snprintf(d,n,"%s",s);}
static int entry(int d,const char*s){for(int j=0;j<ND;j++)if(names[j].ino&&names[j].dir==d&&!strcmp(names[j].name,s))return j;return -1;}
static int parent(int d){if(d==1)return 1;for(int j=0;j<ND;j++)if(names[j].ino==d)return names[j].dir;return 0;}
static int walk(const char*s,int want,char*last){if(!s||*s!='/')return -1;int d=1;for(;;){const char*p=strchr(++s,'/');size_t n=p?(size_t)(p-s):strlen(s);if(!n||n>=32)return -1;char b[61];memcpy(b,s,n);b[n]=0;if(!p&&want){if(!strcmp(b,".")||!strcmp(b,".."))return -1;copy(last,b,61);return d;}int e=entry(d,b);if(e<0)return -1;d=names[e].ino;if(!p)return d;if(nodes[d].type!=DIR)return -1;s=p;}}
static int lookup(const char*s){return walk(s,0,0);}
static int walkat(int base,const char*s,int mode,char*last){(void)base;return walk(s,mode,last);}
static void detach(int e){int i=names[e].ino;names[e].ino=0;assert(nodes[i].links>0);nodes[i].links--;if(!nodes[i].links&&!nodes[i].refs)nodes[i].type=0;}
static void add(int d,int i,const char*s,int t){int j=0;while(names[j].ino)j++;names[j].ino=i;names[j].dir=d;copy(names[j].name,s,32);nodes[i].type=t;nodes[i].mode=0755;nodes[i].links++;}
static void stamp(struct inode*n,uint mask){(void)n;(void)mask;}
@FUNCTIONS@
static int moveentry(const char *a,const char *b){return moveentryat(cur->cwd,cur->cwd,a,b);}
int main(void){nodes[1].type=DIR;nodes[1].mode=0755;add(1,2,"home",DIR);add(1,3,"proc",DIR);add(1,4,"dev",DIR);add(1,5,"kern",DIR);add(2,6,"a",REG);add(2,7,"b",REG);add(2,8,"dir",DIR);add(8,9,"child",DIR);add(2,10,"empty",DIR);add(2,11,"other",DIR);add(11,12,"file",REG);add(3,13,"dynamic",DIR);nodes[6].size=17;nodes[7].refs=1;
assert(moveentry("/home/a","/home/b")==0);assert(lookup("/home/b")==6&&lookup("/home/a")<0&&nodes[7].links==0&&nodes[7].type==REG&&nodes[6].links==1);
add(2,6,"hard",REG);assert(moveentry("/home/b","/home/hard")==0&&nodes[6].links==2);
assert(moveentry("/home/dir","/home/dir/child/cycle")<0);assert(moveentry("/home/dir","/home/other")<0);assert(moveentry("/home/dir","/home/empty")==0);assert(lookup("/home/empty/child")==9&&nodes[10].type==0);
assert(moveentry("/home","/newhome")<0);assert(moveentry("/proc/dynamic","/home/dynamic")<0);assert(moveentry("/home/b","/dev/b")<0);assert(moveentry("/home/b","/home/empty")<0);assert(moveentry("/home/b","/missing/b")<0);nodes[11].mode=0555;assert(moveentry("/home/b","/home/other/b")<0&&lookup("/home/b")==6);
for(int j=0;j<NF;j++)cur->fd[j]=-1;cur->fd[3]=0;files[0].node=6;cur->fd[4]=1;files[1].node=2;
user=mmap(0,4096,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_32BIT,-1,0);assert(user!=MAP_FAILED&&(uintptr_t)user<=UINT32_MAX);uint u=(uint)(uintptr_t)user;struct stat *st=user;
assert(fdmetadata(FSTAT,3,u,0)==0&&st->size==17&&st->ino==6&&st->links==2);assert(fdmetadata(FSTAT,7,u,0)<0);assert(fdmetadata(FSTAT,3,u+4096,0)<0);assert(fdmetadata(READDIRX,3,u,0)<0);
nodes[6].uid=100;nodes[6].gid=200;nodes[6].mode=0640;assert(fdmetadata(FSTATX,3,u,0)==0&&((struct mxstatx*)user)->uid==100&&((struct mxstatx*)user)->gid==200);cur->uid=100;assert(permitted(nodes+6,6)&&!permitted(nodes+6,1));cur->uid=101;cur->gid=200;assert(permitted(nodes+6,4)&&!permitted(nodes+6,2));cur->gid=201;assert(!permitted(nodes+6,4));assert(moveentry("/home/b","/home/forbidden")<0);cur->uid=0;
writable=0;assert(fdmetadata(READDIRX,4,u,0)<0&&files[1].pos==0);writable=1;struct direntx *de=user;int count=0;while(fdmetadata(READDIRX,4,u,0)>0){assert(de->ino>0&&de->name[0]);count++;}assert(count==4);assert(fdmetadata(DIRREWIND,4,0,0)==0&&files[1].pos==0);assert(fdmetadata(READDIRX,4,u,0)==1);munmap(user,4096);puts("VFS helpers: rename replacement, open inode survival, hard links, cycle rejection, namespace protection, metadata and directory iteration PASS");}
'''

def main():
    with tempfile.TemporaryDirectory(prefix='mxapitest-') as td:
        d=Path(td);kcc,crt,lib=build(d)
        for name,source in CASES.items():
            p=d/('test-'+name+'.c');p.write_text(source);o=d/('test-'+name+'.o');e=d/('test-'+name+'.elf')
            invoke(kcc,'-c','-I',ROOT/'libc/include',p,'-o',o);invoke(kcc,'--link',o,crt,lib,'-o',e)
            c=CPU(e.read_bytes());k=APIKernel(c);r=c.run(limit=5000000,syscall=k.call)
            assert r==(42,b''),(name,r);assert not k.fds,(name,k.fds);print(name,'PASS (KCC + syscall model)',flush=True)
        fs=(ROOT/'kernel/fs.c').read_text();src=HARNESS.replace('@FUNCTIONS@','\n'.join(function(fs,n) for n in ('permitted','mayremove','fdmetadata','anchor','reserved_tree','moveentryat')))
        p=d/'vfs.c';p.write_text(src);exe=d/'vfs';subprocess.run(['cc','-std=gnu99','-O2','-Wno-int-to-pointer-cast',str(p),'-o',str(exe)],check=True);subprocess.run([str(exe)],check=True)
if __name__=='__main__':main()
