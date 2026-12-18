#!/usr/bin/env python3
"""Host-only regression tests. Physical pages and TLB invalidation are simulated.
No claim about guest execution or hardware is made by this test."""
from pathlib import Path
import subprocess, tempfile
root = Path(__file__).resolve().parent.parent
mem = (root/'kernel/memory.c').read_text()
header = r'''#define _GNU_SOURCE
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#define memset k_memset
#define memcpy k_memcpy
#include "kernel/k.h"
#undef memset
#undef memcpy
void *k_memset(void *d,int c,uint n){uchar *p=d;for(uint i=0;i<n;i++)p[i]=c;return d;}
void *k_memcpy(void *d,const void *s,uint n){uchar *p=d;const uchar *q=s;for(uint i=0;i<n;i++)p[i]=q[i];return d;}
void panic(const char*s){fprintf(stderr,"unexpected panic: %s\n",s);abort();}
struct proc process,*cur=&process;
'''
# Extract actual algorithm bodies; leave privileged boot/CR3 and TLB operations out.
memcode = header + r'''
#define memset k_memset
#define memcpy k_memcpy
#define FRAMES 16384
static uchar avail[FRAMES/8],busy[FRAMES/8];
static uint freehint,*pt,*testpd;
uint used,limit,usable;
''' + mem[mem.index('static int bit('):mem.index('struct region {')] + mem[mem.index('static uint findfree('):mem.index('void activate(')] + mem[mem.index('static uint *userslot('):mem.index('int space(')] + mem[mem.index('int map(struct proc'):mem.index('static void invalidate(')] + r'''
static uint invalidations;
static void invalidate(uint va){assert(va>=BASE && va<TOP && !(va%PAGE));invalidations++;}
''' + mem[mem.index('static void unmap('):] + r'''
int main(void){
 const uint first=8192, frames=32;
 assert(mmap((void*)((first-2)*PAGE),(frames+2)*PAGE,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0)!=(void*)-1);
 assert(mmap((void*)BASE,0x400000,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0)!=(void*)-1);
 limit=first+frames;usable=frames;freehint=first;for(uint i=first;i<limit;i++)set(avail,i,1);
 testpd=(uint*)((first-2)*PAGE);pt=(uint*)((first-1)*PAGE);testpd[BASE>>22]=(uint)pt|7;cur->pd=testpd;cur->pt=pt;cur->brkbase=cur->brkend=BASE;
 assert(!valid(BASE,1,0)&&valid(0,0,1));
 assert(map(cur,BASE+1,1)<0&&map(cur,TOP,1)<0&&map(cur,BASE-PAGE,1)<0);
 assert(map(cur,BASE,0)==0);assert(valid(BASE,PAGE,0)&&!valid(BASE,1,1));
 assert(!valid(BASE+PAGE-1,2,0)&&!valid(0xfffffff0,128,0));
 pt[0]&=~4u;assert(!valid(BASE,1,0));pt[0]|=4;unmap(cur,BASE);
 assert(used==0);
 assert(grow(1)==BASE&&used==1);((uchar*)BASE)[1]=99;
 assert(grow(1)==BASE+1&&((uchar*)BASE)[1]==0&&used==1);
 assert(grow(-2)==BASE+2&&used==0);
 assert(grow(-1)<0&&grow(-2147483647-1)<0&&grow(0x400000)<0);
 for(int i=0;i<1000;i++){
   uint old=used,sz=(i%30+1)*PAGE;assert(grow(sz)==BASE);assert(used==sz/PAGE);
   assert(valid(BASE,sz,1)&&!valid(BASE,sz+1,0));assert(grow(-sz)==BASE+sz);
   assert(used==old&&cur->brkend==BASE);
 }
 assert(grow(30*PAGE)==BASE);uint before=used,brk=cur->brkend;
 assert(grow(3*PAGE)<0);assert(used==before&&cur->brkend==brk);
 assert(!pt[30]&&!pt[31]&&!pt[32]);assert(grow(-30*PAGE)==brk&&used==0);
 assert(grow(32*PAGE)==BASE);assert(page()==0);assert(grow(-32*PAGE)==BASE+32*PAGE&&used==0);
 /* Cross the 4 MiB page-table boundary and reclaim the secondary table. */
 cur->brkbase=cur->brkend=BASE+0x400000-2*PAGE;uint base=cur->brkbase;
 assert(grow(4*PAGE)==base&&used==5&&userpte(cur,1024));
 assert(valid(base,4*PAGE,1)&&grow(-4*PAGE)==base+4*PAGE&&used==0&&!testpd[(BASE>>22)+1]);
 cur->brkbase=cur->brkend=BASE+0x400000-31*PAGE;base=cur->brkbase;
 assert(grow(31*PAGE)==base&&used==31);assert(grow(PAGE)<0&&used==31&&!testpd[(BASE>>22)+1]);
 assert(grow(-31*PAGE)==base+31*PAGE&&used==0);
 printf("memory: 1000 grow/shrink cycles, permissions, partial-page zeroing, OOM rollback and exhaustion PASS (%u simulated invalidations)\n",invalidations);
}
'''
fs = (root/'kernel/fs.c').read_text()
# Compile actual namespace and ROM reading logic with fake allocator functions.
fscode = header + r'''
#define memset k_memset
#define memcpy k_memcpy
int eq(const char*a,const char*b){while(*a&&*a==*b)a++,b++;return *a==*b;}
int len(const char*s){int n=0;while(s[n])n++;return n;}
void copy(char*d,const char*s,int n){if(n<=0)return;while(n>1&&*s)*d++=*s++,n--;*d=0;}
void num(struct buf*b,uint v){char x[12];int n=snprintf(x,sizeof(x),"%u",v);for(int i=0;i<n&&b->n<b->cap;i++)b->p[b->n++]=x[i];}
void release(void*p){free(p);}
''' + fs[fs.index('#define NN'):fs.index('static int add(')] + fs[fs.index('int contents('):fs.index('static int fdslot(')] + r'''
int main(void){
 nodes[1]=(struct inode){.type=DIR,.mode=0755,.links=1};cur->cwd=1;
 int a=create(1,"a",DIR,0755,0,0), f=create(a,"file",REG,0644,0,0);
 assert(a>1&&f>a&&lookup("/a/file")==f&&lookup("/a/../a/file")==f);
 assert(lookup("/a/file/")<0&&lookup("/a/file/..")==-20);
 char last[32];assert(walk("/a/..",1,last)<0&&walk("/a/.",1,last)<0);
 assert(attach(0,f,"bad")<0&&attach(f,f,"bad")<0);
 assert(attach(a,f,"link")>0&&nodes[f].links==2);detach(entry(a,"link"));assert(nodes[f].links==1);
 static uchar rom[]={1,2,3,4,0xa5,0xa5,0xa5,0xa5};uchar out[8];
 nodes[f].rom=rom;nodes[f].romsize=4;nodes[f].size=8;
 assert(contents(f,0,out,8)==8);for(int i=0;i<4;i++)assert(out[i]==i+1&&out[i+4]==0);
 assert(contents(f,3,out,5)==5&&out[0]==4&&!out[1]&&!out[4]);
 assert(contents(f,8,out,1)==0&&contents(-1,0,out,1)<0&&contents(a,0,out,1)<0);
 detach(entry(a,"file"));assert(!nodes[f].type);
 nodes[a].refs++;cur->cwd=a;detach(entry(1,"a"));assert(nodes[a].type==DIR&&lookup("..")<0);
 nodes[a].refs--;collect(a);assert(!nodes[a].type);
 puts("filesystem: path traversal, inode and hardlink lifecycle, detached cwd, ROM boundary and EOF PASS");
}
'''
# FXSAVE/FNSAVE instructions themselves are legal in host userspace. Privileged
# CR0/CR4 setup is intentionally excluded; guest check stable covers switching.
fp = (root/'kernel/fpu.c').read_text()
fpc = header + r"""
#define memcpy k_memcpy
static uchar initial[512] __attribute__((aligned(16)));
static int fx;
""" + fp[fp.index('void fpsave('):] + r"""
int main(void){
 struct proc a={0},b={0};int v;ushort cw;
 for(int mode=0;mode<2;mode++){
  fx=mode;k_memset(initial,0,sizeof(initial));
  if(fx){initial[0]=0x7f;initial[1]=3;initial[24]=0x80;initial[25]=0x1f;}
  else asm volatile("fninit; fnsave %0":"=m"(initial));
  fpreset(&a);asm volatile("fnstcw %0":"=m"(cw));assert(cw==0x37f);
  asm volatile("fld1");fpsave(&a);
  fpreset(&b);asm volatile("fld1; fld1; faddp");fpsave(&b);
  fprestore(&a);asm volatile("fistpl %0":"=m"(v));assert(v==1);
  fprestore(&b);asm volatile("fistpl %0":"=m"(v));assert(v==2);
 }
 puts("FPU: host FNSAVE/FRSTOR and FXSAVE/FXRSTOR state roundtrip PASS");
}
"""
with tempfile.TemporaryDirectory() as temp:
    for name,code in [('memory',memcode),('filesystem',fscode),('fpu',fpc)]:
        src=Path(temp)/(name+'.c'); exe=Path(temp)/name
        src.write_text(code)
        subprocess.run(['gcc','-O2','-mno-sse','-mno-mmx','-fno-builtin','-Wno-pointer-to-int-cast','-Wno-int-to-pointer-cast','-ffunction-sections','-fdata-sections','-I'+str(root),str(src),'-Wl,--gc-sections','-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
