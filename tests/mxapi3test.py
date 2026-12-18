#!/usr/bin/env python3
"""Native MCC UTF-8 regression tests; runs i386 machine code in syscall model."""
from pathlib import Path as _Path
import sys as _sys
_sys.path.append(str(_Path(__file__).resolve().parent.parent / "tools"))
from pathlib import Path
import tempfile
from mxlibc import ROOT,build,invoke
from mxapi2test import Model
from mccemu import CPU
SOURCE=r'''
#include <wchar.h>
#include <locale.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
int main(void){
 mbstate_t st={0,0,0};wchar_t c;char buf[16];
 if(MB_CUR_MAX!=1||strcmp(setlocale(LC_CTYPE,0),"C"))return 1;
 if(mbrtowc(&c,"\xc9\x99",2,&st)!=(size_t)-1||errno!=EILSEQ)return 2;
 if(!setlocale(LC_CTYPE,"C.UTF-8")||MB_CUR_MAX!=4)return 3;
 if(mbrtowc(&c,"\xc9",1,&st)!=(size_t)-2||mbsinit(&st))return 4;
 if(mbrtowc(&c,"\x99",1,&st)!=1||c!=0x259||!mbsinit(&st))return 5;
 if(wcrtomb(buf,c,&st)!=2||memcmp(buf,"\xc9\x99",2))return 6;
 if(mbrtowc(&c,"\xf0\x9f",2,&st)!=(size_t)-2)return 7;
 if(mbrtowc(&c,"\x92\xbb",2,&st)!=2||c!=0x1f4bb)return 8;
 if(wcrtomb(buf,c,&st)!=4||memcmp(buf,"\xf0\x9f\x92\xbb",4))return 9;
 if(mbrtowc(&c,"\xc0\x80",2,&st)!=(size_t)-1)return 10;
 if(mbrtowc(&c,"\xed\xa0",2,&st)!=(size_t)-1)return 11;
 if(mbrtowc(&c,"\xf4\x90",2,&st)!=(size_t)-1)return 12;
 if(mbrtowc(&c,"\xe0\x80",2,&st)!=(size_t)-1)return 13;
 if(mbrtowc(&c,"\x80",1,&st)!=(size_t)-1)return 14;
 if(wcrtomb(buf,0xd800,&st)!=(size_t)-1||wcrtomb(buf,0x110000,&st)!=(size_t)-1)return 15;
 if(mbrtowc(&c,"",1,&st)!=0||c||!mbsinit(&st))return 16;
 const char *s="A\xc9\x99\xf0\x9f\x92\xbb";const char *original=s;
 wchar_t w[5];if(mbsrtowcs(0,&s,0,&st)!=3||s!=original)return 17;
 if(mbsrtowcs(w,&s,2,&st)!=2||s!=original+3)return 18;
 if(mbsrtowcs(w+2,&s,3,&st)!=1||s||w[3]||wcslen(w)!=3)return 19;
 const wchar_t *wp=w;if(wcsrtombs(0,&wp,0,&st)!=7||wp!=w)return 20;
 if(wcsrtombs(buf,&wp,4,&st)!=3||wp!=w+2)return 21;
 if(wcsrtombs(buf+3,&wp,10,&st)!=4||wp||strcmp(buf,original))return 22;
 if(mbrlen("\xf0\x9f",2,0)!=(size_t)-2||mbrlen("\x92\xbb",2,0)!=2)return 23;
 if(mbrtowc(&c,"A",0,&st)!=(size_t)-2||!mbsinit(&st))return 24;
 if(mbrtowc(&c,"\xf4\x8f\xbf\xbf",4,&st)!=4||c!=0x10ffff)return 25;
 if(wcrtomb(buf,c,&st)!=4||memcmp(buf,"\xf4\x8f\xbf\xbf",4))return 26;
 if(setlocale(LC_CTYPE,"invalid")||MB_CUR_MAX!=4)return 27;
 if(!setlocale(LC_ALL,"C")||MB_CUR_MAX!=1)return 28;
 return 42;
}
'''
def main():
 with tempfile.TemporaryDirectory() as t:
  d=Path(t);mcc,crt,lib=build(d);p=d/'test.c';p.write_text(SOURCE);o=d/'test.o';e=d/'test.elf';invoke(mcc,'-c','-I',ROOT/'libc/include',p,'-o',o);invoke(mcc,'--link',o,crt,lib,'-o',e);cpu=CPU(e.read_bytes());k=Model(cpu);res=cpu.run(limit=8000000,syscall=k.call);assert res==(42,b''),res;print('UTF-8 conversion: 28 checks PASS (MCC + syscall model)',flush=True)
if __name__=='__main__':main()
