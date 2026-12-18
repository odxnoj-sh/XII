#!/usr/bin/env python3
"""MCC ABI73 wrappers and scanner: actual generated i386 instructions, modeled syscalls."""
from pathlib import Path as _Path
import sys as _sys
_sys.path.append(str(_Path(__file__).resolve().parent.parent / "tools"))
import tempfile
from pathlib import Path
from mxlibc import ROOT,build,invoke
from mxlibctest import Kernel,ABI
from mccemu import CPU,sx
WRAPPERS=r'''
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <stdio.h>
#include <errno.h>
#include <string.h>
#include <signal.h>
#include <termios.h>
#include <stdlib.h>
#include <dirent.h>
int main(void){
 struct stat s;char b[16];int fd;
 if(symlink("target","/link")||symlinkat("target",3,"link"))return 1;
 memset(b,42,sizeof(b));if(readlink("/link",b,3)!=3||memcmp(b,"tar",3)||b[3]!=42)return 2;
 if(readlinkat(3,"link",b,6)!=6||memcmp(b,"target",6))return 3;
 if(lstat("/link",&s)||!S_ISLNK(s.st_mode)||s.st_size!=6||s.st_uid!=42)return 4;
 if(fstatat(3,"link",&s,AT_SYMLINK_NOFOLLOW)||!S_ISLNK(s.st_mode))return 5;
 if(openat(3,"link",O_RDONLY|O_NOFOLLOW)!=-1||errno!=ELOOP)return 6;
 if(open("/link",O_RDONLY|O_NOFOLLOW)!=-1||errno!=ELOOP)return 7;
 fd=openat(3,"target",O_RDWR|O_CREAT|O_EXCL|O_CLOEXEC,0600);if(fd!=7)return 8;
 if(openat(3,"target",O_DIRECTORY)!=-1||errno!=ENOTDIR)return 9;
 if(openat(3,"target",O_DIRECTORY|O_CREAT,0600)!=-1||errno!=EINVAL)return 10;
 if(faccessat(3,"target",R_OK,AT_EACCESS))return 11;
 if(fchownat(3,"link",42,43,AT_SYMLINK_NOFOLLOW)||lchown("/link",42,43))return 12;
 if(fchmodat(3,"target",0644,0)||mkdirat(3,"dir",0700))return 13;
 if(linkat(3,"link",4,"hard",AT_SYMLINK_FOLLOW)||renameat(4,"hard",3,"moved"))return 14;
 if(unlinkat(3,"dir",AT_REMOVEDIR)||unlinkat(3,"moved",0))return 15;
 if(remove("/link")||fstatat(3,"link",&s,128)!=-1||errno!=EINVAL)return 16;
 if(SIGWINCH!=28||ICRNL!=2||ONLCR!=2||NOFLSH!=32)return 17;
 DIR*d=fdopendir(3);if(!d)return 18;
 struct dirent*e=readdir(d);if(!e||e->d_type!=DT_LNK||strcmp(e->d_name,"link"))return 19;
 if(closedir(d))return 20;
 return 42;
}
'''
SCAN=r'''
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <errno.h>
#include <limits.h>
int main(void){
 int a,b,n;unsigned u;long long ll;float f;double d;char x[12],y[5];
 if(sscanf(" -42 0x2a 077 +12", "%d %i %o %u%n",&a,&b,&u,&n,&ll)!=4)return 1;
 if(a!=-42||b!=42||u!=63||n!=12)return 2;
 if(sscanf("4294967296 -9223372036854775807","%llu %lld",&ll,&ll)!=2||ll!=-9223372036854775807LL)return 3;
 if(sscanf(" 1.25 -0x1.8p+2","%f %lf",&f,&d)!=2||f!=1.25F||d!=-6.0)return 4;
 if(sscanf("inf NAN(foo)","%lf %lf",&d,&d)!=2||!isnan(d))return 5;
 if(sscanf("ab12XYZ","%[a-z]%2d%3c%n",x,&a,y,&n)!=3)return 6;
 if(strcmp(x,"ab")||a!=12||memcmp(y,"XYZ",3)||n!=7)return 7;
 if(sscanf("foo bar","%*s %3s",x)!=1||strcmp(x,"bar"))return 8;
 if(sscanf("zz!","%[^!]",x)!=1||strcmp(x,"zz"))return 9;
 if(sscanf("","%d",&a)!=EOF||sscanf("x","%d",&a)!=0)return 10;
 if(sscanf("-","%d",&a)!=0||sscanf("0x","%i",&a)!=0)return 11;
 if(sscanf("12%","%2d%%",&a)!=1||a!=12)return 12;
 FILE*s=fmemopen("12:34 z",7,"r");if(!s)return 13;
 if(fscanf(s,"%d",&a)!=1||a!=12||fgetc(s)!=':')return 14;
 if(fscanf(s,"%d %c",&a,y)!=2||a!=34||y[0]!='z'||fgetc(s)!=EOF)return 15;
 if(fclose(s))return 16;
 if(sscanf("0xff","%hhx",y)!=1||(unsigned char)y[0]!=255)return 17;
 if(sscanf("a","%2c",y)!=EOF)return 18;
 return 42;
}
'''
# Fix argument types in test: %n writes int, %u writes unsigned; independent targets.
SCAN=SCAN.replace('unsigned u;long long ll;', 'unsigned u,v;long long ll;unsigned long long ull;').replace('&a,&b,&u,&n,&ll)', '&a,&b,&u,&v,&n)').replace('u!=63||n!=12','u!=63||v!=12||n!=17').replace('&ll,&ll)!=2||ll', '&ull,&ll)!=2||ull!=4294967296ULL||ll')
CALENDAR=r'''#include <time.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
int main(void){
 struct tm t;time_t a=0;char b[100];
 if(!gmtime_r(&a,&t)||t.tm_year!=70||t.tm_mon||t.tm_mday!=1||t.tm_wday!=4||t.tm_yday)return 1;
 if(strcmp(asctime_r(&t,b),"Thu Jan  1 00:00:00 1970\n"))return 2;
 if(strftime(b,sizeof(b),"%F %T %a %j %V %G %z",&t)!=41)return 3;
 if(strcmp(b,"1970-01-01 00:00:00 Thu 001 01 1970 +0000"))return 4;
 a=-1;if(!gmtime_r(&a,&t)||t.tm_year!=69||t.tm_mon!=11||t.tm_mday!=31||t.tm_sec!=59)return 5;
 if(timegm(&t)!=-1||t.tm_wday!=3)return 6;
 a=951782400LL;if(!gmtime_r(&a,&t)||t.tm_year!=100||t.tm_mon!=1||t.tm_mday!=29||t.tm_yday!=59)return 7;
 if(mktime(&t)!=a||t.tm_isdst)return 8;
 t.tm_mday=30;if(timegm(&t)!=a+86400||t.tm_mon!=2||t.tm_mday!=1)return 9;
 a=1609459200LL;if(!gmtime_r(&a,&t)||!strftime(b,sizeof(b),"%G-W%V-%u",&t)||strcmp(b,"2020-W53-5"))return 10;
 a=253402300799LL;if(!gmtime_r(&a,&t)||t.tm_year!=8099||t.tm_sec!=59||timegm(&t)!=a)return 11;
 a++;if(gmtime_r(&a,&t)||errno!=EOVERFLOW)return 12;
 a=0;gmtime_r(&a,&t);if(strftime(b,4,"%Y",&t)||b[0])return 13;
 if(strftime(b,sizeof(b),"%A %B %r %U %W",&t)==0||strcmp(b,"Thursday January 12:00:00 AM 00 00"))return 14;
 return 42;
}
'''
PATHS=r'''#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <errno.h>
#include <string.h>
int main(void){
 char b[192],*p;int fd;char tmp[]="/tmp/aXXXXXX",dir[]="/tmp/bXXXXXX";
 if(!realpath("/a/link/../file",b)||strcmp(b,"/a/file"))return 1;
 p=realpath("link/file",0);if(!p||strcmp(p,"/a/sub/file"))return 2;free(p);
 if(realpath("/a/loop",b)||errno!=ELOOP)return 3;
 if(realpath("/a/file/",b)||errno!=ENOTDIR)return 4;
 if(realpath("/a/missing",b)||errno!=ENOENT)return 5;
 if(fchdir(3)||fchdir(-1)!=-1||errno!=EBADF)return 6;
 p=getcwd(0,0);if(!p||strcmp(p,"/a"))return 7;free(p);
 if(getcwd(b,1)||errno!=ERANGE)return 8;
 fd=mkstemp(tmp);if(fd<0||strlen(tmp)!=12||close(fd))return 9;
 if(!mkdtemp(dir)||strlen(dir)!=12)return 10;
 strcpy(b,"bad");if(mkstemp(b)!=-1||errno!=EINVAL)return 11;
 if(reallocarray(0,4294967295U,2)||errno!=ENOMEM)return 12;
 if(waitpid(-1,0,0)!=-1||errno!=ECHILD)return 13;
 char *av[]={"missing",0};if(setenv("PATH","/no:/deny",1))return 14;
 if(execvp("missing",av)!=-1||errno!=EACCES)return 15;
 if(execvp("/no/missing",av)!=-1||errno!=ENOENT)return 16;
 return 42;
}
'''
class PathModel(Kernel):
 def __init__(self,c):
  super().__init__(c);self.collision=True;self.syms={'/a/link':'sub','/a/loop':'loop'}
  self.dirs={'/','/a','/a/sub'};self.files['/a/file']=bytearray();self.files['/a/sub/file']=bytearray()
 def call(self,c,n,a,b,d):
  if n in (ABI['LSTATX'],ABI['STATX']):
   p=self.cstr(c,a)
   if p in self.syms:typ=8
   elif p in self.dirs:typ=2
   elif p in self.files:typ=1
   else:return -2
   for i,x in enumerate((typ,0o755,len(self.syms.get(p,'')),1,1,0,0)):c.write(b+4*i,x)
   return 0
  if n==ABI['READLINK']:
   v=self.syms[self.cstr(c,a)].encode()[:d];m,i=c.region(b,len(v),4);m[i:i+len(v)]=v;return len(v)
  if n==ABI['GETCWD']:
   if b<3:return -34
   m,i=c.region(a,3,4);m[i:i+3]=b'/a\0';return 0
  if n==ABI['ATOP']:
   op,fd,_,p,_,_,flags=[c.read(a+4*i) for i in range(7)]
   if op==ABI['ACCESSX']:assert sx(fd)==-100 and flags==4;return 0
   assert (op,fd,self.cstr(c,p),flags)==(ABI['CHDIR'],3,'.',0);return 0
  if n==ABI['OPENMODE'] and b&32:
   assert d==0o600
   if self.collision:self.collision=False;return -17
  if n==ABI['MKDIRMODE']:
   assert b==0o700;self.dirs.add(self.cstr(c,a));return 0
  if n==ABI['WAITX']:return -10
  if n==ABI['EXEC']:return -13 if self.cstr(c,a).startswith('/deny/') else -2
  return super().call(c,n,a,b,d)
