#!/usr/bin/env python3
"""Native priority, scheduling and child CPU accounting in a disposable QEMU guest."""
import os, select, shutil, subprocess, time
from pathlib import Path
ROOT=Path(__file__).resolve().parent.parent
SOURCE=r'''#include <unistd.h>
#include <sys/resource.h>
#include <sys/times.h>
#include <sys/wait.h>
#include <minixel.h>
#include <mxabi.h>
#include <errno.h>
#include <stdio.h>
static int worker(int gate,int out,int nice){
 unsigned int end, t, total;
 struct tms a,b;
 volatile unsigned int x=1;
 if(setpriority(PRIO_PROCESS,0,nice))return 1;
 if(read(gate,&end,4)!=4)return 2;
 if(times(&a)==(clock_t)-1)return 3;
 while((int)(end-mx_monoticks())>0){
  for(t=0;t<10000;t++)x=x*1664525u+1013904223u;
 }
 if(times(&b)==(clock_t)-1)return 4;
 total=b.tms_utime-a.tms_utime;
 if(write(out,&total,4)!=4)return 5;
 return 0;
}
int main(void){
 struct tms a,b;
 struct rusage r;
 int gate[2],fast[2],slow[2],p,q,s;
 unsigned int end,f,g;
 if(getpriority(PRIO_PROCESS,0)!=0)return 1;
 if(setpriority(PRIO_PROCESS,0,-1))return 2;
 errno=0;if(getpriority(PRIO_PROCESS,0)!=-1||errno)return 3;
 if(pipe(gate)||pipe(fast)||pipe(slow))return 4;
 if(times(&a)==(clock_t)-1)return 5;
 p=fork();if(p<0)return 6;
 if(!p){
  errno=0;if(getpriority(PRIO_PROCESS,0)!=-1||errno)_exit(11);
  _exit(worker(gate[0],fast[1],-20));
 }
 q=fork();if(q<0)return 7;
 if(!q)_exit(worker(gate[0],slow[1],19));
 end=mx_monoticks()+150;
 if(write(gate[1],&end,4)!=4||write(gate[1],&end,4)!=4)return 8;
 close(gate[0]);close(gate[1]);close(fast[1]);close(slow[1]);
 if(read(fast[0],&f,4)!=4||read(slow[0],&g,4)!=4)return 9;
 close(fast[0]);close(slow[0]);
 if(waitpid(p,&s,0)!=p||s||waitpid(q,&s,0)!=q||s)return 10;
 if(times(&b)==(clock_t)-1)return 11;
 printf("fast %u slow %u children %u\n",f,g,b.tms_cutime-a.tms_cutime);
 if(!g||f<=g||b.tms_cutime-a.tms_cutime<f+g)return 12;
 if(getrusage(RUSAGE_CHILDREN,&r))return 13;
 if(r.ru_utime.tv_sec*100+r.ru_utime.tv_usec/10000!=b.tms_cutime)return 14;
 if(mx_call(MX_SYS_CPUTIME,0,0,0)!=-EFAULT)return 15;
 if(setpriority(PRIO_PROCESS,0,0))return 16;
 p=fork();if(p<0)return 17;
 if(!p){
  if(setuid(100))_exit(21);
  if(setpriority(PRIO_PROCESS,0,19))_exit(22);
  if(setpriority(PRIO_PROCESS,0,0)!=-1||errno!=EACCES)_exit(23);
  if(setpriority(PRIO_PROCESS,1,19)!=-1||errno!=EPERM)_exit(24);
  _exit(0);
 }
 if(waitpid(p,&s,0)!=p||s)return 18;
 return 42;
}'''

def main():
 iso=ROOT/'dist/minixel.iso'
 if not iso.is_file():raise SystemExit('Rebuild dist/minixel.iso first')
 if not shutil.which('qemu-system-i386'):raise SystemExit('QEMU unavailable; guest not tested')
 p=subprocess.Popen(['qemu-system-i386','-accel','tcg','-cpu','pentium3','-m','128M',
                     '-cdrom',str(iso),'-boot','d','-display','none','-monitor','none',
                     '-serial','stdio','-no-reboot','-nic','none'],stdin=subprocess.PIPE,stdout=subprocess.PIPE)
 def prompt():
  b=b'';deadline=time.monotonic()+180
  while not b.endswith(b'# '):
   left=deadline-time.monotonic()
   if left<=0 or not select.select([p.stdout],[],[],left)[0]:raise RuntimeError('guest timeout: '+repr(b[-600:]))
   data=os.read(p.stdout.fileno(),8192)
   if not data:raise RuntimeError('guest stopped: '+repr(b[-600:]))
   b+=data
   if len(b)>1024*1024:raise RuntimeError('excessive output')
  return b[:-2].replace(b'\r',b'').decode('ascii','replace')
 def cmd(s):
  p.stdin.write((s+'\n').encode());p.stdin.flush();out=prompt()
  assert out.startswith(s+'\n'),(s,out)
  return out[len(s)+1:]
 def expect(s,w):
  got=cmd(s);assert got==w,(s,got,w)
 try:
  prompt()
  for i,line in enumerate(SOURCE.splitlines()):
   assert "'" not in line and len(line)<120
   expect("echo '"+line+"' "+('>' if i==0 else '>>')+' /tmp/mxpriority.c','')
  expect('mcc -I /usr/include -c /tmp/mxpriority.c -o /tmp/mxpriority.o; echo $?','0\n')
  expect('mcc --link /tmp/mxpriority.o /usr/lib/crt0.o /usr/lib/libc.mxa -o /tmp/mxpriority; echo $?','0\n')
  got=cmd('/tmp/mxpriority; echo $?');print(got,end='',flush=True)
  assert got.endswith('42\n'),got
  print('Native priority, scheduling and reaped child accounting PASS')
 finally:
  p.terminate()
  try:p.wait(timeout=3)
  except subprocess.TimeoutExpired:p.kill();p.wait()
if __name__=='__main__':main()
