#!/usr/bin/env python3
"""Non-network native ABI stress smoke test: disposable QEMU guest, no disk, guest MCC."""
import os,select,shutil,subprocess,time
from pathlib import Path
ROOT=Path(__file__).resolve().parent.parent
SOURCE=r'''#include <unistd.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <grp.h>
#include <string.h>
static volatile sig_atomic_t seen;
static void handler(int n){seen=n;}
static char buf[4096];
int main(int argc,char **argv){
 int p[2],child,status;char c;struct sigaction a;
 if(argc>1)return fcntl(10,F_GETFD)==-1&&errno==EBADF?42:1;
 if(pipe(p)||fcntl(p[1],F_SETFL,O_NONBLOCK))return 2;
 if(write(p[1],buf,4095)!=4095)return 3;
 if(write(p[1],buf,2)!=-1||errno!=EAGAIN)return 4;
 if(read(p[0],buf,4096)!=4095)return 5;
 if(fcntl(p[1],F_SETFL,0))return 6;
 if(dup2(p[0],10)!=10||fcntl(10,F_SETFD,FD_CLOEXEC))return 7;
 child=fork();if(child<0)return 8;
 if(!child){char *v[]={"mxnn","child",0};execv("/tmp/mxnn",v);_exit(9);}
 if(waitpid(child,&status,0)!=child||!WIFEXITED(status)||WEXITSTATUS(status)!=42)return 10;
 close(10);
 a.sa_handler=handler;a.sa_mask=0;a.sa_flags=SA_RESTART;
 if(sigaction(SIGUSR1,&a,0))return 11;
 child=fork();if(child<0)return 12;
 if(!child){close(p[0]);sleep(1);kill(getppid(),SIGUSR1);sleep(1);write(p[1],"a",1);_exit(42);}
 close(p[1]);if(read(p[0],&c,1)!=1||c!=97||seen!=SIGUSR1)return 13;
 if(waitpid(child,&status,0)!=child||WEXITSTATUS(status)!=42)return 14;
 close(p[0]);if(pipe(p))return 15;close(p[0]);
 if(signal(SIGPIPE,SIG_IGN)==SIG_ERR)return 16;
 if(write(p[1],"a",1)!=-1||errno!=EPIPE)return 17;close(p[1]);
 child=fork();if(child<0)return 18;
 if(!child){gid_t g[2];g[0]=123;g[1]=234;
 if(setgroups(2,g)||seteuid(100)||getuid()!=0||geteuid()!=100)_exit(19);
 if(getgroups(2,g)!=2||g[1]!=234||seteuid(0)||setuid(100))_exit(20);
 if(seteuid(0)!=-1||getuid()!=100||geteuid()!=100)_exit(21);_exit(42);}
 if(waitpid(child,&status,0)!=child||WEXITSTATUS(status)!=42)return 22;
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
   expect("echo '"+line+"' "+('>' if i==0 else '>>')+' /tmp/mxnn.c','')
  expect('mcc -I /usr/include -c /tmp/mxnn.c -o /tmp/mxnn.o; echo $?','0\n')
  expect('mcc --link /tmp/mxnn.o /usr/lib/crt0.o /usr/lib/libc.mxa -o /tmp/mxnn; echo $?','0\n')
  expect('/tmp/mxnn; echo $?','42\n')
  print('Native descriptor, signal restart, pipe atomicity and credential test: PASS')
 finally:
  p.terminate()
  try:p.wait(timeout=3)
  except subprocess.TimeoutExpired:p.kill();p.wait()
if __name__=='__main__':main()
