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
#include <sys/stat.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <glob.h>
int main(void){
int s=0;int parent=getpid();int p=fork();
if(p<0)return 1;
if(!p){if(getppid()!=parent)_exit(3);sleep(3);_exit(42);}
if(waitpid(p,&s,WNOHANG)!=0)return 4;
if(waitpid(p,&s,0)!=p||!WIFEXITED(s)||WEXITSTATUS(s)!=42)return 5;
p=fork();if(p<0)return 6;
if(!p){if(setsid()!=getpid())_exit(4);sleep(10);_exit(5);}
if(kill(p,0)||kill(p,SIGTERM))return 7;
if(waitpid(p,&s,0)!=p||!WIFSIGNALED(s)||WTERMSIG(s)!=SIGTERM)return 8;
p=fork();if(p<0)return 9;
if(!p){if(setsid()!=getpid()||getsid(0)!=getpid())_exit(6);_exit(0);}
if(waitpid(p,&s,0)!=p||!WIFEXITED(s)||WEXITSTATUS(s))return 10;
if(kill(1,SIGTERM)==0)return 11;
unsigned int old=umask(077);struct stat st;
int fd=open("/tmp/mxapi2/a",O_WRONLY|O_CREAT|O_EXCL,0666);
if(fd<0||fstat(fd,&st)||(st.st_mode&0777)!=0600)return 12;
if(open("/tmp/mxapi2/a",O_WRONLY|O_CREAT|O_EXCL,0666)>=0)return 13;
FILE*f=fdopen(fd,"w");if(!f||fputs("hello",f)||fclose(f))return 14;
if(mkdir("/tmp/mxapi2/sub",0777)||stat("/tmp/mxapi2/sub",&st))return 15;
if((st.st_mode&0777)!=0700)return 16;umask(old);
if(setenv("MXTEST","ok",1)||strcmp(getenv("MXTEST"),"ok"))return 17;
glob_t g;if(glob("/tmp/mxapi2/*",0,0,&g)||g.gl_pathc!=2)return 18;
globfree(&g);return 42;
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
        expect('mkdir /tmp/mxapi2; echo $?','0\n')
        for i,line in enumerate(SOURCE.splitlines()):
            assert "'" not in line and len(line)<120
            expect("echo '"+line+"' "+('>' if i==0 else '>>')+' /tmp/mxapi2.c','')
        expect('mcc -I /usr/include -c /tmp/mxapi2.c -o /tmp/mxapi2.o; echo $?','0\n')
        expect('mcc --link /tmp/mxapi2.o /usr/lib/crt0.o /usr/lib/libc.mxa -o /tmp/mxapi2-test; echo $?','0\n')
        expect('/tmp/mxapi2-test; echo $?','42\n')
        print('Native guest MCC + process and VFS API: PASS')
    finally:
        p.terminate()
        try:p.wait(timeout=3)
        except subprocess.TimeoutExpired:p.kill();p.wait()
if __name__=='__main__':main()
