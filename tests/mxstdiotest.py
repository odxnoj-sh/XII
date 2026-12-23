#!/usr/bin/env python3
"""KCC buffered stdio test with real library code and simulated syscalls."""
from pathlib import Path as _Path
import sys as _sys
_sys.path.append(str(_Path(__file__).resolve().parent.parent / "tools"))
import tempfile
from pathlib import Path
from mxlibc import ROOT,build,invoke
from mxfoundationtest import Model
from mxlibctest import ABI
from kccemu import CPU
SRC=r'''
#include <stdio.h>
#include <unistd.h>
#include <string.h>
#include <fcntl.h>
int main(void){
 char b[16],buf[8];FILE *f=fopen("/data","r");
 if(!f||setvbuf(f,buf,_IOFBF,8))return 1;
 if(fgetc(f)!='a'||ftell(f)!=1||ungetc('x',f)!='x'||ftell(f)!=0)return 2;
 if(fgetc(f)!='x'||fseek(f,2,SEEK_CUR)||fgetc(f)!='d'||ftell(f)!=4)return 3;
 if(fflush(f)||lseek(fileno(f),0,SEEK_CUR)!=4||fgetc(f)!='e')return 4;
 if(setvbuf(f,buf,_IOFBF,8)==0||fclose(f))return 5;
 f=fopen("/out","w+");if(!f||setvbuf(f,0,_IOFBF,8))return 6;
 if(fwrite("abc",1,3,f)!=3||lseek(fileno(f),0,SEEK_CUR)!=0||ftell(f)!=3)return 7;
 if(fflush(NULL)||lseek(fileno(f),0,SEEK_CUR)!=3)return 8;
 if(fseek(f,0,SEEK_SET)||fread(b,1,3,f)!=3||memcmp(b,"abc",3))return 9;
 if(!freopen("/other","w",f)||setvbuf(f,0,_IOLBF,8))return 10;
 if(fputs("ab",f)||lseek(fileno(f),0,SEEK_CUR)!=0)return 11;
 if(fputc('\n',f)==EOF||lseek(fileno(f),0,SEEK_CUR)!=3)return 12;
 if(fputs("tail",f)||fclose(f))return 13;
 f=fopen("/out","w");if(!f||fputs("abc",f)||lseek(fileno(f),0,SEEK_CUR)!=0||fclose(f))return 15;
 f=fopen("/exit","w");if(!f||setvbuf(f,0,_IOFBF,8)||fputs("exit",f))return 14;
 return 42;
}
'''
FAIL=r'''
#include <stdio.h>
int main(void){FILE*f=fopen("/out","w");if(!f||setvbuf(f,0,_IOFBF,8))return 1;
 if(fputs("abc",f)||fflush(f)!=EOF||!ferror(f))return 2;
 clearerr(f);if(ferror(f)||fclose(f)!=EOF)return 3;return 42;}
'''
def main():
 with tempfile.TemporaryDirectory() as t:
  d=Path(t);kcc,crt,lib=build(d)
  for name,src in [('buffered',SRC),('write_failure',FAIL)]:
   (d/"t.o").unlink(missing_ok=True);(d/"t.elf").unlink(missing_ok=True)
   (d/'t.c').write_text(src);invoke(kcc,'-c','-I',ROOT/'libc/include',d/'t.c','-o',d/'t.o');invoke(kcc,'--link',d/'t.o',crt,lib,'-o',d/'t.elf')
   c=CPU((d/'t.elf').read_bytes());k=Model(c);k.short=3;k.failwrite=name=='write_failure'
   got=c.run(limit=10000000,syscall=k.call);assert got==(42,b''),(name,got)
   if name=='buffered':
    for p,b in {'/out':b'abc','/other':b'ab\ntail','/exit':b'exit'}.items():assert k.files[p]==b,(p,k.files[p])
   print(name,'PASS')
 print('KCC stdio: buffered read/seek/ungetc, flush, line buffering, freopen, exit flush, errors PASS (syscall model)')
if __name__=='__main__':main()
