#!/usr/bin/env python3
"""Host execution of actual VFS/PTY helpers and KCC SDK (not guest boot)."""
from pathlib import Path as _Path
import sys as _sys
_sys.path.append(str(_Path(__file__).resolve().parent.parent / "tools"))
import tempfile, subprocess
from pathlib import Path
from mxlibc import ROOT,build,invoke
from mxlibctest import Kernel,ABI,sx
from kccemu import CPU
HEADER=r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#define memset k_memset
#define memcpy k_memcpy
#define memcmp k_memcmp
#include "kernel/k.h"
#undef memset
#undef memcpy
#undef memcmp
void *k_memset(void*d,int c,unsigned long n){return memset(d,c,n);}
void *k_memcpy(void*d,const void*s,unsigned long n){return memcpy(d,s,n);}
#define memset k_memset
#define memcpy k_memcpy
struct proc procs[NP],*cur=procs;uint ticks;
static int live,allow=-1;
uint *page(void){if(allow==0)return 0;if(allow>0)allow--;void*p=calloc(1,8192);assert(p);live++;return p;}
void release(void*p){assert(p&&live>0);free(p);live--;}
int eq(const char*a,const char*b){return !strcmp(a,b);}
int len(const char*s){return strlen(s);}
void copy(char*d,const char*s,int n){snprintf(d,n,"%s",s);}
void num(struct buf*b,uint v){b->n+=snprintf(b->p+b->n,b->cap-b->n,"%u",v);}
void word(struct buf*b,const char*s){b->n+=snprintf(b->p+b->n,b->cap-b->n,"%s",s);}
void wakeio(void){}
static int sig_sid,sig_group,sig_no;
void ttysignal_session(int sid,int group,int sig){sig_sid=sid;sig_group=group;sig_no=sig;}
int retry(void){return -99;}
int displayopen(void){abort();}void displayclose(void){abort();}void kbdraw(int on){(void)on;}
int ethernet=0;
void sockclose(int a){abort();}
int sockevents(int a,int b){abort();}
int sockdata(int a,int b,char*c,uint d,int e){abort();}
int netopen(int a){(void)a;abort();}void netclose(int a){(void)a;abort();}
int info(int a,int b,char*c,int d){(void)a;(void)b;(void)c;(void)d;abort();}
static int fds[2];static char name[32];static struct mxwinsize ws;static struct mxtermios ta;
int hasaudio,hasmic;int audioopen(void){return -1;}void audioclose(void){}int micopen(void){return -1;}void micclose(void){}
int valid(unsigned long a,unsigned long n,int wr){(void)wr;return (a==(uint)(uintptr_t)fds&&n<=sizeof(fds))||(a==(uint)(uintptr_t)name&&n<=sizeof(name))||(a==(uint)(uintptr_t)&ws&&n<=sizeof(ws))||(a==(uint)(uintptr_t)&ta&&n<=sizeof(ta));}
'''
HARNESS=r'''
int main(void){
 cur->uid=cur->gid=0;nodes[1]=(struct inode){.type=DIR,.mode=0755,.links=1};cur->cwd=1;
 int dev=create(1,"dev",DIR,0555,0,0);ptsdir=create(dev,"pts",DIR,0555,0,0);
 for(int j=0;j<NF;j++)cur->fd[j]=-1;
 uint a=(uint)(uintptr_t)fds,b=(uint)(uintptr_t)name;
 int i=create(1,"file",REG,0644,0,0);struct inode*n=nodes+i;
 static uchar rom[8192];memset(rom,0x55,sizeof rom);n->rom=rom;n->romsize=n->size=sizeof rom;
 uchar *p=(void*)page();memset(p,0x66,PAGE);assert(!putpage(n,0,p));
 p=(void*)page();memset(p,0x77,PAGE);assert(!putpage(n,DIRECT,p));n->size=(DIRECT+1)*PAGE;
 assert(live==3);assert(!resizefile(n,100)&&n->romsize==100&&live==1&&n->size==100);
 assert(!resizefile(n,(DIRECT+1)*PAGE)&&live==1);char out[PAGE];assert(contents(i,0,out,PAGE)==PAGE);
 for(int j=0;j<PAGE;j++)assert((uchar)out[j]==(j<100?0x66:0));
 assert(contents(i,PAGE,out,PAGE)==PAGE);for(int j=0;j<PAGE;j++)assert(!out[j]);
 assert(resizefile(n,PAGES*PAGE+1)==-22);assert(!resizefile(n,0)&&!n->rom&&!live);
 n->rom=rom;n->romsize=n->size=sizeof rom;assert(!resizefile(n,9)&&!resizefile(n,PAGE+10));
 assert(contents(i,0,out,PAGE)==PAGE);for(int j=0;j<PAGE;j++)assert((uchar)out[j]==(j<9?0x55:0));
 detach(entry(1,"file"));assert(!live);
 puts("VFS truncate: direct/indirect release, ROM tail, sparse expansion PASS");
 int tmp=create(1,"tmp",DIR,01777,0,0);int item=create(tmp,"owned",REG,0600,0,0);
 nodes[tmp].uid=100;nodes[item].uid=200;cur->uid=300;
 assert(!mayremove(tmp,item));cur->uid=100;assert(mayremove(tmp,item));
 cur->uid=200;assert(mayremove(tmp,item));cur->uid=0;assert(mayremove(tmp,item));
 detach(entry(tmp,"owned"));detach(entry(1,"tmp"));
 puts("Sticky directory ownership checks PASS");
 char in[PAGE];for(int j=0;j<PAGE;j++)in[j]=(char)(j%251);
 assert(ptyopen(a,a,11)==-22);assert(ptyopen(a,b,10)==-22);assert(!live);
 allow=1;assert(ptyopen(a,b,sizeof(name))==-12&&!live);allow=-1;
 for(int k=0;k<1000;k++){
  assert(!ptyopen(a,b,sizeof(name))&&!strcmp(name,"/dev/pts/0")&&live==2);
  int mf=fds[0],sf=fds[1];struct file*m=files+cur->fd[mf],*s=files+cur->fd[sf];int inode=m->node;
  assert(m->slot==1&&s->slot==0&&m->node==s->node&&lookup(name)==inode);
  assert(!ttynameop(sf,b,sizeof(name))&&ttynameop(mf,b,sizeof(name))==-25);
  assert(ptyevents(m,MPOLLIN|MPOLLOUT)==MPOLLOUT);
  assert(ptytransfer(m,1,in,PAGE)==PAGE&&!ptyevents(m,MPOLLOUT));
  m->flags|=NONBLOCK;assert(ptytransfer(m,1,in,1)==-11);
  assert(ptyevents(s,MPOLLIN|MPOLLOUT)==(MPOLLIN|MPOLLOUT));
  assert(ptytransfer(s,0,out,17)==17&&!memcmp(in,out,17));
  assert(ptytransfer(m,1,in,17)==17);
  assert(ptytransfer(s,0,out,PAGE)==PAGE&&!memcmp(in+17,out,PAGE-17)&&!memcmp(in,out+PAGE-17,17));
  assert(ptytransfer(s,1,"hi",2)==2&&ptytransfer(m,0,out,2)==2&&!memcmp(out,"hi",2));
  s->flags|=NONBLOCK;assert(ptytransfer(s,0,out,1)==-11);
  assert(ptytransfer(m,1,"bye",3)==3);shut(cur,mf);assert(lookup("/dev/pts/0")<0);
  assert(ptyevents(s,MPOLLIN|MPOLLOUT)==(MPOLLIN|MPOLLHUP));
  assert(ptytransfer(s,0,out,3)==3&&!memcmp(out,"bye",3));assert(ptytransfer(s,0,out,1)==0&&ptytransfer(s,1,out,1)==-5);
  shut(cur,sf);assert(!live&&!nodes[inode].type&&!ptys[0].node);
 }
 /* A fresh session explicitly acquires the slave. */
 assert(!ptyopen(a,b,sizeof(name)));int cm=fds[0],cs=fds[1];
 struct file *mf=files+cur->fd[cm],*sf=files+cur->fd[cs];struct pty *pt=ptys+nodes[mf->node].aux;
 cur->pid=cur->sid=cur->pgid=20;cur->state=RUN;procs[0]=*cur;
 assert(ptyctl(PTYWIN,cm,0,2)==-13);assert(!ptyctl(PTYWIN,cs,0,2));
 assert(ptyctl(TTYGETPGRP,cs,0,0)==20);assert(!ptyctl(TTYSETPGRP,cs,20,0));
 pt->term.lflag=TCANON|TECHO|TSIG;mf->flags|=NONBLOCK;sf->flags|=NONBLOCK;
 assert(ptytransfer(mf,1,"ab\bcd",5)==5);assert(!(ptyevents(sf,MPOLLIN)&MPOLLIN));assert(ptytransfer(sf,0,out,10)==-11);
 assert(ptytransfer(mf,1,"\nsecond\n",8)==1);assert(ptyevents(sf,MPOLLIN)&MPOLLIN);assert(!(ptyevents(mf,MPOLLOUT)&MPOLLOUT));
 assert(ptytransfer(sf,0,out,2)==2&&!memcmp(out,"ac",2));assert(ptytransfer(sf,0,out,10)==2&&!memcmp(out,"d\n",2));
 assert(ptytransfer(mf,0,out,10)==8&&!memcmp(out,"ab\b \bcd\n",8));
 assert(ptytransfer(mf,1,"\004",1)==1);assert(ptyevents(sf,MPOLLIN)&MPOLLIN);assert(ptytransfer(sf,0,out,1)==0);assert(ptytransfer(sf,0,out,1)==-11);
 assert(ptytransfer(mf,1,"xy\025z\004",5)==5);assert(ptytransfer(sf,0,out,10)==1&&out[0]=='z');
 assert(ptytransfer(mf,1,"xx\003",3)==3&&sig_sid==20&&sig_group==20&&sig_no==2);assert(ptytransfer(sf,0,out,10)==-11);
 cur->pgid=21;assert(ptytransfer(sf,0,out,1)==-4&&sig_group==21&&sig_no==21);cur->sigmask=1u<<20;assert(ptytransfer(sf,0,out,1)==-5);cur->sigmask=0;cur->pgid=20;
 shut(cur,cm);assert(sig_no==18&&sig_sid==20&&sig_group==20&&!pt->sid);shut(cur,cs);assert(!live);
 puts("PTY canonical: edit, partial read, EOF, echo, foreground, hangup PASS");
 assert(!ptyopen(a,b,sizeof(name)));cm=fds[0];cs=fds[1];mf=files+cur->fd[cm];sf=files+cur->fd[cs];pt=ptys+nodes[mf->node].aux;
 cur->pid=cur->sid=cur->pgid=20;assert(!ptyctl(PTYWIN,cs,0,2));
 uint taddr=(uint)(uintptr_t)&ta,waddr=(uint)(uintptr_t)&ws;
 assert(!ptyctl(TTYGET,cm,taddr,0));ta.iflag=MX_ICRNL;ta.oflag=MX_OPOST|MX_ONLCR;ta.lflag=TCANON|MX_ECHONL;
 assert(!ptyctl(TTYSET,cm,taddr,0));mf->flags|=NONBLOCK;sf->flags|=NONBLOCK;
 assert(ptytransfer(mf,1,"a\r",2)==2);assert(ptytransfer(sf,0,out,10)==2&&!memcmp(out,"a\n",2));assert(ptytransfer(mf,0,out,10)==2&&!memcmp(out,"\r\n",2));
 assert(ptytransfer(sf,1,"x\n",2)==2);assert(ptyctl(TTYSET,cs,taddr,1)==-99);assert(ptytransfer(mf,0,out,10)==3&&!memcmp(out,"x\r\n",3));assert(!ptyctl(TTYSET,cs,taddr,1));
 ta.iflag=MX_IGNCR;ta.lflag=TCANON;assert(!ptyctl(TTYSET,cs,taddr,0));assert(ptytransfer(mf,1,"a\rb\n",4)==4);assert(ptytransfer(sf,0,out,10)==3&&!memcmp(out,"ab\n",3));
 ta.iflag=MX_INLCR;ta.lflag=0;assert(!ptyctl(TTYSET,cs,taddr,0));assert(ptytransfer(mf,1,"\n",1)==1&&ptytransfer(sf,0,out,10)==1&&out[0]=='\r');
 ta.iflag=ta.oflag=0;ta.lflag=TSIG|MX_NOFLSH;assert(!ptyctl(TTYSET,cs,taddr,0));assert(ptytransfer(mf,1,"a\003b",3)==3&&sig_no==2);assert(ptytransfer(sf,0,out,10)==2&&!memcmp(out,"ab",2));
 ta.lflag=0;ta.cc[5]=0;ta.cc[6]=0;assert(!ptyctl(TTYSET,cs,taddr,0));sf->flags&=~NONBLOCK;assert(ptytransfer(sf,0,out,10)==0);
 ta.cc[5]=3;assert(!ptyctl(TTYSET,cs,taddr,0));assert(ptytransfer(mf,1,"ab",2)==2);assert(!(ptyevents(sf,MPOLLIN)&MPOLLIN));assert(ptytransfer(sf,0,out,10)==-99);assert(ptytransfer(mf,1,"c",1)==1);assert(ptytransfer(sf,0,out,10)==3&&!memcmp(out,"abc",3));
 ta.cc[5]=0;ta.cc[6]=2;assert(!ptyctl(TTYSET,cs,taddr,0));ticks=100;assert(ptytransfer(sf,0,out,10)==-99&&cur->tty_read_until==120&&cur->wakeio==5);ticks=119;assert(ptytransfer(sf,0,out,10)==-99);ticks=120;assert(ptytransfer(sf,0,out,10)==0&&!cur->tty_read_active);
 ta.cc[5]=4;assert(!ptyctl(TTYSET,cs,taddr,0));assert(ptytransfer(sf,0,out,10)==-99&&!cur->tty_read_active);assert(ptytransfer(mf,1,"a",1)==1);ticks=200;assert(ptytransfer(sf,0,out,10)==-99&&cur->tty_read_until==220);ticks=210;assert(ptytransfer(mf,1,"b",1)==1);assert(ptytransfer(sf,0,out,10)==-99&&cur->tty_read_until==230);ticks=230;assert(ptytransfer(sf,0,out,10)==2&&!memcmp(out,"ab",2));
 sf->flags|=NONBLOCK;assert(ptytransfer(sf,0,out,10)==-11);assert(ptytransfer(mf,1,"z",1)==1&&ptytransfer(sf,0,out,10)==1&&out[0]=='z');
 sf->flags&=~NONBLOCK;ta.cc[5]=0;ta.cc[6]=2;assert(!ptyctl(TTYSET,cs,taddr,0));ticks=0xfffffff0u;assert(ptytransfer(sf,0,out,10)==-99&&cur->tty_read_until==4);ticks=4;assert(ptytransfer(sf,0,out,10)==0);
 assert(ptytransfer(sf,1,"out",3)==3);assert(ptyctl(PTYWIN,cs,0,3)==-99);assert(!ptyctl(PTYWIN,cs,1,4));assert(!ptyctl(PTYWIN,cs,0,3));
 assert(ptytransfer(mf,1,"in",2)==2);assert(!ptyctl(PTYWIN,cs,0,4));assert(!pt->q[1].count);assert(ptyctl(PTYWIN,cs,3,4)==-22);
 ws=(struct mxwinsize){40,100,0,0};sig_no=0;assert(!ptyctl(PTYWIN,cm,waddr,1)&&sig_no==MX_SIGWINCH&&sig_group==20);sig_no=0;assert(!ptyctl(PTYWIN,cm,waddr,1)&&!sig_no);
 shut(cur,cm);shut(cur,cs);assert(!live);
 puts("PTY extended: transforms, drain, NOFLSH, four VMIN/VTIME cases, wrap, nonblock, resize PASS");
 int m[NF/2],s[NF/2];for(int j=0;j<NF/2;j++){assert(!ptyopen(a,b,sizeof(name)));m[j]=fds[0];s[j]=fds[1];}
 assert(ptyopen(a,b,sizeof(name))==-24&&live==NF);
 for(int j=0;j<NF/2;j++){shut(cur,s[j]);shut(cur,m[j]);}assert(!live);
 for(int j=0;j<NF-1;j++)cur->fd[j]=0;
 assert(ptyopen(a,b,sizeof(name))==-24&&!live&&!ptys[0].node);
 puts("PTY: 1000 lifetime cycles, ring wrap, duplex, nonblocking, HUP, allocation/fd exhaustion PASS");
}
'''
SRC=r'''
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <pty.h>
int main(void){
 int f=open("/data",O_RDWR);struct stat st;char b[20];
 if(f<0||ftruncate(f,3)||fstat(f,&st)||st.st_size!=3)return 1;
 if(ftruncate(f,8)||read(f,b,8)!=8||memcmp(b,"abc\0\0\0\0\0",8))return 2;
 if(ftruncate(f,-1)!=-1||errno!=EINVAL||fchmod(f,0600)||fstat(f,&st)||(st.st_mode&0777)!=0600)return 3;
 if(close(f)||truncate("/data",3))return 4;
 f=open("/data",O_RDWR);FILE *fp=fdopen(f,"a+");if(!fp||!(fcntl(f,F_GETFL)&O_APPEND))return 5;
 if(fputc('d',fp)==EOF||fseek(fp,0,SEEK_SET))return 6;
 fpos_t pos;if(fgetpos(fp,&pos)||pos||fgetc(fp)!='a'||fsetpos(fp,&pos)||fgetc(fp)!='a')return 7;
 if(fclose(fp))return 8;
 int m,s;struct winsize w={40,100,0,0};
 if(openpty(&m,&s,b,0,&w)||m!=3||s!=4||strcmp(b,"/dev/pts/0"))return 9;
 w.ws_row=w.ws_col=0;if(ioctl(s,TIOCGWINSZ,&w)||w.ws_row!=40||w.ws_col!=100)return 10;
 if(ttyname_r(s,b,sizeof(b))||strcmp(b,"/dev/pts/0")||ttyname_r(m,b,sizeof(b))!=ENOTTY)return 11;
 if(close(m)||close(s))return 12;return 42;
}
'''
class Model(Kernel):
 def __init__(self,c):super().__init__(c);self.short=64;self.modes={};self.win=b'\0'*8
 def call(self,c,n,a,b,d):
  if n==ABI['FTRUNCATE']:
   if a not in self.fds:return -9
   p=self.fds[a][0];f=self.files[p];f[b:]=b'';f.extend(b'\0'*(b-len(f)));return 0
  if n==ABI['FCHMOD']:
   if a not in self.fds:return -9
   self.modes[self.fds[a][0]]=b;return 0
  if n==ABI['FSTAT']:
   if a not in self.fds:return -9
   p=self.fds[a][0]
   for i,v in enumerate((1,self.modes.get(p,0o644),len(self.files[p]),1,self.ids[p])):c.write(b+4*i,v)
   return 0
  if n==ABI['FCTL'] and b==4:
   self.fds[a][2]=(self.fds[a][2]&~16)|(d&16);return 0
  if n==ABI['PTYOPEN']:
   c.write(a,3);c.write(a+4,4);mem,i=c.region(b,11,2);mem[i:i+11]=b'/dev/pts/0\0';self.fds[3]=['pty',0,2];self.fds[4]=['pty',0,2];return 0
  if n==ABI['PTYWIN']:
   mem,i=c.region(b,8,4 if d else 2)
   if d:self.win=bytes(mem[i:i+8])
   else:mem[i:i+8]=self.win
   return 0
  if n==ABI['TTYNAME']:
   if a!=4:return -25
   mem,i=c.region(b,11,2);mem[i:i+11]=b'/dev/pts/0\0';return 0
  return super().call(c,n,a,b,d)
def main():
 with tempfile.TemporaryDirectory() as t:
  d=Path(t);s=(ROOT/'kernel/fs.c').read_text()
  code=s[s.index('#define NN'):s.index('extern uchar _binary_build_root_start')]+s[s.index('int contents('):s.index('void rootfds(')]
  code+=s[s.index('#define TQ 256'):s.index('static uchar ttybuf')]+s[s.index('static int ptypeer('):s.index('static int transfer(')]
  p=d/'h.c';p.write_text(HEADER+code+HARNESS);subprocess.run(['cc','-O2','-no-pie','-Wno-int-to-pointer-cast','-I',str(ROOT),str(p),'-o',str(d/'h')],check=True);subprocess.run([str(d/'h')],check=True)
  if '--kernel-only' in __import__('sys').argv:return
  kcc,crt,lib=build(d);p=d/'t.c';p.write_text(SRC);invoke(kcc,'-c','-I',ROOT/'libc/include',p,'-o',d/'t.o');invoke(kcc,'--link',d/'t.o',crt,lib,'-o',d/'t.elf');c=CPU((d/'t.elf').read_bytes());k=Model(c);res=c.run(limit=10000000,syscall=k.call);assert res==(42,b''),res;print('KCC VFS, stdio and PTY wrappers: 12 checks PASS (syscall model)')
if __name__=='__main__':main()