HEX=r'''#include <stdio.h>
#include <string.h>
#include <stdlib.h>
int main(void){
 char b[80],*p;int n;short h;
 if(snprintf(b,sizeof(b),"%a",1.5)!=8||strcmp(b,"0x1.8p+0"))return 1;
 if(snprintf(b,sizeof(b),"%.0a",1.5)!=6||strcmp(b,"0x2p+0"))return 2;
 if(snprintf(b,sizeof(b),"%#.0A",-0.0)!=8||strcmp(b,"-0X0.P+0"))return 3;
 if(snprintf(b,sizeof(b),"%+012.1a",1.5)!=12||strcmp(b,"+0x0001.8p+0"))return 4;
 if(snprintf(b,sizeof(b),"%.2a",0x1.128p+0)!=9||strcmp(b,"0x1.12p+0"))return 5;
 if(snprintf(b,sizeof(b),"%.2a",0x1.138p+0)!=9||strcmp(b,"0x1.14p+0"))return 6;
 if(snprintf(b,sizeof(b),"%a",0x1p-1074)!=23||strcmp(b,"0x0.0000000000001p-1022"))return 7;
 if(snprintf(b,3,"abcd%n%hn",&n,&h)!=4||n!=4||h!=4||strcmp(b,"ab"))return 8;
 if(asprintf(&p,"%s:%d","mx",73)!=5||strcmp(p,"mx:73"))return 9;free(p);
 return 42;
}
'''
class Model(Kernel):
 def __init__(self,c):super().__init__(c);self.calls=[]
 def call(self,c,n,a,b,d):
  if n==ABI['ATOP']:
   op,fd,fd2,p,q,k,flags=[c.read(a+4*i) for i in range(7)]
   path=self.cstr(c,p);fd=sx(fd);fd2=sx(fd2);self.calls.append((op,fd,fd2,path,flags))
   if op==ABI['OPENMODE']:
    if flags&1:return -40
    if flags&8:return -20
    assert (fd,path,q,k)==(3,'target',2|4|32|128,0o600);return 7
   if op in (ABI['SYMLINK'],ABI['LINK'],ABI['RENAME']):
    assert self.cstr(c,q)=={ABI['SYMLINK']:'target',ABI['LINK']:'hard',ABI['RENAME']:'moved'}[op];return 0
   if op==ABI['READLINK']:return self.call(c,op,p,q,k)
   if op==ABI['STATX']:return self.call(c,ABI['LSTATX'],p,q,k)
   if op==ABI['ACCESSX']:assert flags==4 and q==4;return 0
   if op==ABI['CHOWN']:assert (q,k,flags)==(42,43,1);return 0
   if op==ABI['CHMOD']:assert q==0o644;return 0
   if op==ABI['MKDIRMODE']:assert q==0o700;return 0
   if op in (ABI['UNLINK'],ABI['RMDIR']):return 0
   raise AssertionError((op,fd,fd2,path,q,k,flags))
  if n==ABI['SYMLINK']:assert self.cstr(c,a)=='/link' and self.cstr(c,b)=='target';return 0
  if n==ABI['READLINK']:
   data=b'target'[:d];mem,i=c.region(b,len(data),4);mem[i:i+len(data)]=data;return len(data)
  if n==ABI['LSTATX']:
   for i,x in enumerate((8,0o777,6,1,21,42,43)):c.write(b+4*i,x)
   return 0
  if n==ABI['UNLINK']:assert self.cstr(c,a)=='/link';return 0
  if n==ABI['FSTATX'] and a==3:
   for i,x in enumerate((2,0o755,0,1,1,0,0)):c.write(b+4*i,x)
   return 0
  if n==ABI['READDIRX']:
   assert a==3;c.write(b,21);c.write(b+4,8);mem,i=c.region(b+8,32,4);mem[i:i+32]=b'link'+bytes(28);return 1
  if n==ABI['CLOSE'] and a==3:return 0
  return super().call(c,n,a,b,d)
def main():
 with tempfile.TemporaryDirectory() as t:
  p=Path(t);mcc,crt,lib=build(p)
  for name,src,model in [('wrappers',WRAPPERS,Model),('scan',SCAN,Kernel),('calendar',CALENDAR,Kernel),('paths',PATHS,PathModel),('hex',HEX,Kernel)]:
   s=p/('test-'+name+'.c');o=p/('test-'+name+'.o');e=p/('test-'+name+'.elf');s.write_text(src)
   invoke(mcc,'-c','-I',ROOT/'libc/include',s,'-o',o);invoke(mcc,'--link',o,crt,lib,'-o',e)
   cpu=CPU(e.read_bytes());k=model(cpu);got=cpu.run(limit=20000000,syscall=k.call);assert got==(42,b''),(name,got)
   print(name,'PASS')
 print('MCC ABI73 wrappers, C-locale scanf, UTC calendar and path APIs PASS (syscall model)')
if __name__=='__main__':main()
