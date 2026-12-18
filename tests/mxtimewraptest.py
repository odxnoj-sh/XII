#!/usr/bin/env python3
"""MCC machine-code timestamp wrappers with the explicitly simulated filesystem."""
from pathlib import Path as _Path
import sys as _sys
_sys.path.append(str(_Path(__file__).resolve().parent.parent / "tools"))
from pathlib import Path
import tempfile
from mxlibc import ROOT,build,invoke
from mxbase_alltest import Fs
from mccemu import CPU
from mxtimeguesttest import SOURCE as GUEST_SOURCE
from mxnamespaceguesttest import SOURCE as NS_SOURCE
SOURCE=r'''#include <sys/stat.h>
#include <sys/time.h>
#include <utime.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
int main(void){
 struct stat s;struct timespec t[2];struct timeval v[2];struct utimbuf u;
 int fd=open("/a",O_RDWR);if(fd<0||sizeof(struct timespec)!=12)return 1;
 t[0].tv_sec=-1LL;t[0].tv_nsec=123;
 t[1].tv_sec=4294967301LL;t[1].tv_nsec=456;
 if(futimens(fd,t)||fstat(fd,&s))return 2;
 if(s.st_atime!=-1LL||s.st_atim.tv_nsec!=123)return 3;
 if(s.st_mtime!=4294967301LL||s.st_mtim.tv_nsec!=456)return 4;
 if(stat("/a",&s)||s.st_mtime!=4294967301LL)return 5;
 if(fstatat(AT_FDCWD,"/a",&s,0)||s.st_atime!=-1LL)return 6;
 if(lstat("/a",&s)||s.st_mtim.tv_nsec!=456)return 7;
 t[0].tv_nsec=UTIME_OMIT;t[1].tv_nsec=UTIME_NOW;
 if(utimensat(AT_FDCWD,"/a",t,0)||stat("/a",&s))return 8;
 if(s.st_atime!=-1LL||s.st_mtime!=1709210096LL)return 9;
 t[1].tv_nsec=1000000000;if(futimens(fd,t)!=-1||errno!=EINVAL)return 10;
 u.actime=12;u.modtime=34;if(utime("/a",&u)||stat("/a",&s))return 11;
 if(s.st_atime!=12||s.st_mtime!=34)return 12;
 v[0].tv_sec=56;v[0].tv_usec=12;v[1].tv_sec=78;v[1].tv_usec=999999;
 if(utimes("/a",v)||stat("/a",&s)||s.st_mtim.tv_nsec!=999999000)return 13;
 v[1].tv_usec=1000000;if(futimes(fd,v)!=-1||errno!=EINVAL)return 14;
 v[1].tv_usec=42;if(futimes(fd,v)||fstat(fd,&s)||s.st_mtim.tv_nsec!=42000)return 15;
 if(futimens(fd,0)||fstat(fd,&s)||s.st_atime!=1709210096LL)return 16;
 if(utimensat(AT_FDCWD,"/a",t,128)!=-1||errno!=EINVAL)return 17;
 if(close(fd))return 18;return 42;
}'''
def main():
 with tempfile.TemporaryDirectory() as t:
  d=Path(t);mcc,crt,lib=build(d)
  for name,src in [('wrapper',SOURCE),('native',GUEST_SOURCE),('namespace',NS_SOURCE)]:
   p=d/(name+'.c');p.write_text(src);obj=d/(name+'.o');exe=d/(name+'.elf')
   invoke(mcc,'-c','-I',ROOT/'libc/include',p,'-o',obj)
   invoke(mcc,'--link',obj,crt,lib,'-o',exe)
   if name=='wrapper':
    c=CPU(exe.read_bytes());k=Fs(c);k.addfile('/a',b'abc')
    result=c.run(limit=10000000,syscall=k.call);assert result==(42,b''),result
  print('MCC timestamp wrappers: 64-bit seconds, ns, NOW/OMIT, timeval conversion and error checks PASS (syscall model)')
  print('Native timestamp and namespace guest test programs MCC compile/link PASS; guests NOT RUN')
if __name__=='__main__':main()
