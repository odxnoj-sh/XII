#!/usr/bin/env python3
"""Exercise the new ABI in a disposable guest; compile/link using guest MCC.
Requires a successfully rebuilt ISO containing the updated SDK. No disk used.
"""
import os,select,shutil,subprocess,time
from pathlib import Path
ROOT=Path(__file__).resolve().parent.parent
SOURCE=r'''#include <dirent.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
static int rename_types(void){
struct stat a,b;int f;
if(link("/tmp/mxapi/b","/tmp/mxapi/alias")||stat("/tmp/mxapi/b",&a)||
   rename("/tmp/mxapi/alias","/tmp/mxapi/b")||stat("/tmp/mxapi/b",&b)||
   a.st_ino!=b.st_ino||b.st_nlink!=2)return 23;
if(mkdir("/tmp/mxapi/dir-src",0700))return 28;
f=open("/tmp/mxapi/dir-target",O_CREAT|O_WRONLY,0600);
if(f<0||close(f)||stat("/tmp/mxapi/dir-src",&a)||stat("/tmp/mxapi/dir-target",&b))return 29;
if(rename("/tmp/mxapi/dir-src","/tmp/mxapi/dir-target")!=-1||errno!=ENOTDIR||
   stat("/tmp/mxapi/dir-src",&b)||a.st_ino!=b.st_ino)return 30;
f=open("/tmp/mxapi/file-src",O_CREAT|O_WRONLY,0600);
if(f<0||close(f)||mkdir("/tmp/mxapi/file-target",0700))return 31;
if(rename("/tmp/mxapi/file-src","/tmp/mxapi/file-target")!=-1||errno!=EISDIR)return 32;
if(mkdir("/tmp/mxapi/nonempty-src",0700)||mkdir("/tmp/mxapi/nonempty-target",0700))return 33;
f=open("/tmp/mxapi/nonempty-target/child",O_CREAT|O_WRONLY,0600);
if(f<0||close(f)||rename("/tmp/mxapi/nonempty-src","/tmp/mxapi/nonempty-target")!=-1||
   errno!=ENOTEMPTY)return 34;
if(mkdir("/tmp/mxapi/empty-src",0700)||mkdir("/tmp/mxapi/empty-target",0700)||
   stat("/tmp/mxapi/empty-src",&a)||rename("/tmp/mxapi/empty-src","/tmp/mxapi/empty-target")||
   stat("/tmp/mxapi/empty-target",&b)||a.st_ino!=b.st_ino)return 35;
return 0;}
static int rename_cycles(void){
struct stat a,b,c;
if(mkdir("/tmp/mxapi/cycle",0700)||mkdir("/tmp/mxapi/cycle/child",0700)||
   mkdir("/tmp/mxapi/cycle/child/grand",0700)||stat("/tmp/mxapi/cycle",&a)||
   stat("/tmp/mxapi/cycle/child",&b)||stat("/tmp/mxapi/cycle/child/grand",&c))return 36;
if(rename("/tmp/mxapi/cycle","/tmp/mxapi/cycle/child/moved")!=-1||errno!=EINVAL||
   stat("/tmp/mxapi/cycle",&a)||stat("/tmp/mxapi/cycle/child",&b)||
   stat("/tmp/mxapi/cycle/child/grand",&c))return 37;
if(rename("/tmp/mxapi/cycle","/tmp/mxapi/cycle/child/grand/moved")!=-1||errno!=EINVAL)return 38;
if(rename("/tmp/mxapi/cycle/child/..","/tmp/mxapi/root-moved")!=-1||errno!=EINVAL)return 39;
if(rename("/","/tmp/mxapi/root-moved")!=-1||errno!=EINVAL)return 40;
return 0;}
int main(void){
struct stat a,b;char buf[16];
int old=open("/tmp/mxapi/a",O_RDONLY);
int victim=open("/tmp/mxapi/b",O_RDONLY);
if(old<0||victim<0)return 1;
if(fstat(old,&a)||!S_ISREG(a.st_mode))return 2;
if(rename("/tmp/mxapi/a","/tmp/mxapi/b"))return 3;
if(stat("/tmp/mxapi/b",&b)||a.st_ino!=b.st_ino)return 4;
if(fstat(victim,&b)||b.st_nlink!=0)return 5;
if(read(victim,buf,6)!=6||memcmp(buf,"other\n",6))return 6;
if(read(old,buf,6)!=6||memcmp(buf,"hello\n",6))return 7;
if(close(victim)||close(old))return 8;
if(stat("/tmp/mxapi/a",&b)>=0)return 9;
if(rename_types())return 23;
DIR*d=opendir("/tmp/mxapi");if(!d)return 10;
int found=0;struct dirent*e;
while((e=readdir(d)))if(!strcmp(e->d_name,"b"))found++;
if(found!=1)return 11;rewinddir(d);
if(!readdir(d)||closedir(d))return 12;
if(rename("/tmp/mxapi/sub","/tmp/mxapi/sub/child/cycle")==0)return 13;
if(rename_cycles())return 24;
if(rename("/tmp/mxapi/sub","/tmp/mxapi/new"))return 14;
if(stat("/tmp/mxapi/new/child",&b)||!S_ISDIR(b.st_mode))return 15;
if(rename("/tmp/mxapi/b","/dev/b")==0)return 16;
if(access("/tmp/mxapi/b",R_OK)||access("/tmp/mxapi/b",X_OK)==0)return 17;
FILE*f=fopen("/tmp/mxapi/b","r");char*p=0;size_t n=0;
if(!f||getline(&p,&n,f)!=6||strcmp(p,"hello\n"))return 18;
free(p);if(fclose(f))return 19;
if(fstat(-1,&a)>=0)return 20;
char*v[]={"x","-ab","--",0};
if(getopt(3,v,"ab")!=97||getopt(3,v,"ab")!=98)return 21;
if(getopt(3,v,"ab")!=-1)return 22;
return 42;}'''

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
        for cmd in ['mkdir /tmp/mxapi','mkdir /tmp/mxapi/sub','mkdir /tmp/mxapi/sub/child','echo hello > /tmp/mxapi/a','echo other > /tmp/mxapi/b']:
            expect(cmd+'; echo $?','0\n')
        for i,line in enumerate(SOURCE.splitlines()):
            assert "'" not in line and len(line)<120
            expect("echo '"+line+"' "+('>' if i==0 else '>>')+' /tmp/mxapi.c','')
        expect('mcc -I /usr/include -c /tmp/mxapi.c -o /tmp/mxapi.o; echo $?','0\n')
        expect('mcc --link /tmp/mxapi.o /usr/lib/crt0.o /usr/lib/libc.mxa -o /tmp/mxapi-test; echo $?','0\n')
        expect('/tmp/mxapi-test; echo $?','42\n')
        print('Native guest MCC + VFS API: PASS')
    finally:
        p.terminate()
        try:p.wait(timeout=3)
        except subprocess.TimeoutExpired:p.kill();p.wait()
if __name__=='__main__':main()
