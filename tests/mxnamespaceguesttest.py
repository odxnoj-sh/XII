#!/usr/bin/env python3
"""Real QEMU FIFO, chroot and hostname checks; native MCC, disposable guest."""
import os, select, shutil, subprocess, time
from pathlib import Path
ROOT=Path(__file__).resolve().parent.parent
SOURCE=r'''#include <sys/stat.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <errno.h>
#include <string.h>
#include <poll.h>
#include <stdio.h>
#include <math.h>
static volatile int alarmed;
static void caught(int s){alarmed=s;}
static int childok(int p){int s;return waitpid(p,&s,0)==p&&s==0;}
int main(void){
 struct stat st;struct utsname u;struct pollfd po;
 char b[80],original[65];int f,p,g,s;
 umask(0022);
 if(mkfifo("/tmp/ff",0666)||stat("/tmp/ff",&st))return 1;
 if(!S_ISFIFO(st.st_mode)||(st.st_mode&0777)!=0644)return 2;
 if(mkfifo("/tmp/ff",0600)!=-1||errno!=EEXIST)return 3;
 if(open("/tmp/ff",O_WRONLY|O_NONBLOCK)!=-1||errno!=ENXIO)return 4;
 f=open("/tmp/ff",O_RDONLY|O_NONBLOCK);if(f<0||read(f,b,1)!=0)return 5;
 if(close(f)||mknod("/tmp/ff2",S_IFIFO|0600,0))return 6;
 if(mknod("/tmp/baddev",S_IFCHR|0600,0)!=-1||errno!=ENOSYS)return 7;
 p=fork();if(p<0)return 8;
 if(!p){
  f=open("/tmp/ff",O_WRONLY);if(f<0)_exit(1);
  if(write(f,"hello",5)!=5||close(f))_exit(2);_exit(0);
 }
 f=open("/tmp/ff",O_RDONLY);if(f<0)return 9;
 if(read(f,b,5)!=5||memcmp(b,"hello",5)||read(f,b,1)!=0)return 10;
 if(close(f)||!childok(p))return 11;
 f=open("/tmp/ff",O_RDWR|O_NONBLOCK);if(f<0)return 12;
 if(read(f,b,1)!=-1||errno!=EAGAIN)return 13;
 if(write(f,"abc",3)!=3)return 14;
 po.fd=f;po.events=POLLIN|POLLOUT;po.revents=0;
 if(poll(&po,1,0)!=1||po.revents!=(POLLIN|POLLOUT))return 15;
 if(read(f,b,3)!=3||memcmp(b,"abc",3))return 16;
 if(lseek(f,0,SEEK_SET)!=-1||errno!=ESPIPE||close(f))return 17;
 if(signal(SIGALRM,caught)==SIG_ERR)return 18;
 alarm(1);if(open("/tmp/ff",O_RDONLY)!=-1||errno!=EINTR||alarmed!=SIGALRM)return 19;
 if(open("/tmp/ff",O_WRONLY|O_NONBLOCK)!=-1||errno!=ENXIO)return 20;
 if(link("/tmp/ff","/tmp/fflink")||unlink("/tmp/ff")||stat("/tmp/fflink",&st))return 21;
 if(st.st_nlink!=1||!S_ISFIFO(st.st_mode))return 22;
 if(gethostname(original,sizeof(original)))return 23;
 if(sethostname("mx-test",7)||gethostname(b,sizeof(b))||strcmp(b,"mx-test"))return 24;
 if(uname(&u)||strcmp(u.nodename,"mx-test"))return 25;
 if(gethostname(b,2)!=-1||errno!=ENAMETOOLONG)return 26;
 p=fork();if(p<0)return 27;
 if(!p){if(setuid(99))_exit(1);if(sethostname("bad",3)!=-1||errno!=EPERM)_exit(2);_exit(0);}
 if(!childok(p)||sethostname(original,strlen(original)))return 28;
 if(mkdir("/tmp/jail",0755)||mkdir("/tmp/jail/sub",0755))return 29;
 f=open("/tmp/outside",O_WRONLY|O_CREAT,0600);if(f<0||close(f))return 30;
 f=open("/tmp/jail/inside",O_WRONLY|O_CREAT,0600);if(f<0||close(f))return 31;
 if(symlink("/inside","/tmp/jail/abs"))return 32;
 if(symlink("../../outside","/tmp/jail/up"))return 33;
 p=fork();if(p<0)return 34;
 if(!p){
  g=open("/tmp",O_RDONLY|O_DIRECTORY);if(g<0)_exit(1);
  if(chroot("/tmp/jail")||!getcwd(b,sizeof(b))||strcmp(b,"/"))_exit(2);
  if(stat("/inside",&st)||stat("/abs",&st))_exit(3);
  if(stat("/../outside",&st)==0||stat("/up",&st)==0)_exit(4);
  if(fchdir(g)!=-1||errno!=EACCES)_exit(5);
  if(openat(g,"outside",O_RDONLY)!=-1||errno!=EACCES)_exit(6);
  if(chdir("/sub")||!getcwd(b,sizeof(b))||strcmp(b,"/sub"))_exit(7);
  if(chdir("../../../")||!getcwd(b,sizeof(b))||strcmp(b,"/"))_exit(8);
  if(gethostname(b,sizeof(b))||strcmp(b,original))_exit(9);
  f=fork();if(f<0)_exit(10);
  if(!f){if(stat("/inside",&st)||stat("/outside",&st)==0)_exit(11);_exit(0);}
  if(!childok(f))_exit(12);_exit(0);
 }
 if(waitpid(p,&s,0)!=p||s)return 35;
 if(stat("/tmp/outside",&st))return 36;
 p=fork();if(p<0)return 37;
 if(!p){if(setuid(99))_exit(1);if(chroot("/tmp/jail")!=-1||errno!=EPERM)_exit(2);_exit(0);}
 if(!childok(p))return 38;
 f=open("/tmp/owner",O_CREAT|O_RDWR,0600);if(f<0)return 39;
 if(chmod("/tmp/owner",S_IFREG|0640)||fstat(f,&st)||(st.st_mode&0777)!=0640)return 49;
 if(fchmod(f,S_IFREG|0601)||fstat(f,&st)||(st.st_mode&0777)!=0601)return 50;
 if(fchmodat(AT_FDCWD,"/tmp/owner",S_IFREG|0751,0)||fstat(f,&st)||(st.st_mode&0777)!=0751)return 51;
 if(chmod("/tmp/owner",S_IFREG|S_ISUID|0600)!=-1||errno!=EINVAL)return 52;
 if(fchmod(f,S_IFREG|S_ISVTX|0600)!=-1||errno!=EINVAL)return 53;
 if(unlink("/tmp/owner")||fchown(f,99,98)||fstat(f,&st))return 40;
 if(st.st_uid!=99||st.st_gid!=98||close(f))return 41;
 if(stpcpy(b,"abc")!=b+3||strcmp(b,"abc"))return 43;
 if(stpncpy(b,"a",5)!=b+1||b[1]||b[4])return 44;
 if(strchrnul("abc",120)[0]!=0)return 45;
 if(fabs(exp(1.0)-2.718281828459045)>1e-14)return 46;
 if(fabs(log(2.0)-0.6931471805599453)>1e-14)return 47;
 if(fabs(hypot(3.0,4.0)-5.0)>1e-14)return 48;
 return 42;
}'''
def main():
 if not shutil.which('qemu-system-i386'):raise SystemExit('QEMU unavailable; namespace tests NOT RUN')
 p=subprocess.Popen(['qemu-system-i386','-accel','tcg','-cpu','pentium3','-m','128M',
  '-cdrom',str(ROOT/'dist/minixel.iso'),'-boot','d','-display','none','-monitor','none',
  '-serial','stdio','-no-reboot','-nic','none'],stdin=subprocess.PIPE,stdout=subprocess.PIPE)
 def prompt():
  b=b'';deadline=time.monotonic()+180
  while not b.endswith(b'# '):
   left=deadline-time.monotonic()
   if left<=0 or not select.select([p.stdout],[],[],left)[0]:raise RuntimeError('guest timeout '+repr(b[-600:]))
   x=os.read(p.stdout.fileno(),8192)
   if not x:raise RuntimeError('guest stopped '+repr(b[-600:]))
   b+=x
   if len(b)>1048576:raise RuntimeError('excessive output')
  return b[:-2].replace(b'\r',b'').decode('ascii','replace')
 def expect(s,w):
  p.stdin.write((s+'\n').encode());p.stdin.flush();got=prompt()
  assert got==s+'\n'+w,(s,got,w)
 try:
  prompt()
  for i,line in enumerate(SOURCE.splitlines()):
   assert "'" not in line and len(line)<120,line
   expect("echo '"+line+"' "+('>' if i==0 else '>>')+' /tmp/mxns.c','')
  expect('mcc -I /usr/include -c /tmp/mxns.c -o /tmp/mxns.o; echo $?','0\n')
  expect('mcc --link /tmp/mxns.o /usr/lib/crt0.o /usr/lib/libc.mxa -o /tmp/mxns; echo $?','0\n')
  expect('/tmp/mxns; echo $?','42\n')
  print('Native FIFO, chroot, hostname, descriptor ownership, Picolibc strings and libm PASS')
 finally:
  p.terminate()
  try:p.wait(timeout=3)
  except subprocess.TimeoutExpired:p.kill();p.wait()
if __name__=='__main__':main()
