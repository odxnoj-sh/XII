#!/usr/bin/env python3
"""Host test of actual kernel fsop and snapshot code; no device or guest claims."""
from pathlib import Path
import tempfile,subprocess
ROOT=Path(__file__).resolve().parent.parent
SRC=r'''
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
void *k_memset(void*d,int c,size_t n){return memset(d,c,n);}
void *k_memcpy(void*d,const void*s,size_t n){return memcpy(d,s,n);}
int k_memcmp(const void*a,const void*b,size_t n){return memcmp(a,b,n);}
#define memset k_memset
#define memcpy k_memcpy
#define memcmp k_memcmp
#include "kernel/fs.c"
#include "kernel/text.c"
struct proc procs[NP],*cur=procs;uint ticks;int serial_available,graphics;
static int live,allow=-1;
uint *page(void){if(!allow)return 0;if(allow>0)allow--;void*p=calloc(1,8192);assert(p);live++;return p;}
void release(void*p){assert(p&&live>0);free(p);live--;}
void wakeio(void){}void ttysignal_session(int a,int b,int c){}void ttysignal(int a,int b){}void pipesignal(void){}
int retry(void){return -99;}int displayopen(void){abort();}void displayclose(void){abort();}void kbdraw(int on){(void)on;}
int displaywrite(char*a,uint n){abort();}int displayread(char*a,uint n){abort();}int mouseread(void*a,uint n){abort();}
int ethernet=0;
void sockclose(int a){abort();}
int sockevents(int a,int b){abort();}
int sockdata(int a,int b,char*c,uint d,int e){abort();}
int netopen(int a){abort();}void netclose(int a){abort();}int netio(int a,int b,int c,char*d,uint e,int*f){abort();}
int info(int a,int b,char*c,int d){abort();}int control(const char*a,int b){abort();}int commit(void){abort();}
int input(int d){return -1;}int inputready(int d){return 0;}void console(int a,int b){abort();}void vgaconsole(int a){abort();}
static char paths[3][PATH],buf[PAGE];static struct mxat request;static struct mxstatx st;
#define U(p) ((uint)(uintptr_t)(p))
int valid(unsigned long a,unsigned long n,int wr){return (a>=U(paths)&&a<=U(paths)+sizeof(paths)&&n<=U(paths)+sizeof(paths)-a)||(a>=U(buf)&&a<=U(buf)+sizeof(buf)&&n<=U(buf)+sizeof(buf)-a)||(a==U(&request)&&n<=sizeof(request))||(a==U(&st)&&n<=sizeof(st));}
int hasaudio,hasmic;
int audioopen(void){return -1;}
void audioclose(void){}
int audioready(void){return 0;}
int audiowrite(const uchar*b,uint n,int nowait){(void)b;(void)n;(void)nowait;return -1;}
int micopen(void){return -1;}
void micclose(void){}
int micready(void){return 0;}
int micread(uchar*b,uint n,int nowait){(void)b;(void)n;(void)nowait;return -1;}
int ustr(unsigned long a,char*d,int cap){for(int i=0;i<cap;i++){if(!valid(a+i,1,0))return -1;d[i]=*(char*)(uintptr_t)(a+i);if(!d[i])return 0;}return -1;}
static uchar disk[65536];static uint pos,end;static int saving;
int storageio(void*p,uint n){if(n>sizeof(disk)-pos||(!saving&&n>end-pos))return -1;if(saving){memcpy(disk+pos,p,n);pos+=n;end=pos;}else{memcpy(p,disk+pos,n);pos+=n;}return 0;}
int storagefinished(void){return pos==end;}
static void setup(void){nodes[1]=(struct inode){.type=DIR,.mode=0755,.links=1};cur->cwd=1;cur->pid=2;for(int i=0;i<NF;i++)cur->fd[i]=-1;}
static int op(int op,const char*a,const char*b,uint c){copy(paths[0],a,PATH);if(b)copy(paths[1],b,PATH);return fsop(op,U(paths[0]),b?U(paths[1]):0,c);}
static int at(int op,int fd,const char*a,int fd2,const char*b,uint c,uint flags){copy(paths[0],a,PATH);if(b)copy(paths[1],b,PATH);request=(struct mxat){op,fd,fd2,U(paths[0]),b?U(paths[1]):U(&st),c,flags};return fsop(ATOP,U(&request),0,0);}
static void cleanhome(int h){for(int e=0;e<ND;e++)if(names[e].ino&&names[e].dir==h){int ino=names[e].ino;if(nodes[ino].type==DIR)cleanhome(ino);detach(e);}}
int main(void){
 setup();int home=create(1,"home",DIR,0755,0,0),d=create(home,"dir",DIR,0755,0,0),f=create(d,"file",REG,0644,0,0);create(1,"dev",DIR,0777,0,0);create(1,"kern",DIR,0555,0,0);procroot=create(1,"proc",DIR,0555,0,0);
 assert(!op(SYMLINK,"/home/abs","/home/dir/file",0)&&lookup("/home/abs")==f);
 assert(!op(SYMLINK,"/home/relative","dir/file",0)&&lookup("/home/relative")==f);
 assert(!op(SYMLINK,"/home/alias","dir",0)&&lookup("/home/alias/file")==f);
 assert(!op(SYMLINK,"/home/dir/up","../relative",0)&&lookup("/home/dir/up")==f);
 int link=walkat(home,"relative",2,0);assert(nodes[link].type==LNK&&nodes[link].size==8);
 copy(paths[0],"/home/relative",PATH);assert(fsop(LSTATX,U(paths[0]),U(&st),0)==0&&st.st.type==LNK);assert(fsop(STATX,U(paths[0]),U(&st),0)==0&&st.st.ino==f);
 memset(buf,0x55,sizeof(buf));assert(fsop(READLINK,U(paths[0]),U(buf),3)==3&&!memcmp(buf,"dir",3)&&buf[3]==0x55);
 assert(!op(SYMLINK,"/home/loop1","loop2",0)&&!op(SYMLINK,"/home/loop2","loop1",0)&&lookup("/home/loop1")<0);
 assert(!op(SYMLINK,"/home/dangling","dir/new",0));copy(paths[0],"/home/dangling",PATH);assert(fsop(OPENMODE,U(paths[0]),CREATE|EXCL|RW,0600)<0);int fd=fsop(OPENMODE,U(paths[0]),CREATE|RW,0600);assert(fd>=0&&lookup("/home/dir/new")>0);shut(cur,fd);
 assert(op(SYMLINK,"/dev/bad","/home/dir/file",0)<0);assert(!op(SYMLINK,"/home/devlink","/dev",0));copy(paths[0],"/home/devlink/forbidden",PATH);assert(fsop(OPENMODE,U(paths[0]),CREATE|RW,0600)<0&&lookup("/dev/forbidden")<0);
 assert(!op(LINK,"/home/relative","/home/hard",0)&&walkat(home,"hard",2,0)==link&&nodes[link].links==2);assert(!op(UNLINK,"/home/relative",0,0)&&lookup("/home/hard")==f&&lookup("/home/relative")<0);
 assert(!op(RENAME,"/home/hard","/home/moved",0)&&walkat(home,"moved",2,0)==link);
 int dfd=opened(d,RD),hfd=opened(home,RD);assert(dfd>=0&&hfd>=0);
 assert(at(STATX,dfd,"file",0,0,0,0)==0&&st.st.ino==f&&cur->cwd==1);
 assert(at(STATX,-42,"/home/dir/file",0,0,0,0)==0&&st.st.ino==f);
 assert(at(STATX,-42,"file",0,0,0,0)==-9);
 assert(at(STATX,hfd,"moved",0,0,0,MX_AT_NOFOLLOW)==0&&st.st.type==LNK);
 assert(at(LINK,hfd,"moved",dfd,"followed",0,MX_AT_FOLLOW)==0&&walkat(d,"followed",2,0)==f);
 assert(at(RENAME,dfd,"followed",hfd,"copied",0,0)==0&&lookup("/home/copied")==f);
 assert(at(SYMLINK,hfd,"second",0,"dir/file",0,0)==0&&lookup("/home/second")==f);
 copy(paths[0],"moved",PATH);request=(struct mxat){OPENMODE,hfd,0,U(paths[0]),RD,0,MX_AT_NOFOLLOW};assert(fsop(ATOP,U(&request),0,0)==-40);
 request.op=READ;assert(fsop(ATOP,U(&request),0,0)==-22);
 copy(paths[0],"file",PATH);request=(struct mxat){OPENMODE,dfd,0,U(paths[0]),RD,0,MX_AT_DIRECTORY};assert(fsop(ATOP,U(&request),0,0)==-20);
 request=(struct mxat){OPENMODE,dfd,0,U(paths[0]),CREATE|EXCL|RW,0600,0};assert(fsop(ATOP,U(&request),0,0)==-17);
 request=(struct mxat){STATX,dfd,0,U(paths[0]),U(&st),0,0};assert(!fsop(ATOP,U(&request),0,0));
 copy(paths[0],"absent",PATH);assert(fsop(ATOP,U(&request),0,0)==-2);
 copy(paths[0],"/home/loop1",PATH);assert(fsop(ATOP,U(&request),0,0)==-40);
 copy(paths[0],"file",PATH);request=(struct mxat){ACCESSX,dfd,0,U(paths[0]),2,0,0};cur->ruid=77;assert(fsop(ATOP,U(&request),0,0)==-13);request.flags=MX_AT_EACCESS;assert(!fsop(ATOP,U(&request),0,0));cur->ruid=0;
 copy(paths[0],".",PATH);request=(struct mxat){CHDIR,dfd,0,U(paths[0]),0,0,0};nodes[1].refs++;assert(!fsop(ATOP,U(&request),0,0)&&cur->cwd==d);copy(paths[0],"/",PATH);assert(!fsop(CHDIR,U(paths[0]),0,0)&&cur->cwd==1);
 puts("ABI73 errno, O_DIRECTORY, AT_EACCESS and fchdir PASS");
 int ownfd=opened(f,RD);assert(ownfd>=0);
 copy(paths[0],"/home/dir/file",PATH);
 assert(fsop(CHMOD,U(paths[0]),0100644,0)==-22&&nodes[f].mode==0644);
 assert(!fsop(CHMOD,U(paths[0]),0751,0)&&nodes[f].mode==0751);
 assert(fsop(FCHMOD,ownfd,010000,0)==-22&&nodes[f].mode==0751);
 cur->uid=99;assert(fsop(CHMOD,U(paths[0]),0600,0)==-13&&nodes[f].mode==0751);cur->uid=0;
 assert(!fsop(FCHMOD,ownfd,0644,0)&&nodes[f].mode==0644);
 puts("CHMOD: raw type bits rejected, precise errors and permission preservation PASS");
 copy(paths[0],"",PATH);request=(struct mxat){CHOWN,ownfd,0,U(paths[0]),17,23,MX_AT_EMPTY};
 assert(!fsop(ATOP,U(&request),0,0)&&nodes[f].uid==17&&nodes[f].gid==23);
 request.b=~0u;request.c=24;assert(!fsop(ATOP,U(&request),0,0)&&nodes[f].uid==17&&nodes[f].gid==24);
 cur->uid=17;assert(fsop(ATOP,U(&request),0,0)==-13);cur->uid=0;
 request.b=0;request.c=0;assert(!fsop(ATOP,U(&request),0,0));
 copy(paths[0],"file",PATH);assert(fsop(ATOP,U(&request),0,0)==-22);
 shut(cur,ownfd);copy(paths[0],"",PATH);assert(fsop(ATOP,U(&request),0,0)==-9);
 puts("Descriptor CHOWN: regular inode, unchanged UID, permission and invalid fd/path PASS");
 shut(cur,dfd);shut(cur,hfd);
 int oldlive=live;allow=0;assert(op(SYMLINK,"/home/oom","dir/file",0)==-12&&lookup("/home/oom")<0&&live==oldlive);allow=-1;
 puts("VFS: absolute/relative links, loop bound, dangling create, nofollow/exclusive, link/rename/unlink, protected namespaces, dirfd and OOM PASS");
 assert(!op(MKDIR,"/home/012345678901234567890123456789012345678901234567890123456789",0,0));
 saving=1;pos=end=0;assert(snapshot(1)==0&&end>0);cleanhome(home);assert(!live);saving=0;pos=0;assert(snapshot(0)==0);assert(lookup("/home/012345678901234567890123456789012345678901234567890123456789")>0);
 assert(lookup("/home/moved")==lookup("/home/dir/file")&&walkat(home,"moved",2,0)>0&&lookup("/home/loop1")<0);assert(lookup("/home/dangling")==lookup("/home/dir/new"));
 cleanhome(home);assert(!live);pos=0;end--;assert(snapshot(0)<0&&!live);assert(entry(home,"dir")<0);
 puts("Snapshot: symbolic links, dangling/loop paths, round trip and truncated-input rollback PASS");
 /* Timestamp syscalls and snapshot data are actual kernel code. */
 wall=(struct mxtime){1700000000,0,0};wall_valid=1;
 f=create(home,"timed",REG,0666,0,0);assert(f>0&&nodes[f].time[1].lo==wall.lo);
 int tfd=opened(f,RW);assert(tfd>=0);struct mxtime *t=(void*)buf;
 t[0]=(struct mxtime){0xffffffffu,0xffffffffu,123};
 t[1]=(struct mxtime){5,1,456};
 assert(!fsop(FUTIMENS,tfd,U(buf),0));assert(!memcmp(nodes[f].time,t,24));
 struct mxtime old[3];memcpy(old,nodes[f].time,sizeof(old));
 t[1].ns=1000000000u;assert(fsop(FUTIMENS,tfd,U(buf),0)==-22&&!memcmp(old,nodes[f].time,sizeof(old)));
 assert(fsop(FUTIMENS,tfd,0xfffffff0u,0)==-14);
 t[0].ns=MX_UTIME_OMIT;t[1].ns=MX_UTIME_NOW;fsclocktick();
 assert(!fsop(FUTIMENS,tfd,U(buf),0)&&nodes[f].time[0].ns==123&&nodes[f].time[1].ns==10000000);
 cur->uid=99;t[0].ns=0;t[1].ns=0;assert(fsop(FUTIMENS,tfd,U(buf),0)==-1);
 assert(!fsop(FUTIMENS,tfd,0,0));nodes[f].mode=0644;assert(fsop(FUTIMENS,tfd,0,0)==-13);
 cur->uid=0;assert(!fsop(FSTATX,tfd,U(&st),U(buf))&&!memcmp(buf,nodes[f].time,36));
 assert(!op(LINK,"/home/timed","/home/alias",0));assert(!op(UNLINK,"/home/timed",0,0));
 assert(!fsop(FUTIMENS,tfd,0,0));assert(!op(UNLINK,"/home/alias",0,0));
 assert(!fsop(FUTIMENS,tfd,0,0));shut(cur,tfd);assert(!nodes[f].type);
 f=create(home,"timed",REG,0644,0,0);nodes[f].time[0]=(struct mxtime){42,0,999};
 nodes[f].time[1]=(struct mxtime){7,1,987};assert(!op(LINK,"/home/timed","/home/alias",0));
 memcpy(old,nodes[f].time,sizeof(old));saving=1;pos=end=0;assert(!snapshot(1));cleanhome(home);
 saving=0;pos=0;assert(!snapshot(0));f=lookup("/home/timed");assert(f==lookup("/home/alias")&&!memcmp(old,nodes[f].time,sizeof(old)));
 cleanhome(home);assert(!live);
 /* Construct a real legacy record without the timestamp flag. */
 struct saved legacy={.id=2,.dir=1,.mode=0644,.type=REG,.size=0,.name="legacy"},zero={0};
 saving=1;pos=end=0;assert(!storageio(&legacy,sizeof(legacy))&&!storageio(&zero,sizeof(zero)));
 saving=0;pos=0;assert(!snapshot(0));f=lookup("/home/legacy");assert(f>0&&nodes[f].time[0].lo==0&&nodes[f].time[1].lo==0);
 cleanhome(home);assert(!live&&!loading_times);
 puts("VFS timestamp wire, permissions, OMIT/NOW, hardlinks, unlinked fd and legacy/new snapshot PASS");
 /* Real named FIFO rendezvous and descriptor lifetime, simulated scheduling. */
 assert(!op(MKFIFO,"/home/fifo",0,0)); /* default zero permission */
 int fifo=lookup("/home/fifo");assert(fifo>0&&nodes[fifo].type==FIFO&&!nodes[fifo].pages[0]);
 copy(paths[0],"/home/fifo",PATH);assert(!fsop(CHMOD,U(paths[0]),0666,0));
 assert(fsop(MKFIFO,U(paths[0]),0666,0)==-17);
 assert(fsop(OPEN,U(paths[0]),WR|NONBLOCK,0)==-6&&!live);
 struct proc *a=cur,*b=procs+1; b->pid=3;b->cwd=1;nodes[1].refs++;for(int j=0;j<NF;j++)b->fd[j]=-1;
 assert(fsop(OPEN,U(paths[0]),RD,0)==-99&&a->fifo_pending&&live==1);
 cur=b;int w=fsop(OPEN,U(paths[0]),WR,0);assert(w>=0&&a->fifo_ready);
 memcpy(buf,"hello",5);assert(fsop(WRITE,w,U(buf),5)==5);assert(!fsop(CLOSE,w,0,0));
 cur=a;int r=fsop(OPEN,U(paths[0]),RD,0);assert(r>=0&&!a->fifo_pending);
 assert(fsop(READ,r,U(buf),8)==5&&!memcmp(buf,"hello",5));assert(!fsop(READ,r,U(buf),8));
 assert(!fsop(CLOSE,r,0,0)&&!live&&!nodes[fifo].pages[0]);
 assert(fsop(OPEN,U(paths[0]),WR,0)==-99&&a->fifo_pending);fifo_cancel(a);
 assert(!a->fifo_pending&&!live&&!nodes[fifo].refs);
 int rw=fsop(OPEN,U(paths[0]),RW|NONBLOCK,0);assert(rw>=0);
 assert(fsop(READ,rw,U(buf),1)==-11);memcpy(buf,"x",1);assert(fsop(WRITE,rw,U(buf),1)==1);
 assert(fsop(READ,rw,U(buf),1)==1&&buf[0]=='x');assert(fsop(LSEEK,rw,0,0)==-29);
 assert(!fsop(CLOSE,rw,0,0)&&!live);
 assert(!op(LINK,"/home/fifo","/home/fifo2",0));assert(!op(RENAME,"/home/fifo2","/home/fifo3",0));
 assert(lookup("/home/fifo3")==fifo);
 copy(paths[0],"/home/fifo",PATH);rw=fsop(OPEN,U(paths[0]),RW,0);assert(rw>=0);
 assert(fsop(WRITE,rw,U(buf),1)==1);saving=1;pos=end=0;assert(!snapshot(1));shut(a,rw);
 cleanhome(home);assert(!live);saving=0;pos=0;assert(!snapshot(0));fifo=lookup("/home/fifo");
 assert(fifo==lookup("/home/fifo3")&&nodes[fifo].type==FIFO&&!nodes[fifo].size&&!nodes[fifo].pages[0]);
 cleanhome(home);assert(!live);
 puts("Named FIFO: nonblocking open, blocking rendezvous, EOF, cancellation, RDWR, hardlinks and snapshot metadata PASS");
 /* Chroot confinement, including previously-open dirfds and inherited roots. */
 int jail=create(home,"jail",DIR,0755,0,0),sub=create(jail,"sub",DIR,0755,0,0);
 int inside=create(jail,"inside",REG,0644,0,0);create(home,"outside",REG,0644,0,0);
 assert(!op(SYMLINK,"/home/jail/abs","/inside",0));
 assert(!op(SYMLINK,"/home/jail/up","../../outside",0));
 int outsidefd=opened(home,RD);assert(outsidefd>=0);
 cur=b;cur->uid=22;assert(op(CHROOT,"/home/jail",0,0)==-1);cur->uid=0;
 assert(!op(CHROOT,"/home/jail",0,0)&&cur->root==jail&&cur->cwd==jail);
 assert(lookup("/inside")==inside&&lookup("/abs")==inside&&lookup("/up")<0&&lookup("/../outside")<0);
 assert(!fsop(GETCWD,U(buf),PATH,0)&&!strcmp(buf,"/"));
 assert(!op(CHDIR,"/sub",0,0)&&cur->cwd==sub);assert(!fsop(GETCWD,U(buf),PATH,0)&&!strcmp(buf,"/sub"));
 assert(!op(CHDIR,"../../../",0,0)&&cur->cwd==jail);
 int badfd=opened(home,RD);assert(badfd>=0);assert(at(STATX,badfd,"outside",0,0,0,0)==-13);
 assert(at(CHDIR,badfd,".",0,0,0,0)==-13);shut(b,badfd);
 struct proc*c=procs+2;c->pid=4;inherit(c,b);assert(c->root==jail&&c->cwd==jail);
 cur=c;assert(lookup("/inside")==inside&&!op(CHROOT,"/sub",0,0)&&lookup("/inside")<0);
 closeall(c);cur=b;assert(lookup("/inside")==inside);closeall(b);cur=a;
 assert(lookup("/home/outside")>0&&lookup("/home/jail/inside")==inside);
 shut(a,outsidefd);cleanhome(home);assert(!live);
 puts("Chroot: absolute/relative paths, symlinks, dot-dot, outside dirfd rejection, nested roots and fork reference lifetime PASS");
 /* The namespace must grow past the original static tables instead of failing with ENOSPC. */
 int bulk=create(home,"bulk",DIR,0755,0,0);assert(bulk>0);
 int count=ND+64;char nm[16];
 for(int i=0;i<count;i++){
  nm[0]='f';nm[1]='0'+i/1000;nm[2]='0'+(i/100)%10;nm[3]='0'+(i/10)%10;nm[4]='0'+i%10;nm[5]=0;
  assert(create(bulk,nm,REG,0644,0,0)>0);
 }
 assert(nodecap>NN&&namecap>ND);
 char full[32];int p=0;const char *pre="/home/bulk/";while(pre[p]){full[p]=pre[p];p++;}
 nm[0]='f';nm[1]='0';nm[2]='0';nm[3]='0';nm[4]='0';nm[5]=0;
 int q=0;while(nm[q])full[p++]=nm[q++];full[p]=0;assert(lookup(full)>0);
 int last=count-1;
 nm[0]='f';nm[1]='0'+last/1000;nm[2]='0'+(last/100)%10;nm[3]='0'+(last/10)%10;nm[4]='0'+last%10;nm[5]=0;
 p=0;while(pre[p]){full[p]=pre[p];p++;}q=0;while(nm[q])full[p++]=nm[q++];full[p]=0;assert(lookup(full)>0);
 copy(paths[0],"/home/bulk",PATH);int bfd=fsop(OPENMODE,U(paths[0]),RD,0);assert(bfd>=0);
 int seen=0;while(fsop(READDIRX,bfd,U(buf),1)>0)seen++;assert(seen==count);assert(!fsop(CLOSE,bfd,0,0));
 for(int i=0;i<count;i++){
  nm[0]='f';nm[1]='0'+i/1000;nm[2]='0'+(i/100)%10;nm[3]='0'+(i/10)%10;nm[4]='0'+i%10;nm[5]=0;
  p=0;while(pre[p]){full[p]=pre[p];p++;}q=0;while(nm[q])full[p++]=nm[q++];full[p]=0;
  assert(op(UNLINK,full,0,0)==0);
 }
 assert(op(RMDIR,"/home/bulk",0,0)==0);
 puts("Namespace: directory and inode tables grow past their initial capacity and entries are reclaimed PASS");
}
'''
if __name__=='__main__':
 with tempfile.TemporaryDirectory() as t:
  p=Path(t)/'vfs.c';p.write_text(SRC.replace('#include "kernel/fs.c"',(ROOT/"kernel/fs.c").read_text().split("\n",1)[1]).replace('#include "kernel/text.c"',(ROOT/'kernel/text.c').read_text().split('\n',1)[1]));exe=Path(t)/'vfs'
  subprocess.run(['cc','-O2','-no-pie','-fno-builtin','-ffunction-sections','-fdata-sections','-Wno-int-to-pointer-cast','-I',str(ROOT),str(p),'-Wl,--gc-sections','-o',str(exe)],check=True)
  subprocess.run([str(exe)],check=True)
