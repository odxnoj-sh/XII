#!/usr/bin/env python3
"""R5 native ABI smoke test: disposable QEMU guest, no disk, guest MCC."""
import os,select,shutil,subprocess,time
from pathlib import Path
ROOT=Path(__file__).resolve().parent.parent
SOURCE=r'''#include <unistd.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <signal.h>
#include <regex.h>
#include <termios.h>
#include <pwd.h>
#include <grp.h>
#include <string.h>
int main(void){
 struct stat st; int s; struct termios t;
 if(getuid()||getgid()||!getpwuid(0)||!getgrgid(0))return 1;
 if(tcgetattr(0,&t)||!isatty(0)||!tcgetpgrp(0))return 2;
 if(mkdir("/tmp/mx5dir",0755)||chmod("/tmp/mx5dir",0700))return 3;
 if(chown("/tmp/mx5dir",100,200)||stat("/tmp/mx5dir",&st))return 4;
 if(st.st_uid!=100||st.st_gid!=200)return 5;
 int p=fork(); if(p<0)return 6;
 if(!p){
 if(setgid(200)||setuid(100)||setuid(0)!=-1)_exit(7);
 if(getuid()!=100||getgid()!=200||kill(1,0)!=-1)_exit(8);
 int f=open("/tmp/mx5dir/file",O_CREAT|O_WRONLY,0600);
 if(f<0||fstat(f,&st)||st.st_uid!=100||st.st_gid!=200)_exit(9);
 if(open("/kern/power",O_WRONLY)>=0||chown("/tmp/mx5dir/file",0,0)>=0)_exit(10);
 close(f);raise(SIGSTOP);_exit(42);
 }
 if(waitpid(p,&s,WUNTRACED)!=p||!WIFSTOPPED(s)||WSTOPSIG(s)!=SIGSTOP)return 11;
 if(kill(p,SIGCONT)||waitpid(p,&s,0)!=p||!WIFEXITED(s)||WEXITSTATUS(s)!=42)return 12;
 regex_t r;regmatch_t m[2];
 if(regcomp(&r,"(ab|a)+c",REG_EXTENDED)||regexec(&r,"xababcy",2,m,0))return 13;
 if(m[0].rm_so!=1||m[0].rm_eo!=6)return 14;
 regfree(&r);unlink("/tmp/mx5dir/file");rmdir("/tmp/mx5dir");return 42;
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
   expect("echo '"+line+"' "+('>' if i==0 else '>>')+' /tmp/mx5.c','')
  expect('mcc -I /usr/include -c /tmp/mx5.c -o /tmp/mx5.o; echo $?','0\n')
  expect('mcc --link /tmp/mx5.o /usr/lib/crt0.o /usr/lib/libc.mxa -o /tmp/mx5; echo $?','0\n')
  expect('/tmp/mx5; echo $?','42\n')
  print('Native R5 credentials, VFS, stop/continue, TTY metadata and regex: PASS')
 finally:
  p.terminate()
  try:p.wait(timeout=3)
  except subprocess.TimeoutExpired:p.kill();p.wait()
if __name__=='__main__':main()
