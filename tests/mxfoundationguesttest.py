#!/usr/bin/env python3
"""Non-network native ABI stress smoke test: disposable QEMU guest, no disk, guest MCC."""
import os,select,shutil,subprocess,time
from pathlib import Path
ROOT=Path(__file__).resolve().parent.parent
SOURCE=r'''#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <poll.h>
#include <pty.h>
#include <errno.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
int main(void){
 char b[32],name[32];struct stat st;int m,s;
 int f=open("/tmp/mxfdata",O_RDWR|O_CREAT|O_TRUNC,0600);
 if(f<0||write(f,"abcdef",6)!=6||ftruncate(f,3)||ftruncate(f,8))return 1;
 if(fstat(f,&st)||st.st_size!=8||lseek(f,0,SEEK_SET))return 2;
 if(read(f,b,8)!=8||memcmp(b,"abc\0\0\0\0\0",8))return 3;
 if(fchmod(f,0640)||fstat(f,&st)||(st.st_mode&0777)!=0640)return 4;
 close(f);unlink("/tmp/mxfdata");
 if(openpty(&m,&s,name,0,0)||!isatty(s)||strcmp(ttyname(s),name))return 5;
 if(write(m,"abc",3)!=3||read(s,b,3)!=3||memcmp(b,"abc",3))return 6;
 if(write(s,"def",3)!=3||read(m,b,3)!=3||memcmp(b,"def",3))return 7;
 if(fcntl(s,F_SETFL,O_NONBLOCK)||read(s,b,1)!=-1||errno!=EAGAIN)return 8;
 struct pollfd p;p.fd=s;p.events=POLLIN;
 if(poll(&p,1,0)!=0||write(m,"hi",2)!=2||poll(&p,1,0)!=1)return 9;
 if(close(m)||read(s,b,2)!=2||memcmp(b,"hi",2)||read(s,b,1)!=0)return 10;
 close(s);if(access(name,F_OK)==0)return 11;
 FILE *fp=tmpfile();if(!fp||setvbuf(fp,0,_IOFBF,32))return 12;
 if(fputs("test",fp)||ftell(fp)!=4||fseek(fp,0,SEEK_SET))return 13;
 if(fread(b,1,4,fp)!=4||memcmp(b,"test",4)||fclose(fp))return 14;
 if(openpty(&m,&s,name,0,0))return 15;
 struct termios t;if(tcgetattr(s,&t))return 16;
 t.c_lflag=ICANON|ECHO;if(tcsetattr(s,TCSANOW,&t))return 17;
 if(fcntl(s,F_SETFL,O_NONBLOCK)||write(m,"ab\bcd",5)!=5)return 18;
 if(read(s,b,1)!=-1||errno!=EAGAIN)return 19;
 if(write(m,"\n",1)!=1||read(s,b,10)!=4||memcmp(b,"acd\n",4))return 20;
 close(m);close(s);
 char *mem=0;size_t n=0;fp=open_memstream(&mem,&n);
 if(!fp||fputs("abc",fp)||fclose(fp)||n!=3||strcmp(mem,"abc"))return 21;
 free(mem);int e;double frac=frexp(8.0,&e);
 if(frac!=0.5||e!=4||fmod(-5.5,2.0)!=-1.5)return 22;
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
   expect("echo '"+line+"' "+('>' if i==0 else '>>')+' /tmp/mxfound.c','')
  expect('mcc -I /usr/include -c /tmp/mxfound.c -o /tmp/mxfound.o; echo $?','0\n')
  expect('mcc --link /tmp/mxfound.o /usr/lib/crt0.o /usr/lib/libc.mxa -o /tmp/mxfound; echo $?','0\n')
  expect('/tmp/mxfound; echo $?','42\n')
  print('Native VFS, PTY and stdio test: PASS')
 finally:
  p.terminate()
  try:p.wait(timeout=3)
  except subprocess.TimeoutExpired:p.kill();p.wait()
if __name__=='__main__':main()
