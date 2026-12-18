#!/usr/bin/env python3
"""MCC memory stream tests; actual library code, modeled heap syscalls."""
from pathlib import Path as _Path
import sys as _sys
_sys.path.append(str(_Path(__file__).resolve().parent.parent / "tools"))
import tempfile
from pathlib import Path
from mxlibc import ROOT,build,invoke
from mxlibctest import Kernel
from mccemu import CPU
SRC=r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
int main(void){
 char data[8]={'a',0,'b','c',0,0,0,0},b[8];FILE*f=fmemopen(data,4,"r");
 if(!f||fread(b,1,4,f)!=4||memcmp(b,data,4)||ftell(f)!=4||fgetc(f)!=EOF||!feof(f))return 1;
 if(fseek(f,-2,SEEK_END)||feof(f)||fgetc(f)!='b'||ungetc('x',f)!='x'||ftell(f)!=2||fgetc(f)!='x'||fgetc(f)!='c')return 2;
 if(fileno(f)!=-1||errno!=EBADF||fclose(f))return 3;
 f=fmemopen(data,sizeof(data),"w+");if(!f||fputs("ab",f)||strcmp(data,"ab")||fseek(f,4,SEEK_SET)||fputc('z',f)==EOF)return 4;
 if(memcmp(data,"ab\0\0z\0",6)||fseek(f,0,SEEK_SET)||fread(b,1,5,f)!=5||memcmp(data,b,5)||fclose(f))return 5;
 f=fmemopen(data,8,"a+");if(!f||ftell(f)!=2||fseek(f,0,SEEK_SET)||fputc('q',f)==EOF||strcmp(data,"abq"))return 6;
 if(fwrite("123456",1,6,f)!=5||!ferror(f)||errno!=ENOSPC||fclose(f))return 7;
 char *out=0;size_t n=99;f=open_memstream(&out,&n);if(!f||fflush(f)||!out||n||*out)return 8;
 if(fprintf(f,"%s:%d","minixel",42)!=10||fflush(NULL)||n!=10||strcmp(out,"minixel:42"))return 9;
 if(fseek(f,200,SEEK_SET)||fputc('x',f)==EOF||fflush(f)||n!=201||out[200]!='x'||out[201])return 10;
 for(int i=10;i<200;i++)if(out[i])return 11;
 if(fseek(f,0,SEEK_END)||fputs("ok",f)||fclose(f)||n!=203||strcmp(out+200,"xok"))return 12;
 free(out);f=fmemopen(NULL,32,"w+");if(!f||fputs("owned",f)||fseek(f,0,SEEK_SET)||fgets(b,8,f)!=b||strcmp(b,"owned")||fclose(f))return 13;
 return 42;
}
'''
def main():
 with tempfile.TemporaryDirectory() as tmp:
  p=Path(tmp);mcc,crt,lib=build(p);(p/'t.c').write_text(SRC);invoke(mcc,'-c','-I',ROOT/'libc/include',p/'t.c','-o',p/'t.o');invoke(mcc,'--link',p/'t.o',crt,lib,'-o',p/'t.elf');c=CPU((p/'t.elf').read_bytes());k=Kernel(c);got=c.run(limit=10000000,syscall=k.call);assert got==(42,b''),got
 print('MCC fmemopen/open_memstream: 13 behavior checks PASS')
if __name__=='__main__':main()
