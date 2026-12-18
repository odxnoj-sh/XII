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
#include <sys/file.h>
#include <fcntl.h>
#include <errno.h>
#include <wchar.h>
#include <locale.h>
#include <glob.h>
#include <fnmatch.h>
#include <string.h>
int main(void){
int s=0,p=fork();if(p<0)return 1;
if(!p){sleep(10);_exit(1);}
if(setpgid(p,p)||getpgid(p)!=p)return 2;
if(waitpid(-p,&s,WNOHANG)||kill(-p,SIGTERM))return 3;
if(waitpid(-p,&s,0)!=p||!WIFSIGNALED(s)||WTERMSIG(s)!=SIGTERM)return 4;
int a=open("/tmp/mxapi3/lock",O_CREAT|O_RDWR,0600);if(a<0)return 5;
if(flock(a,LOCK_EX))return 6;
int d=dup(a);if(d<0||close(a))return 7;
int b=open("/tmp/mxapi3/lock",O_RDWR);if(b<0)return 8;
if(flock(b,LOCK_SH|LOCK_NB)!=-1||errno!=EWOULDBLOCK)return 9;
int f[2];if(pipe(f))return 10;
p=fork();if(p<0)return 11;
if(!p){close(f[0]);close(d);
if(flock(b,LOCK_EX|LOCK_NB)!=-1)_exit(12);
if(write(f[1],"r",1)!=1)_exit(13);close(f[1]);
if(flock(b,LOCK_EX))_exit(14);
if(flock(b,LOCK_UN))_exit(15);close(b);_exit(42);}
close(f[1]);char ready;if(read(f[0],&ready,1)!=1||ready!=114)return 16;close(f[0]);
if(close(d)||waitpid(p,&s,0)!=p||WEXITSTATUS(s)!=42||!WIFEXITED(s))return 17;
if(flock(b,LOCK_EX|LOCK_NB)||close(b))return 18;
if(fnmatch("[[:digit:]][[:alpha:]]","3a",0))return 19;
glob_t g;if(glob("/tmp/mxapi3/lock",0,0,&g))return 20;
if(glob("/tmp/mxapi3/lock",GLOB_APPEND,0,&g)||g.gl_pathc!=2)return 21;globfree(&g);
mbstate_t st={0,0,0};wchar_t wc;char out[4];
if(!setlocale(LC_CTYPE,"C.UTF-8"))return 22;
if(mbrtowc(&wc,"\xc9",1,&st)!=(size_t)-2)return 23;
if(mbrtowc(&wc,"\x99",1,&st)!=1||wc!=0x259)return 24;
if(wcrtomb(out,wc,&st)!=2||memcmp(out,"\xc9\x99",2))return 25;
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
        expect('mkdir /tmp/mxapi3; echo $?','0\n')
        for i,line in enumerate(SOURCE.splitlines()):
            assert "'" not in line and len(line)<120
            expect("echo '"+line+"' "+('>' if i==0 else '>>')+' /tmp/mxapi3.c','')
        expect('mcc -I /usr/include -c /tmp/mxapi3.c -o /tmp/mxapi3.o; echo $?','0\n')
        expect('mcc --link /tmp/mxapi3.o /usr/lib/crt0.o /usr/lib/libc.mxa -o /tmp/mxapi3-test; echo $?','0\n')
        expect('/tmp/mxapi3-test; echo $?','42\n')
        print('Native guest MCC + groups, flock, glob and UTF-8: PASS')
    finally:
        p.terminate()
        try:p.wait(timeout=3)
        except subprocess.TimeoutExpired:p.kill();p.wait()
if __name__=='__main__':main()
