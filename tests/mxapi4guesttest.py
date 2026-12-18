#!/usr/bin/env python3
"""Exercise the new ABI in a disposable guest; compile/link using guest MCC.
Requires a successfully rebuilt ISO containing the updated SDK. No disk used.
"""
import os,select,shutil,subprocess,time
from pathlib import Path
ROOT=Path(__file__).resolve().parent.parent
SOURCE=r'''#include <unistd.h>
#include <sys/wait.h>
#include <signal.h>
#include <errno.h>
#include <poll.h>
#include <sys/select.h>
#include <minixel.h>
static volatile sig_atomic_t seen;
static void second(int s){seen+=s==SIGUSR2?10:100;}
static void first(int s){if(s==SIGUSR1){seen++;raise(SIGUSR2);seen++;}}
static void tick(int s){if(s==SIGALRM)seen+=100;}
int main(void){
 sigset_t mask,pending;int st=0;
 if(signal(SIGUSR1,first)==SIG_ERR||signal(SIGUSR2,second)==SIG_ERR)return 1;
 if(sigemptyset(&mask)||sigaddset(&mask,SIGUSR1)||sigprocmask(SIG_BLOCK,&mask,0))return 2;
 if(raise(SIGUSR1)||seen||sigpending(&pending)||!sigismember(&pending,SIGUSR1))return 3;
 if(sigprocmask(SIG_UNBLOCK,&mask,0)||seen!=12)return 4;
 if(sigpending(&pending)||pending)return 5;
 if(signal(SIGALRM,tick)==SIG_ERR||alarm(1))return 6;
 int f[2];if(pipe(f))return 7;
 char c;if(read(f[0],&c,1)!=-1||errno!=EINTR||seen!=112)return 8;
 struct pollfd fd[2];fd[0].fd=f[0];fd[0].events=POLLIN;fd[1].fd=f[1];fd[1].events=POLLOUT;
 if(poll(fd,2,0)!=1||fd[0].revents||fd[1].revents!=POLLOUT)return 13;
 unsigned int start=mx_monoticks();if(poll(fd,1,30)||mx_monoticks()-start<3)return 14;
 if(write(f[1],"x",1)!=1||poll(fd,1,0)!=1||fd[0].revents!=POLLIN)return 15;
 fd_set reads;FD_ZERO(&reads);FD_SET(f[0],&reads);struct timeval zero={0,0};
 if(select(f[0]+1,&reads,0,0,&zero)!=1||!FD_ISSET(f[0],&reads))return 16;
 close(f[1]);if(poll(fd,1,0)!=1||fd[0].revents!=(POLLIN|POLLHUP))return 17;
 if(read(f[0],&c,1)!=1||poll(fd,1,0)!=1||fd[0].revents!=POLLHUP)return 18;
 close(f[0]);
 int p=fork();if(p<0)return 9;if(!p){raise(SIGUSR1);_exit(seen==124?42:1);}
 if(waitpid(p,&st,0)!=p||!WIFEXITED(st)||WEXITSTATUS(st)!=42)return 10;
 p=fork();if(p<0)return 11;if(!p){raise(SIGTERM);_exit(1);}
 if(waitpid(p,&st,0)!=p||!WIFSIGNALED(st)||WTERMSIG(st)!=SIGTERM)return 12;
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
        p.stdin.write((s+'\n').encode());p.stdin.flush();out=prompt();assert out.startswith(s+'\n'),(s,out)
        assert out[len(s)+1:]==w,(s,out,w)
    try:
        prompt()
        expect('mkdir /tmp/mxapi4; echo $?','0\n')
        for i,line in enumerate(SOURCE.splitlines()):
            assert "'" not in line and len(line)<120
            expect("echo '"+line+"' "+('>' if i==0 else '>>')+' /tmp/mxapi4.c','')
        expect('mcc -I /usr/include -c /tmp/mxapi4.c -o /tmp/mxapi4.o; echo $?','0\n')
        expect('mcc --link /tmp/mxapi4.o /usr/lib/crt0.o /usr/lib/libc.mxa -o /tmp/mxapi4-test; echo $?','0\n')
        expect('/tmp/mxapi4-test; echo $?','42\n')
        print('Native guest MCC + signals, masks, nesting, alarm, EINTR, fork, poll and select: PASS')
    finally:
        p.terminate()
        try:p.wait(timeout=3)
        except subprocess.TimeoutExpired:p.kill();p.wait()
if __name__=='__main__':main()
