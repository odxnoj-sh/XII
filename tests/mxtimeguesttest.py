#!/usr/bin/env python3
"""Native MCC timestamp APIs, automatic updates and disk round trip; disposable disk only."""
import os, select, shutil, subprocess, sys, tempfile, time
from pathlib import Path
ROOT=Path(__file__).resolve().parent.parent
SOURCE=r'''#include <sys/stat.h>
#include <sys/time.h>
#include <utime.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <stdio.h>
#include <mxabi.h>
#include <minixel.h>
static int fixed(struct stat*s){
 return s->st_atim.tv_sec==-1LL && s->st_atim.tv_nsec==123 &&
 s->st_mtim.tv_sec==4294967301LL && s->st_mtim.tv_nsec==456;
}
int main(int argc,char**argv){
 struct stat s,q; struct timespec t[2]; struct timeval v[2];
 struct utimbuf u; int f,d;
 if(sizeof(struct timespec)!=12)return 1;
 if(argc>1){
  if(stat("/home/timed",&s)||stat("/home/timedlink",&q))return 2;
  if(!fixed(&s)||!fixed(&q)||s.st_ino!=q.st_ino)return 3;
  return 42;
 }
 f=open("/home/timed",O_CREAT|O_RDWR,0600);if(f<0)return 4;
 if(write(f,"x",1)!=1||fstat(f,&s)||s.st_mtime<1700000000LL)return 5;
 t[0].tv_sec=-1LL;t[0].tv_nsec=123;
 t[1].tv_sec=4294967301LL;t[1].tv_nsec=456;
 if(futimens(f,t)||fstat(f,&s)||!fixed(&s))return 6;
 if(stat("/home/timed",&q)||!fixed(&q))return 7;
 d=open("/home",O_RDONLY|O_DIRECTORY);if(d<0)return 8;
 if(fstatat(d,"timed",&s,0)||!fixed(&s))return 9;
 if(symlink("timed","/home/tslink"))return 10;
 if(utimensat(d,"tslink",t,AT_SYMLINK_NOFOLLOW))return 11;
 if(lstat("/home/tslink",&s)||!fixed(&s)||!S_ISLNK(s.st_mode))return 12;
 t[0].tv_nsec=UTIME_OMIT;t[1].tv_nsec=UTIME_NOW;
 if(futimens(f,t)||fstat(f,&s)||s.st_atime!=-1LL||s.st_mtime<1700000000LL)return 13;
 t[1].tv_nsec=1000000000;
 if(futimens(f,t)!=-1||errno!=EINVAL)return 14;
 if(fstat(f,&q)||q.st_mtime!=s.st_mtime||q.st_mtim.tv_nsec!=s.st_mtim.tv_nsec)return 15;
 u.actime=10;u.modtime=20;
 if(utime("/home/timed",&u)||fstat(f,&s)||s.st_atime!=10||s.st_mtime!=20)return 16;
 v[0].tv_sec=30;v[0].tv_usec=123456;v[1].tv_sec=40;v[1].tv_usec=654321;
 if(futimes(f,v)||fstat(f,&s)||s.st_atim.tv_nsec!=123456000)return 17;
 if(utimes("/home/timed",v)||fstat(f,&s)||s.st_mtim.tv_nsec!=654321000)return 18;
 if(write(f,"z",1)!=1||fstat(f,&s)||s.st_mtime<1700000000LL)return 19;
 t[0].tv_sec=-1LL;t[0].tv_nsec=123;t[1].tv_sec=4294967301LL;t[1].tv_nsec=456;
 if(utimensat(d,"timed",t,0)||fstat(f,&s)||!fixed(&s))return 20;
 if(link("/home/timed","/home/timedlink")||close(f)||close(d))return 21;
 f=open("/tmp/unlinked",O_CREAT|O_RDWR,0600);if(f<0)return 22;
 if(unlink("/tmp/unlinked")||futimens(f,t)||fstat(f,&s)||!fixed(&s))return 23;
 if(close(f))return 24;
 return 42;
}'''

def boot(disk,verify):
 iso=ROOT/'dist/minixel.iso'
 p=subprocess.Popen(['qemu-system-i386','-accel','tcg','-cpu','pentium3','-m','128M',
   '-cdrom',str(iso),'-boot','d','-display','none','-monitor','none','-serial','stdio',
   '-no-reboot','-nic','none','-drive',f'file={disk},format=raw,if=ide,index=0'],
   stdin=subprocess.PIPE,stdout=subprocess.PIPE)
 def prompt():
  b=b'';deadline=time.monotonic()+180
  while not b.endswith(b'# '):
   left=deadline-time.monotonic()
   if left<=0 or not select.select([p.stdout],[],[],left)[0]:raise RuntimeError('guest timeout '+repr(b[-600:]))
   data=os.read(p.stdout.fileno(),8192)
   if not data:raise RuntimeError('guest stopped '+repr(b[-600:]))
   b+=data
   if len(b)>1048576:raise RuntimeError('excessive output')
  return b[:-2].replace(b'\r',b'').decode('ascii','replace')
 def cmd(s,w):
  p.stdin.write((s+'\n').encode());p.stdin.flush();out=prompt()
  assert out==s+'\n'+w,(s,out,w)
 try:
  prompt()
  for i,line in enumerate(SOURCE.splitlines()):
   assert "'" not in line and len(line)<120,line
   cmd("echo '"+line+"' "+('>' if i==0 else '>>')+' /tmp/mxtimes.c','')
  cmd('mcc -I /usr/include -c /tmp/mxtimes.c -o /tmp/mxtimes.o; echo $?','0\n')
  cmd('mcc --link /tmp/mxtimes.o /usr/lib/crt0.o /usr/lib/libc.mxa -o /tmp/mxtimes; echo $?','0\n')
  cmd('/tmp/mxtimes'+(' verify' if verify else '')+'; echo $?','42\n')
  if not verify:cmd('sync; echo $?','0\n')
 finally:
  p.terminate()
  try:p.wait(timeout=3)
  except subprocess.TimeoutExpired:p.kill();p.wait()

def main():
 if not shutil.which('qemu-system-i386'):raise SystemExit('QEMU unavailable; native timestamp tests NOT RUN')
 with tempfile.TemporaryDirectory() as tmp:
  disk=Path(tmp)/'home.img'
  subprocess.run([sys.executable,str(ROOT/'tools/image.py'),str(disk)],check=True)
  boot(disk,False);boot(disk,True)
 print('Native timestamp ABI, automatic write stamps, 64-bit values, symlinks, unlinked descriptors and snapshot reboot PASS')
if __name__=='__main__':main()
