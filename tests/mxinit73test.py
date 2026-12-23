#!/usr/bin/env python3
"""Exercise actual init control flow against deterministic syscall stubs."""
import tempfile,subprocess
from pathlib import Path
ROOT=Path(__file__).resolve().parent.parent
HARNESS=r'''
#include <stdint.h>
#include <assert.h>
#include <setjmp.h>
#include <string.h>
#include <stdio.h>
#include "abi.h"
static jmp_buf stop;
static int phase, launches, waits, resets, groups, exits, envok, banners;
static int put(int fd,const char *s){assert(fd==1&&strstr(s,"XII 0.1"));banners++;return 0;}
static uint ticks;
static struct mxtermios original;
static int open(const char *s,int flags){assert(!strcmp(s,"/etc/hostname")&&flags==RD);return 9;}
static int read(int fd,char *b,int n){assert(fd==9&&n==64);memcpy(b,"box\n",4);return 4;}
static int close(int fd){assert(fd==9);return 0;}
static int mock(int op,uintptr_t a,uintptr_t b,uintptr_t c){
 switch(op){
 case TTYGET: assert(!a);memcpy((void*)b,&original,sizeof original);return 0;
 case GETPID:return 1;
 case HOSTNAME:assert(!memcmp((char*)a,"box",3)&&b==3&&c==1);return 0;
 case TTYSETPGRP:assert(!a&&b==1);groups++;return 0;
 case TTYSET:assert(!a&&!memcmp((void*)b,&original,sizeof original));assert(c==(resets?2:0));resets++;return 0;
 case MONOTICKS:return ticks;
 case FORK:if(phase)return 0;if(++launches==2)longjmp(stop,1);return 2;
 case WAITX:assert((intptr_t)a==-1);if(c){assert(c==1);return waits++==2?4:-10;}
  if(waits++==0)return 3;*(int*)b=127<<8;return 2;
 case SLEEP:assert(a>0&&a<=10);ticks+=a;return 0;
 case EXEC:{char **av=(char**)b,**env=(char**)c;assert(!strcmp((char*)a,"/bin/sh")&&!strcmp(av[0],"/bin/sh")&&!av[1]);
  for(;*env;env++)if(!strcmp(*env,"LANG=C")||!strcmp(*env,"TERM=dumb")||!strcmp(*env,"TMPDIR=/tmp"))envok++;
  return -8;}
 default:assert(0);return -1;
 }
}
static void mockexit(int status){assert(status==127);exits++;longjmp(stop,2);}
#define S(n,a,b,c) mock(n,(uintptr_t)(a),(uintptr_t)(b),(uintptr_t)(c))
#define fork() S(FORK,0,0,0)
#define exec(p,a,e) S(EXEC,p,a,e)
#define exit(s) mockexit(s)
#define main init_main
@INIT@
#undef main
int main(void){original.lflag=7;original.cc[0]=3;
 if(!setjmp(stop))init_main(0,0);
 assert(launches==2&&groups==2&&resets==2&&ticks==25&&waits>=4&&banners==1);
 phase=1;groups=resets=0;
 if(!setjmp(stop))init_main(0,0);
 assert(exits==1&&envok==3&&groups==1&&resets==1&&banners==2);
 puts("PID 1 actual control flow PASS: terminal reset, orphan reap, backoff, exec environment, failure exit");return 0;}
'''
with tempfile.TemporaryDirectory() as t:
 p=Path(t)/'init.c';p.write_text(HARNESS.replace('@INIT@',(ROOT/'user/init.c').read_text().replace('#include "u.h"','')))
 e=p.with_suffix('');subprocess.run(['cc','-I',str(ROOT),str(p),'-o',str(e)],check=True);subprocess.run([str(e)],check=True)
