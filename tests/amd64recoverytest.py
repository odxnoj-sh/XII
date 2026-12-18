#!/usr/bin/env python3
"""Sector-failure/reboot tests for the AMD64 MINIX orphan journal."""
from pathlib import Path
import subprocess
import tempfile

ROOT=Path(__file__).resolve().parent.parent
SRC=r'''#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "kernel/minixfs.h"
#define SECTORS 32768u
static unsigned char image[SECTORS*512],base[SECTORS*512],pristine[SECTORS*512],before_image[SECTORS*512];
static int fail_after=-1,writes;
static int rd(uint lba,void *p){if(lba>=SECTORS)return -1;memcpy(p,image+(size_t)lba*512,512);return 0;}
static int wr(uint lba,const void *p){if(lba>=SECTORS)return -1;if(fail_after>=0&&writes>=fail_after)return -1;memcpy(image+(size_t)lba*512,p,512);writes++;return 0;}
static int syncdisk(void){return 0;}
static void openfs(struct minixfs *fs){assert(minixopen(fs,SECTORS,rd)==0);fs->write=wr;fs->flush=syncdisk;}
static uint findroot(struct minixfs *fs,const char *name){struct minixino root;assert(minixinode(fs,1,&root)==0);for(uint off=0;off+64<=root.size;off+=64){unsigned char e[64];assert(minixread(fs,&root,off,e,64)==64);if(*(uint*)e&&!strcmp((char*)e+4,name))return *(uint*)e;}return 0;}
static uint find_orphan(struct minixfs *fs){struct minixino x;for(uint i=2;i<=fs->inodes;i++)if(minixinode(fs,i,&x)==0&&!x.links)return i;return 0;}
static void make_orphan(void){
 struct minixfs fs;openfs(&fs);struct minixino root,ino={0};uint id;assert(minixinode(&fs,1,&root)==0);
 ino.mode=0100644;ino.links=1;assert(minixallocino(&fs,&ino,&id)==0);
 unsigned char data[9300];for(unsigned i=0;i<sizeof(data);i++)data[i]=(unsigned char)(i*13u+5u);
 assert(minixwrite(&fs,&ino,0,data,sizeof(data))==0);assert(minixsave(&fs,id,&ino)==0);
 assert(minixdiradd(&fs,&root,".mx-orphan-test",id)==0);assert(minixsave(&fs,1,&root)==0);
 assert(minixdirdel(&fs,&root,".mx-orphan-test",id)==0);ino.links=0;
 assert(minixsave(&fs,id,&ino)==0);assert(minixsave(&fs,1,&root)==0);
}
static void assert_done(struct minixfs *fs,uint target){
 assert(!findroot(fs,".mx-orphan-test"));struct minixino ino;assert(minixinode(fs,target,&ino)<0);
 assert(minixrecover(fs)==0);
}
static void recovery_cut_tests(void){
 memcpy(image,pristine,sizeof(image));make_orphan();memcpy(base,image,sizeof(image));
 struct minixfs fs;openfs(&fs);uint target=find_orphan(&fs);assert(target>1);
 fail_after=-1;writes=0;assert(minixrecover(&fs)==1);int total=writes;assert(total>0&&total<1000);
 for(int cut=0;cut<=total;cut++){
  memcpy(image,base,sizeof(image));fail_after=cut;writes=0;openfs(&fs);
  int first=minixrecover(&fs);assert(first<0||first==1);
  fail_after=-1;writes=0;openfs(&fs);assert(minixrecover(&fs)>=0);assert_done(&fs,target);
 }
 printf("recover orphan sectors=%d cut-points=%d PASS\n",total,total+1);
}
static void drop_cut_tests(void){
 memcpy(image,pristine,sizeof(image));make_orphan();memcpy(base,image,sizeof(image));
 struct minixfs fs;openfs(&fs);uint target=find_orphan(&fs);assert(target>1);struct minixino ino;assert(minixinode(&fs,target,&ino)==0);
 fail_after=-1;writes=0;assert(minixdropino(&fs,target,&ino)==0);int total=writes;assert(total>0&&total<1000);
 for(int cut=0;cut<=total;cut++){
  memcpy(image,base,sizeof(image));fail_after=cut;writes=0;openfs(&fs);assert(minixinode(&fs,target,&ino)==0);
  int first=minixdropino(&fs,target,&ino);assert(first<0||first==0);
  fail_after=-1;writes=0;openfs(&fs);assert(minixrecover(&fs)>=0);assert_done(&fs,target);
 }
 printf("final-close reclaim sectors=%d cut-points=%d PASS\n",total,total+1);
}
static int create_named(const char *name,const char *data,uint size){
 struct minixfs fs;openfs(&fs);struct minixino root,ino={0};uint id;int r;
 if((r=minixinode(&fs,1,&root))<0)return r;ino.mode=0100644;ino.links=1;
 if((r=minixallocino(&fs,&ino,&id))<0)return r;
 if((r=minixwrite(&fs,&ino,0,data,size))<0)return r;
 if((r=minixsave(&fs,id,&ino))<0)return r;
 if((r=minixdiradd(&fs,&root,name,id))<0)return r;
 return minixsave(&fs,1,&root);
}
static int create_tx(void){static char data[9300];for(uint i=0;i<sizeof(data);i++)data[i]=(char)(i*11u+3u);return create_named(".mx-create-cut",data,sizeof(data));}
static int unlink_tx(void){struct minixfs fs;openfs(&fs);struct minixino root,ino;uint id=findroot(&fs,".mx-unlink-cut");int r;if(!id)return -2;
 if((r=minixinode(&fs,1,&root))<0||(r=minixinode(&fs,id,&ino))<0)return -5;
 if((r=minixdirdel(&fs,&root,".mx-unlink-cut",id))<0)return r;ino.links--;
 if((r=minixsave(&fs,id,&ino))<0||(r=minixsave(&fs,1,&root))<0)return r;
 return minixdropino(&fs,id,&ino);
}
static int rename_tx(void){struct minixfs fs;openfs(&fs);struct minixino root,victim;uint src=findroot(&fs,".mx-rename-src"),dst=findroot(&fs,".mx-rename-dst");int r;
 if(!src||!dst)return -2;if((r=minixinode(&fs,1,&root))<0||(r=minixinode(&fs,dst,&victim))<0)return -5;
 if((r=minixdirdel(&fs,&root,".mx-rename-dst",dst))<0)return r;victim.links--;
 if((r=minixsave(&fs,dst,&victim))<0)return r;
 if((r=minixdirdel(&fs,&root,".mx-rename-src",src))<0)return r;
 if((r=minixdiradd(&fs,&root,".mx-rename-dst",src))<0)return r;
 if((r=minixsave(&fs,1,&root))<0)return r;
 return victim.links?0:minixdropino(&fs,dst,&victim);
}
static int mkdir_tx(void){struct minixfs fs;openfs(&fs);struct minixino root,dir={0};uint id;int r;
 if((r=minixinode(&fs,1,&root))<0)return r;dir.mode=0040755;dir.links=2;
 if((r=minixallocino(&fs,&dir,&id))<0)return r;
 if((r=minixdiradd(&fs,&dir,".",id))<0||(r=minixdiradd(&fs,&dir,"..",1))<0||(r=minixsave(&fs,id,&dir))<0)return r;
 if((r=minixdiradd(&fs,&root,".mx-dir-cut",id))<0)return r;root.links++;
 if((r=minixsave(&fs,1,&root))<0)return r;return 0;
}
static int rmdir_tx(void){struct minixfs fs;openfs(&fs);struct minixino root,dir;uint id=findroot(&fs,".mx-dir-cut");int r;
 if(!id)return -2;if((r=minixinode(&fs,1,&root))<0||(r=minixinode(&fs,id,&dir))<0)return -5;
 if((r=minixdirdel(&fs,&root,".mx-dir-cut",id))<0)return r;dir.links=0;root.links--;
 if((r=minixsave(&fs,id,&dir))<0||(r=minixsave(&fs,1,&root))<0)return r;return minixdropino(&fs,id,&dir);
}
static void fault_operation(const char *name,int (*setup)(void),int (*op)(void),const char *entry,const char *expected){
 memcpy(image,pristine,sizeof(image));fail_after=-1;writes=0;assert(setup()==0);memcpy(base,image,sizeof(image));
 assert(op()==0);int total=writes;assert(total>0&&total<1000);
 for(int cut=0;cut<=total;cut++){
  memcpy(image,base,sizeof(image));fail_after=cut;writes=0;(void)op();
  fail_after=-1;writes=0;
  memcpy(before_image,image,sizeof(image));struct minixfs fs;openfs(&fs);
  int recovered=minixrecover(&fs);
  if(recovered<0){if(writes||memcmp(image,before_image,sizeof(image)))fprintf(stderr,"recovery altered rejected %s cut=%d rc=%d writes=%d\\n",name,cut,recovered,writes);assert(writes==0&&!memcmp(image,before_image,sizeof(image)));continue;}
  assert(minixrecover(&fs)==0);
  uint id=findroot(&fs,entry);
  if(!strcmp(name,"rename replacement")){
   uint src=findroot(&fs,".mx-rename-src");assert(src||id);
   struct minixino ino;char b[32]={0};assert(minixinode(&fs,src?src:id,&ino)==0);
   int n=minixread(&fs,&ino,0,b,sizeof(b));assert(n==13&&!memcmp(b,"rename-source",13));
  }else if(expected&&id){struct minixino ino;char b[32]={0};assert(minixinode(&fs,id,&ino)==0);int n=minixread(&fs,&ino,0,b,sizeof(b));assert(n>0&&!memcmp(b,expected,strlen(expected)));}
  if(!strcmp(name,"file creation")&&id){struct minixino ino;assert(minixinode(&fs,id,&ino)==0&&ino.size==9300);}
  if((!strcmp(name,"directory creation")||!strcmp(name,"directory removal"))&&id){struct minixino ino;assert(minixinode(&fs,id,&ino)==0&&(ino.mode&0170000)==0040000);}
 }
 printf("%-18s writes=%d cut-points=%d PASS\n",name,total,total+1);
}
static int setup_create(void){return 0;}
static int setup_unlink(void){return create_named(".mx-unlink-cut","unlink-data",11);}
static int setup_rename(void){int r=create_named(".mx-rename-src","rename-source",13);return r?r:create_named(".mx-rename-dst","rename-target",13);}
static int setup_mkdir(void){return 0;}
static int setup_rmdir(void){return mkdir_tx();}
static void mutation_cut_tests(void){
 fault_operation("file creation",setup_create,create_tx,".mx-create-cut",0);
 fault_operation("unlink",setup_unlink,unlink_tx,".mx-unlink-cut","unlink-data");
 fault_operation("rename replacement",setup_rename,rename_tx,".mx-rename-dst","rename-source");
 fault_operation("directory creation",setup_mkdir,mkdir_tx,".mx-dir-cut",0);
 fault_operation("directory removal",setup_rmdir,rmdir_tx,".mx-dir-cut",0);
}
static void reject_ambiguous(void){
 memcpy(image,pristine,sizeof(image));make_orphan();struct minixfs fs;openfs(&fs);
 uint id=find_orphan(&fs);assert(id>1);struct minixino ino;assert(minixinode(&fs,id,&ino)==0);
 ino.links=1;assert(minixsave(&fs,id,&ino)==0);memcpy(base,image,sizeof(image));
 fail_after=-1;writes=0;openfs(&fs);assert(minixrecover(&fs)<0);assert(writes==0&&!memcmp(image,base,sizeof(image)));
 memcpy(image,pristine,sizeof(image));openfs(&fs);assert(minixinode(&fs,1,&ino)==0);
 struct minixino leak={.mode=0100644,.links=1};uint leaked;assert(minixallocino(&fs,&leak,&leaked)==0);
 assert(minixwrite(&fs,&leak,0,"x",1)==0);leak.zone[0]=0;leak.size=0;assert(minixsave(&fs,leaked,&leak)==0);memcpy(base,image,sizeof(image));
 fail_after=-1;writes=0;openfs(&fs);assert(minixrecover(&fs)<0);assert(writes==0&&!memcmp(image,base,sizeof(image)));
 puts("ambiguous link count and unowned-zone corruption remain unchanged/read-only PASS");
}
int main(int argc,char **argv){assert(argc==3);FILE *f=fopen(argv[1],"rb");assert(f);assert(fread(image,1,sizeof(image),f)==sizeof(image));fclose(f);memcpy(pristine,image,sizeof(image));recovery_cut_tests();drop_cut_tests();mutation_cut_tests();reject_ambiguous();memcpy(image,pristine,sizeof(image));make_orphan();image[16]=1;f=fopen(argv[2],"wb");assert(f);assert(fwrite(image,1,sizeof(image),f)==sizeof(image));fclose(f);return 0;}'''

def main():
    image=ROOT/'build/amd64/root.minix'
    fixture=ROOT/'build/amd64/orphan-recovery.minix'
    if not image.is_file():raise SystemExit('build AMD64 root first')
    with tempfile.TemporaryDirectory() as td:
        src=Path(td)/'recovery.c';exe=Path(td)/'recovery';src.write_text(SRC)
        subprocess.run(['cc','-O2','-fno-builtin','-I',str(ROOT),str(src),str(ROOT/'kernel/minixfs.c'),'-o',str(exe)],check=True)
        subprocess.run([str(exe),str(image),str(fixture)],check=True)
if __name__=='__main__':main()
