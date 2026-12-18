#!/usr/bin/env python3
"""MCC account/credential wrappers, model only. Kernel helpers are in API1/2 tests."""
from pathlib import Path as _Path
import sys as _sys
_sys.path.append(str(_Path(__file__).resolve().parent.parent / "tools"))
import tempfile
from pathlib import Path
from mxlibc import ROOT,build,invoke
from mxlibctest import Kernel,ABI
from mccemu import CPU
SRC=r'''
#include <unistd.h>
#include <pwd.h>
#include <grp.h>
#include <sys/stat.h>
#include <errno.h>
#include <string.h>
int main(void){struct stat s;struct passwd*p;struct group*g;
if(getuid()||getgid()||geteuid()||getegid())return 1;
p=getpwnam("guest");if(!p||p->pw_uid!=100||p->pw_gid!=200||strcmp(p->pw_dir,"/home/guest"))return 2;
p=getpwuid(0);if(!p||strcmp(p->pw_name,"root")||getpwuid(999))return 3;
setpwent();p=getpwent();if(!p||p->pw_uid)return 4;p=getpwent();if(!p||p->pw_uid!=100||getpwent())return 5;endpwent();
g=getgrgid(200);if(!g||strcmp(g->gr_name,"users")||strcmp(g->gr_mem[0],"guest")||strcmp(g->gr_mem[1],"other")||g->gr_mem[2])return 6;
if(!getgrnam("root")||getgrnam("missing"))return 7;
if(chown("/data",100,200)||stat("/data",&s)||s.st_uid!=100||s.st_gid!=200)return 8;
if(setgid(200)||setuid(100)||getuid()!=100||getgid()!=200)return 9;
if(setuid(0)!=-1||errno!=EACCES||setgid(0)!=-1||chown("/data",0,0)!=-1)return 10;
return 42;}
'''
class Cred(Kernel):
 def __init__(self,c):
  super().__init__(c);self.uid=0;self.gid=0;self.owner=(0,0)
  self.files['/etc/passwd']=bytearray(b'# accounts\nroot:x:0:0:root:/home:/bin/sh\ninvalid:x:bad:2:x:/x:/bin/sh\nguest:x:100:200:Guest:/home/guest:/bin/sh\n');self.files['/etc/group']=bytearray(b'root:x:0:root\nusers:x:200:guest,other\n');self.ids['/etc/passwd']=80;self.ids['/etc/group']=81
 def call(self,c,n,a,b,d):
  if n==ABI['GETCRED']:return self.gid if a%2 else self.uid
  if n==ABI['SETCRED']:
   old=self.gid if a else self.uid
   if self.uid and old!=b:return -13
   if a:self.gid=b
   else:self.uid=b
   return 0
  if n==ABI['CHOWN']:
   if self.uid:return -13
   if self.cstr(c,a)!='/data':return -1
   self.owner=(b,d);return 0
  if n==ABI['STATX']:
   rc=super().call(c,n,a,b,d)
   if not rc and self.cstr(c,a)=='/data':c.write(b+20,self.owner[0]);c.write(b+24,self.owner[1])
   return rc
  return super().call(c,n,a,b,d)
def main():
 with tempfile.TemporaryDirectory() as t:
  d=Path(t);mcc,crt,lib=build(d);p=d/'t.c';p.write_text(SRC);invoke(mcc,'-c','-I',ROOT/'libc/include',p,'-o',d/'t.o');invoke(mcc,'--link',d/'t.o',crt,lib,'-o',d/'t.elf');c=CPU((d/'t.elf').read_bytes());k=Cred(c);res=c.run(limit=15000000,syscall=k.call);assert res==(42,b''),res;assert not k.fds,k.fds;print('Account and credential API: 10 checks PASS (MCC + syscall model)')
if __name__=='__main__':main()
