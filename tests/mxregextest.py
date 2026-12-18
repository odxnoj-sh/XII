#!/usr/bin/env python3
"""MCC-built regex machine code with a syscall model; no host regex linked."""
from pathlib import Path as _Path
import sys as _sys
_sys.path.append(str(_Path(__file__).resolve().parent.parent / "tools"))
import tempfile
from pathlib import Path
from mxlibc import ROOT,build,invoke
from mxlibctest import Kernel
from mccemu import CPU
CASES={
'extended':r'''#include <regex.h>
int main(void){regex_t r;regmatch_t m[4];if(regcomp(&r,"(ab|a)+c",REG_EXTENDED))return 1;if(regexec(&r,"xababcy",4,m,0)||m[0].rm_so!=1||m[0].rm_eo!=6||m[1].rm_so!=3||m[1].rm_eo!=5||m[2].rm_so!=-1)return 2;regfree(&r);if(regcomp(&r,"a|ab",REG_EXTENDED)||regexec(&r,"ab",1,m,0)||m[0].rm_eo!=2)return 3;regfree(&r);if(regcomp(&r,"^a{2,4}b?$",REG_EXTENDED)||regexec(&r,"aaaab",1,m,0)||regexec(&r,"aaaaa",1,m,0)!=REG_NOMATCH)return 4;regfree(&r);return 42;}''',
'basic':r'''#include <regex.h>
int main(void){regex_t r;regmatch_t m[2];if(regcomp(&r,"^\\(ab\\)\\1$",0)||regexec(&r,"abab",2,m,0)||m[1].rm_so!=0||m[1].rm_eo!=2||regexec(&r,"abac",0,0,0)!=REG_NOMATCH)return 1;regfree(&r);if(regcomp(&r,"a\\{2,3\\}",0)||regexec(&r,"zaaa",1,m,0)||m[0].rm_so!=1||m[0].rm_eo!=4)return 2;regfree(&r);if(regcomp(&r,"a+b",0)||regexec(&r,"a+b",0,0,0))return 3;regfree(&r);return 42;}''',
'classes':r'''#include <regex.h>
int main(void){regex_t r;regmatch_t m[1];if(regcomp(&r,"^[[:alpha:]][0-9]+$",REG_EXTENDED|REG_NEWLINE)||regexec(&r,"zz\na123\nxx",1,m,0)||m[0].rm_so!=3||m[0].rm_eo!=7)return 1;regfree(&r);if(regcomp(&r,"[^A-Z]+",REG_EXTENDED|REG_ICASE|REG_NEWLINE)||regexec(&r,"a\n12Z",1,m,0)||m[0].rm_so!=2||m[0].rm_eo!=4)return 2;regfree(&r);if(regcomp(&r,"^x$",REG_EXTENDED)||regexec(&r,"x",1,m,REG_NOTBOL)!=REG_NOMATCH||regexec(&r,"x",1,m,REG_NOTEOL)!=REG_NOMATCH)return 3;regfree(&r);return 42;}''',
'errors':r'''#include <regex.h>
#include <string.h>
int main(void){regex_t r;char b[8];regmatch_t m[1];if(regcomp(&r,"[a",REG_EXTENDED)!=REG_EBRACK)return 1;if(regcomp(&r,"[z-a]",REG_EXTENDED)!=REG_ERANGE)return 2;if(regcomp(&r,"(a",REG_EXTENDED)!=REG_EPAREN)return 3;if(regcomp(&r,"a{3,2}",REG_EXTENDED)!=REG_BADBR)return 4;if(regcomp(&r,"*a",REG_EXTENDED)!=REG_BADRPT)return 5;if(regcomp(&r,"a\\",REG_EXTENDED)!=REG_EESCAPE)return 6;if(regerror(REG_EBRACK,&r,b,sizeof(b))<=sizeof(b)||b[7]!=0)return 7;if(regcomp(&r,"a*",REG_EXTENDED)||regexec(&r,"x",1,m,0)||m[0].rm_so||m[0].rm_eo)return 8;regfree(&r);return 42;}'''}
CASES['long_boolean']=r'''#include <regex.h>
#include <stdlib.h>
#include <string.h>
int main(void){regex_t r;char *s=malloc(1026);if(!s)return 1;memset(s,'a',1024);s[1024]='b';s[1025]=0;
 if(regcomp(&r,"^a*b$",REG_EXTENDED|REG_NOSUB)||regexec(&r,s,0,0,0))return 2;regfree(&r);
 if(regcomp(&r,"^(a|aa)*c$",REG_EXTENDED|REG_NOSUB)||regexec(&r,s,0,0,0)!=REG_NOMATCH)return 3;regfree(&r);
 if(regcomp(&r,"(a?)*b",REG_EXTENDED|REG_NOSUB)||regexec(&r,s,0,0,0))return 4;regfree(&r);
 if(regcomp(&r,"a+",REG_EXTENDED|REG_NOSUB|REG_WORD)||regexec(&r,s,0,0,0)!=REG_NOMATCH)return 5;regfree(&r);
 if(regcomp(&r,"a+",REG_EXTENDED|REG_NOSUB|REG_WORD)||regexec(&r," aa ",0,0,0))return 6;regfree(&r);free(s);return 42;}'''
def main():
 with tempfile.TemporaryDirectory() as tmp:
  d=Path(tmp);mcc,crt,lib=build(d)
  for name,src in CASES.items():
   p=d/(name+'.c');p.write_text(src);o=d/(name+'.o');e=d/(name+'.elf');invoke(mcc,'-c','-I',ROOT/'libc/include',p,'-o',o);invoke(mcc,'--link',o,crt,lib,'-o',e);cpu=CPU(e.read_bytes());model=Kernel(cpu);res=cpu.run(limit=15000000,syscall=model.call);assert res==(42,b''),(name,res);print(name,'PASS (MCC + syscall model)',flush=True)
if __name__=='__main__':main()
