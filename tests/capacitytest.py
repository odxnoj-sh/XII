#!/usr/bin/env python3
"""Host tests of actual XII paging/indirect-file code. No privileged instructions."""
from pathlib import Path
import re,subprocess,tempfile
root=Path(__file__).resolve().parent.parent
mem=(root/'kernel/memory.c').read_text();fs=(root/'kernel/fs.c').read_text()
def extract(s,name):
    m=re.search(r'^\s*(?:static\s+)?[\w *]+\b'+name+r'\([^;{}\n]*\)\s*\{',s,re.M)
    if not m:raise RuntimeError(name)
    p=m.end()-1;d=0
    for t in re.finditer(r'/\*[\s\S]*?\*/|//[^\n]*|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|[{}]',s[p:]):
        if t[0]=='{':d+=1
        elif t[0]=='}':
            d-=1
            if not d:return s[m.start():p+t.end()]
    raise RuntimeError(name)
functions='\n'.join(extract(mem,n) for n in ('userslot','userpte','space','drop','map','share','ownpage','valid','unmap'))


assert 'invalidate(va)' in functions
functions='static void invalidate(uint va){assert(va>=BASE && va<TOP && !(va%PAGE));}\n'+functions
filecode='\n'.join(extract(fs,n) for n in ('filepage','putpage','clearpages','countpages','contents','seekfile'))
structs='\n'.join(re.search(r'struct '+n+r'\s*\{[^}]+\};',fs,re.S)[0] for n in ('inode','file'))
code=r"""
#define _GNU_SOURCE
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
typedef unsigned int uint;
typedef unsigned char uchar;
typedef unsigned short ushort;
#define SHARED 0x200u
#define PAGE 4096u
#define BASE 0x40000000u
#define TOP (BASE+0x04000000u)
#define USER_PAGES ((TOP-BASE)/PAGE)
#define DIRECT 32u
#define INDIRECT 8u
#define PAGES 8192u
#define NN 1024
#define REG 1
#define LNK 8
#define DIR 2
#define INFO 4
#define FIFO 5
struct proc {uint *pd,*pt;int lent;};
static struct proc *cur;
static uint pd[1024];
static int live, budget=-1;
static uint used,usable=1000;
static int promised;
/* Two host pages accommodate 64-bit host pointers in FS indirect blocks.
 * Target i686 allocates exactly one 4096-byte page per block. */
static uint *page(void){if(budget==0)return 0;if(budget>0)budget--;void *p=mmap(0,8192,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_32BIT,-1,0);assert(p!=MAP_FAILED && (uintptr_t)p<0x100000000ULL);live++;return p;}
static ushort counts[1<<20];
static ushort *shared(uint frame,int create){(void)create;return counts+frame;}
static void release(void*p){assert(p&&live>0);if(counts[(uintptr_t)p/PAGE]){counts[(uintptr_t)p/PAGE]--;promised--;return;}assert(!munmap(p,8192));live--;}
static void panic(const char*s){fprintf(stderr,"panic: %s\n",s);abort();}
@PAGING@
struct mxtime { uint lo,hi,ns; };
@STRUCTS@
static struct inode nodes[NN];
static uint nodecap=NN;
static struct inode *nodeat(uint i){return nodes+i;}
#define NODE(i) (*nodeat(i))
static int (*diskcontents)(uint,uint,void *,uint); /* RAM-only harness */
static int diskfault;
@FILES@
int main(void){
 struct proc p={0};cur=&p;pd[2]=0x123003;
 budget=1;assert(space(&p)<0&&!p.pd&&!p.pt&&live==0);budget=-1;
 assert(!space(&p)&&live==2&&p.pd[2]==pd[2]);
 assert(map(&p,BASE+0x3ff000,1)==0);assert(map(&p,BASE+0x400000,1)==0);
 assert(valid(BASE+0x3fffff,2,1));assert(!valid(BASE+0x400000,4097,1));
 assert(map(&p,BASE+0x3ff000,1)<0);assert(map(&p,TOP,1)<0);assert(map(&p,BASE-4096,1)<0);assert(map(&p,BASE+1,1)<0);
 assert(map(&p,TOP-4096,0)==0);assert(valid(TOP-4096,4096,0));assert(!valid(TOP-4096,1,1));assert(!valid(TOP-1,2,0));
 int before=live;budget=1;assert(map(&p,BASE+0x800000,1)<0);assert(live==before&&!userpte(&p,2048));budget=-1;
 unmap(&p,BASE+0x400000);assert(!userpte(&p,1024)&&!p.pd[(BASE>>22)+1]);assert(live==before-2);
 struct proc q={0};usable=1;assert(!space(&q)&&share(&q,&p,0)<0&&promised==1);drop(&q);assert(!promised&&!q.pd);
 assert(!space(&q)&&!share(&q,&p,1)&&!promised&&q.lent==2);cur=&q;assert(valid(BASE+0x3ff000,1,1)&&promised==-1);cur=&p;drop(&q);assert(!promised&&!q.lent&&valid(BASE+0x3ff000,1,1));usable=1000;uint low=(0x3ff000)/PAGE,frame=userpte(&p,low)&~4095u;assert(!space(&q));*(uint*)(uintptr_t)frame=7;before=live;
 assert(!share(&q,&p,0)&&live==before+1&&(userpte(&q,low)&~4095u)==frame&&!(userpte(&p,low)&2)&&!(userpte(&p,USER_PAGES-1)&SHARED)&&promised==2);
 assert(!ownpage(TOP-4096)&&!ownpage(BASE)&&!ownpage(TOP)&&!ownpage(0));
 cur=&q;budget=0;assert(!valid(BASE+0x3ff000,1,1));budget=-1;assert(valid(BASE+0x3ff000,1,0)&&valid(BASE+0x3ff000,1,1)&&live==before+2);
 uint copy=userpte(&q,low);assert((copy&~4095u)!=frame&&(copy&7)==7&&*(uint*)(uintptr_t)(copy&~4095u)==7);
 cur=&p;assert(valid(BASE+0x3ff000,1,1)&&live==before+2&&userpte(&p,low)==(frame|7));
 budget=0;drop(&q);assert(live==before-2&&!promised);budget=-1;
 drop(&p);assert(!live&&!p.pd&&!p.pt);puts("paging: pages shared by fork and copied on write PASS");puts("paging: cross-PDE mappings, bounds, permissions, OOM and reclamation PASS");
 struct inode *n=nodes+1;n->type=REG;n->size=PAGES*PAGE;
 uchar *a=(void*)page(),*b=(void*)page(),*c=(void*)page();a[4095]=42;b[0]=43;c[4095]=99;
 assert(!putpage(n,31,a));assert(!putpage(n,32,b));assert(!putpage(n,PAGES-1,c));assert(countpages(n)==3&&live==5);
 uchar buf[8];assert(contents(1,32*PAGE-1,buf,2)==2&&buf[0]==42&&buf[1]==43);
 assert(contents(1,33*PAGE,buf,sizeof(buf))==sizeof(buf));for(int i=0;i<8;i++)assert(!buf[i]);
 assert(contents(1,PAGES*PAGE-1,buf,8)==1&&buf[0]==99);assert(contents(1,PAGES*PAGE,buf,1)==0);
 struct file f={0};f.node=1;n->type=FIFO;assert(seekfile(&f,0,0)==-29);n->type=INFO;assert(seekfile(&f,0,0)==-29);n->type=DIR;assert(seekfile(&f,0,0)==-1);n->type=REG;assert(seekfile(&f,-1,2)==PAGES*PAGE-1);assert(seekfile(&f,1,1)==PAGES*PAGE);assert(seekfile(&f,1,1)<0&&f.pos==PAGES*PAGE);assert(seekfile(&f,-2147483647-1,1)<0);assert(seekfile(&f,1,9)<0);assert(seekfile(&f,7,0)==7);
 uchar *x=(void*)page();budget=0;before=live;assert(putpage(n,2048,x)<0&&!filepage(n,2048)&&live==before);release(x);budget=-1;
 clearpages(n);assert(!live&&!countpages(n));
 const uchar rom[]={1,2,3};n->rom=rom;n->romsize=3;n->size=8;assert(contents(1,1,buf,7)==7&&buf[0]==2&&buf[1]==3);for(int i=2;i<7;i++)assert(!buf[i]);
 puts("files: direct/indirect boundary, sparse holes, EOF, ROM tail, seek bounds and OOM cleanup PASS");return 0;
}
"""
code=code.replace('@PAGING@',functions).replace('@STRUCTS@',structs).replace('@FILES@',filecode)
with tempfile.TemporaryDirectory() as t:
    p=Path(t);(p/'test.c').write_text(code)
    subprocess.run(['cc','-std=gnu99','-O2','-Wall','-Wno-pointer-to-int-cast','-Wno-int-to-pointer-cast',str(p/'test.c'),'-o',str(p/'test')],check=True)
    subprocess.run([str(p/'test')],check=True)
    for size in (1,32):
        q=p/f'home{size}.img';subprocess.run(['python3',str(root/'tools/image.py'),str(q),'--bank-mib',str(size)],check=True)
        import struct
        with q.open('rb') as f:h=f.read(40)
        sectors,bank=struct.unpack_from('<II',h,32);assert bank==size*2048+1 and sectors==1+2*bank and q.stat().st_size==sectors*512
        assert subprocess.run(['python3',str(root/'tools/image.py'),str(q)],capture_output=True).returncode!=0
    print('snapshot disk geometry and overwrite protection PASS')
