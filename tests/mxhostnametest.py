#!/usr/bin/env python3
"""Test actual kernel hostname helper, including invalid-user-memory paths."""
import subprocess, tempfile
from pathlib import Path
from mxapitest import function
ROOT=Path(__file__).resolve().parent.parent
HARNESS=r'''
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
typedef unsigned int uint;typedef unsigned char uchar;
struct proc {uint uid;};static struct proc p,*cur=&p;
static char buf[96];char hostname[65]="minixel";
static int len(const char*s){return strlen(s);}
static int valid(uint a,uint n,int wr){(void)wr;uint lo=(uint)(uintptr_t)buf;return a>=lo&&a<=lo+sizeof(buf)&&n<=lo+sizeof(buf)-a;}
@CODE@
int main(void){uint a=(uint)(uintptr_t)buf;
 assert(!hostop(a,65,0)&&!strcmp(buf,"minixel"));
 assert(hostop(a,7,0)==-36);assert(hostop(0,65,0)==-14);
 memcpy(buf,"local",5);assert(!hostop(a,5,1)&&!strcmp(hostname,"local"));
 cur->uid=99;assert(hostop(a,3,1)==-1&&!strcmp(hostname,"local"));cur->uid=0;
 assert(hostop(a,0,1)==-22&&hostop(a,65,1)==-22&&hostop(a,2,2)==-22);
 assert(hostop(0,5,1)==-14);buf[2]=0;assert(hostop(a,5,1)==-22&&!strcmp(hostname,"local"));
 memset(buf,'x',64);assert(!hostop(a,64,1)&&strlen(hostname)==64);
 memset(buf,0,sizeof(buf));assert(!hostop(a,65,0)&&strlen(buf)==64);
 puts("Kernel hostname: size bounds, UID checks, EFAULT and atomic validation PASS");
}'''
def main():
 with tempfile.TemporaryDirectory() as t:
  p=Path(t)/'hostname.c';e=Path(t)/'hostname'
  p.write_text(HARNESS.replace('@CODE@',function((ROOT/'kernel/proc.c').read_text(),'hostop')))
  subprocess.run(['cc','-O2','-no-pie','-Wno-int-to-pointer-cast',str(p),'-o',str(e)],check=True)
  subprocess.run([str(e)],check=True)
if __name__=='__main__':main()
