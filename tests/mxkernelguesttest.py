#!/usr/bin/env python3
"""Kernel ABI 74 native regression: disposable QEMU guest, no disk, guest MCC."""
import os,select,shutil,subprocess,time
from pathlib import Path
ROOT=Path(__file__).resolve().parent.parent
SOURCE=r'''#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <termios.h>
#include <pty.h>
#include <minixel.h>
#include <mxabi.h>
#include <string.h>
#include <stdio.h>
struct atreq {int op,fd,fd2;unsigned int path,b,c,flags;};
int main(void){
 char b[32];struct atreq a;int f,m,s,df;unsigned int tick;struct termios t;
 if(mkdir("/tmp/k73",0700))return 1;
 if(mx_call(MX_SYS_SYMLINK,(unsigned)"/tmp/k73/link",(unsigned)"target",0))return 2;
 f=open("/tmp/k73/link",O_RDWR|O_CREAT,0600);
 if(f<0||write(f,"abc",3)!=3||close(f))return 3;
 if(mx_call(MX_SYS_READLINK,(unsigned)"/tmp/k73/link",(unsigned)b,32)!=6)return 4;
 if(memcmp(b,"target",6))return 5;
 df=open("/tmp/k73",O_RDONLY);if(df<0)return 6;
 a.op=MX_SYS_OPENMODE;a.fd=df;a.fd2=0;a.path=(unsigned)"target";a.b=0;a.c=0;a.flags=0;
 f=mx_call(MX_SYS_ATOP,(unsigned)&a,0,0);if(f<0||read(f,b,3)!=3||memcmp(b,"abc",3))return 7;
 if(close(f)||close(df))return 8;
 if(unlink("/tmp/k73/link")||unlink("/tmp/k73/target")||rmdir("/tmp/k73"))return 9;
 if(openpty(&m,&s,0,0,0)||tcgetattr(m,&t))return 10;
 t.c_cc[VMIN]=0;t.c_cc[VTIME]=2;if(tcsetattr(s,TCSANOW,&t))return 11;
 tick=mx_call(MX_SYS_MONOTICKS,0,0,0);if(read(s,b,10)!=0)return 12;
 if((unsigned)mx_call(MX_SYS_MONOTICKS,0,0,0)-tick<20)return 13;
 t.c_cc[VMIN]=3;t.c_cc[VTIME]=0;if(tcsetattr(s,TCSANOW,&t))return 14;
 if(write(m,"abc",3)!=3||read(s,b,10)!=3||memcmp(b,"abc",3))return 15;
 if(close(m)||close(s))return 16;return 42;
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
   expect("echo '"+line+"' "+('>' if i==0 else '>>')+' /tmp/mxkernel73.c','')
  expect('mcc -I /usr/include -c /tmp/mxkernel73.c -o /tmp/mxkernel73.o; echo $?','0\n')
  expect('mcc --link /tmp/mxkernel73.o /usr/lib/crt0.o /usr/lib/libc.mxa -o /tmp/mxkernel73; echo $?','0\n')
  expect('/tmp/mxkernel73; echo $?','42\n')
  print('Native kernel ABI 74 VFS and PTY timing: PASS')
 finally:
  p.terminate()
  try:p.wait(timeout=3)
  except subprocess.TimeoutExpired:p.kill();p.wait()
if __name__=='__main__':main()
