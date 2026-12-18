#!/usr/bin/env python3
"""Compile the actual kernel helpers with host shims; does not emulate hardware."""
from pathlib import Path
import subprocess
import tempfile
root = Path(__file__).resolve().parent.parent

def between(path, start, end):
    s = (root / path).read_text()
    return s[s.index(start):s.index(end, s.index(start))]

memory = between('kernel/memory.c','static uint findfree(', 'uint *page(void)')
space = between('kernel/memory.c','int space(', 'void drop(')
rtc = between('kernel/hw.c','static int rtcdecode(', 'void rtcinfo(')
fb = between('kernel/display.c','static int present(', 'int displaywrite(')
# The tests below use the actual source, not a reimplementation of the helpers.
source = r"""
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "abi.h"
#define PAGE 4096u
#define BASE 0x40000000u
static uchar avail[2048],busy[2048];
static uint pd[1024],tables[2][1024];
struct proc {uint *pd,*pt;};
static int allocations,failat,released;
static uint *page(void){int i=allocations++;return i==failat?0:tables[i];}
static void release(void *p){assert(p==tables[0]);released++;}
@MEMORY@
@SPACE@
static uint rng=1;
static uint randomword(void){return rng=rng*1664525u+1013904223u;}
static void memtest(void){
 for(int t=0;t<3000;t++){
  uint end=randomword()%16385,start=randomword()%16385;
  for(uint i=0;i<(end+7)/8;i++){avail[i]=randomword()>>24;busy[i]=randomword()>>24;}
  uint want=end;for(uint i=start;i<end;i++)if((avail[i/8]&~busy[i/8])&(1u<<(i%8))){want=i;break;}
  assert(findfree(start,end)==want);
 }
 memset(avail,255,sizeof(avail));memset(busy,255,sizeof(busy));
 assert(findfree(0,16384)==16384);busy[2047]&=127;
 assert(findfree(0,16384)==16383);assert(findfree(0,16383)==16383);
 struct proc p={0};allocations=released=0;failat=0;
 assert(space(&p)<0&&!p.pd&&!p.pt&&!released);
 allocations=released=0;failat=1;
 assert(space(&p)<0&&!p.pd&&!p.pt&&released==1);
 allocations=released=0;failat=2;pd[5]=123;
 assert(space(&p)==0&&p.pd==tables[0]&&p.pt==tables[1]&&p.pd[5]==123);
 assert(space(&p)<0&&allocations==2);assert(space(0)<0);
 puts("allocator bitmap scan, bounds and address-space allocation rollback: PASS");
}
static int clockregs[16],uip_calls,inject;
static int cmos(int i){if(i==10&&inject&&++uip_calls==2)return 128;return clockregs[i];}
@RTC@
static void timetest(void){
 int a[6],raw[6]={0x24,0x02,0x29,0x92,0x59,0x58};
 assert(rtcdecode(raw,0,a)==0&&a[3]==12&&a[2]==29);
 raw[3]=0x12;assert(rtcdecode(raw,0,a)==0&&a[3]==0);
 raw[0]=0x23;assert(rtcdecode(raw,0,a)<0);
 raw[0]=0x24;raw[4]=0x6a;assert(rtcdecode(raw,0,a)<0);
 int bin[6]={26,11,30,23,59,59};assert(rtcdecode(bin,6,a)==0&&a[3]==23);
 bin[3]=128|3;assert(rtcdecode(bin,6,a)<0);
 bin[3]=23;bin[1]=4;bin[2]=31;assert(rtcdecode(bin,6,a)<0);
 clockregs[9]=26;clockregs[8]=11;clockregs[7]=30;clockregs[4]=23;clockregs[2]=59;clockregs[0]=59;clockregs[11]=6;
 assert(rtcsample(a)==0);uint epoch;assert(!rtcepoch(&epoch)&&epoch==1796083199u);inject=1;uip_calls=0;assert(rtcsample(a)<0);
 puts("RTC binary/BCD, 12/24h, leap dates and torn sample rejection: PASS");
}
static uint width=4,height=3,framebytes=12,offset;
static int flip=1,front,behavior;
static uchar vram[24];
static void displayinput(void){}
static void vbe(int i,int v){assert(i==9);offset=behavior==2?99:behavior==1&&v!=0?99:v;}
static uint vberead(int i){assert(i==9);return offset;}
static void copyrect(const char*s,uint pageoff,struct fbrect r,int*bank){(void)bank;for(uint y=0;y<r.h;y++)memcpy(vram+pageoff+(r.y+y)*width+r.x,s+(r.y+y)*width+r.x,r.w);}
@FB@
static void fbtest(void){
 char img[12];memset(img,42,sizeof(img));struct fbrect all={0,0,4,3};
 assert(present(img,&all,1)==0&&front==1&&offset==3&&!memcmp(vram+12,img,12));
 flip=1;front=0;behavior=1;assert(present(img,&all,1)==0&&front==0&&flip==0&&offset==0&&!memcmp(vram,img,12));
 flip=1;front=0;behavior=2;assert(present(img,&all,1)<0);
 puts("framebuffer normal flip, recoverable bad offset and unrecoverable flip: PASS");
}
int main(void){memtest();timetest();fbtest();return 0;}
"""
source = source.replace('@MEMORY@',memory).replace('@SPACE@',space).replace('@RTC@',rtc).replace('@FB@',fb)
with tempfile.TemporaryDirectory() as d:
    p=Path(d)/'test.c';p.write_text(source)
    exe=Path(d)/'test'
    subprocess.run(['cc','-O2','-Wall','-Wextra','-Wno-pointer-to-int-cast','-I',str(root),str(p),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
