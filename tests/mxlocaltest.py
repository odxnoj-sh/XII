#!/usr/bin/env python3
"""MCC local log sink and descriptor ownership wrapper (modeled syscalls)."""
from pathlib import Path as _Path
import sys as _sys
_sys.path.append(str(_Path(__file__).resolve().parent.parent / "tools"))
import tempfile
from pathlib import Path
from mxlibc import ROOT,build,invoke
from mxbase_alltest import Fs
from mccemu import CPU
SOURCE=r'''#include <syslog.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
int main(void){
 struct stat st;
 int f=open("/tmp/own",O_CREAT|O_RDWR,0600);if(f<0)return 1;
 if(chmod("/tmp/own",S_IFREG|0640)||fstat(f,&st)||(st.st_mode&0777)!=0640)return 5;
 if(fchmod(f,S_IFREG|0601)||fstat(f,&st)||(st.st_mode&0777)!=0601)return 6;
 if(fchmodat(AT_FDCWD,"/tmp/own",S_IFREG|0751,0)||fstat(f,&st)||(st.st_mode&0777)!=0751)return 7;
 if(chmod("/tmp/own",S_IFREG|S_ISUID|0600)!=-1||errno!=EINVAL)return 8;
 if(fchmod(f,S_IFREG|S_ISVTX|0600)!=-1||errno!=EINVAL)return 9;
 if(fstat(f,&st)||(st.st_mode&0777)!=0751)return 10;
 if(fchown(f,17,23)||fchown(f,(uid_t)-1,24)||close(f))return 2;
 errno=0;if(fchown(f,1,1)!=-1||errno!=EBADF)return 3;
 openlog("mx",LOG_PERROR,LOG_LOCAL0);
 syslog(LOG_NOTICE,"hello %d",42);
 int old=setlogmask(1<<LOG_ERR);if(old!=255)return 4;
 syslog(LOG_NOTICE,"filtered");syslog(LOG_ERR,"bad\n");
 closelog();return 42;}
'''
def main():
 with tempfile.TemporaryDirectory() as tmp:
  p=Path(tmp);mcc,crt,lib=build(p);(p/'t.c').write_text(SOURCE)
  invoke(mcc,'-c','-I',ROOT/'libc/include',p/'t.c','-o',p/'t.o');invoke(mcc,'--link',p/'t.o',crt,lib,'-o',p/'t.elf')
  c=CPU((p/'t.elf').read_bytes());k=Fs(c);k.adddir('/var');k.adddir('/var/log');k.short=3
  got=c.run(limit=15000000,syscall=k.call)
  expected=b'<133>notice mx: hello 42\n<131>err mx: bad\n'
  assert got==(42,expected),got
  assert k.owners['/tmp/own']==(17,24),k.owners
  assert k.modes['/tmp/own']==0o751,k.modes
  assert bytes(k.files['/var/log/messages'])==expected,k.files
  assert not k.fds,k.fds
 print('MCC mode normalization, descriptor ownership, local syslog facility/tag/mask/short writes PASS')
if __name__=='__main__':main()
