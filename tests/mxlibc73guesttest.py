#!/usr/bin/env python3
"""Libc ABI 74 native regression: disposable QEMU guest, no disk, guest MCC."""
import os,select,shutil,subprocess,time
from pathlib import Path
ROOT=Path(__file__).resolve().parent.parent
SOURCE=r'''#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <errno.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <termios.h>
#include <pty.h>
#include <setjmp.h>
#include <wchar.h>
#include <math.h>
#include <signal.h>
static jmp_buf jb;
static void deep(int n){if(n)deep(n-1);else longjmp(jb,7);}
int main(void){
 int d,f,m,s,n;char b[192],tmp[32];struct stat st;
 if(mkdir("/tmp/l73",0700))return 1;
 d=open("/tmp/l73",O_RDONLY|O_DIRECTORY|O_CLOEXEC);if(d<0)return 2;
 if(symlinkat("target",d,"link"))return 3;
 f=openat(d,"link",O_RDWR|O_CREAT,0600);if(f<0)return 4;
 if(write(f,"abc",3)!=3||close(f))return 5;
 if(fstatat(d,"link",&st,AT_SYMLINK_NOFOLLOW)||!S_ISLNK(st.st_mode))return 6;
 if(readlinkat(d,"link",b,192)!=6||memcmp(b,"target",6))return 7;
 if(openat(d,"link",O_RDONLY|O_NOFOLLOW)>=0||errno!=ELOOP)return 8;
 if(openat(d,"target",O_WRONLY|O_CREAT|O_EXCL,0600)>=0||errno!=EEXIST)return 9;
 if(fchdir(d)||!realpath("link",b)||strcmp(b,"/tmp/l73/target"))return 10;
 strcpy(tmp,"tempXXXXXX");f=mkstemp(tmp);if(f<0||close(f)||unlink(tmp))return 11;
 if(renameat(d,"target",d,"next")||unlinkat(d,"link",0)||unlinkat(d,"next",0))return 12;
 if(chdir("/")||close(d)||rmdir("/tmp/l73"))return 13;
 if(waitpid(-1,&n,WNOHANG)!=-1||errno!=ECHILD)return 14;
 if(sscanf("42","%d",&n)!=1||n!=42)return 15;
 if(snprintf(b,192,"%a",1.5)<0||strcmp(b,"0x1.8p+0"))return 16;
 if(openpty(&m,&s,0,0,0)||tcflush(s,TCIOFLUSH)||tcdrain(s))return 17;
 if(close(m)||close(s))return 18;
 volatile int v=1;
 switch(setjmp(jb)){case 0:v=2;deep(8);return 19;case 7:break;default:return 20;}
 if(v!=2)return 21;
 wchar_t wa[3]={0x259,0x15f,0},wb[4];
 if(wcscpy(wb,wa)!=wb||wcscmp(wa,wb)||wcschr(wb,0x15f)!=wb+1)return 22;
 if(remainder(7.0,2.0)!=-1.0||nextafter(1.0,2.0)<=1.0)return 23;
 if(kill(2147483647,0)!=-1||errno!=ESRCH)return 24;
 if(kill(1,15)!=-1||errno!=EPERM)return 25;
 return 42;
}'''
def main():
 iso=ROOT/'dist/minixel.iso'
 if not iso.is_file():raise SystemExit('Rebuild dist/minixel.iso first')
 if not shutil.which('qemu-system-i386'):raise SystemExit('QEMU unavailable; guest not tested')
 p=subprocess.Popen(['qemu-system-i386','-accel','tcg','-cpu','pentium3','-m','128M','-cdrom',str(iso),'-boot','d','-display','none','-monitor','none','-serial','stdio','-no-reboot','-nic','none'],stdin=subprocess.PIPE,stdout=subprocess.PIPE)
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
 def expect(s,w):
  p.stdin.write((s+'\n').encode());p.stdin.flush();out=prompt();assert out.startswith(s+'\n'),(s,out);assert out[len(s)+1:]==w,(s,out,w)
 try:
  prompt()
  for i,line in enumerate(SOURCE.splitlines()):
   assert "'" not in line and len(line)<120
   expect("echo '"+line+"' "+('>' if i==0 else '>>')+' /tmp/mxlibc73.c','')
  expect('mcc -I /usr/include -c /tmp/mxlibc73.c -o /tmp/mxlibc73.o; echo $?','0\n')
  expect('mcc --link /tmp/mxlibc73.o /usr/lib/crt0.o /usr/lib/libc.mxa -o /tmp/mxlibc73; echo $?','0\n')
  expect('/tmp/mxlibc73; echo $?','42\n')
  print('Native libc ABI 74 VFS, format, wait, PTY, setjmp, wide strings, libm and signal errors: PASS')
 finally:
  p.terminate()
  try:p.wait(timeout=3)
  except subprocess.TimeoutExpired:p.kill();p.wait()
if __name__=='__main__':main()
