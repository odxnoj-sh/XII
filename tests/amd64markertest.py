#!/usr/bin/env python3
"""Exercise AMD64 dirty/clean marker and sector-write ordering with fault injection."""
from pathlib import Path
import subprocess
import tempfile

ROOT=Path(__file__).resolve().parent.parent
SRC=r'''#include <assert.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include "kernel/amd64/disk.c"
#define NS 64
static uint8_t media[NS][512];static int fail_after=-1,nwrites;static uint64_t log_lba[8];
static int rd(uint64_t lba,void *p){if(lba>=NS)return -1;memcpy(p,media[lba],512);return 0;}
static int wr(uint64_t lba,const void *p){if(lba>=NS|| (fail_after>=0&&nwrites>=fail_after))return -1;memcpy(media[lba],p,512);if(nwrites<8)log_lba[nwrites]=lba;nwrites++;return 0;}
static void init(void){memset(media,0,sizeof(media));memcpy(media[10],"XII-AMD64FS1\0\0\0\0",16);media[10][16]=0;
 mounted=(struct minixfs){.sectors=64,.sector=mounted_sector};mounted_reader=rd;mounted_writer=wr;mounted_offset=10;
 changes=0;orphan_count=0;recovering=0;hold_dirty=0;nwrites=0;fail_after=-1;}
static void staged(void){uint8_t d[512];memset(d,0x5a,sizeof(d));assert(stage(3,d)==0);}
int main(void){
 for(int cut=0;cut<=3;cut++){
  init();staged();fail_after=cut;int r=commit(0);
  assert((cut<3&&r<0)||(cut==3&&r==0));
  assert(media[10][16]==(cut==0?0:cut<3?1:0));
  assert((media[13][0]==0x5a)==(cut>=2));
  if(cut==3)assert(nwrites==3&&log_lba[0]==10&&log_lba[1]==13&&log_lba[2]==10);
 }
 init();recovering=1;staged();assert(commit(0)==0);assert(media[10][16]==2&&nwrites==2&&log_lba[0]==10&&log_lba[1]==13);
 init();orphan_count=1;staged();assert(commit(0)==0);assert(media[10][16]==1&&nwrites==2);
 init();media[10][16]=1;assert(commit(0)==0);assert(media[10][16]==0&&nwrites==1);
 init();fail_after=0;assert(marker_write(1)<0&&media[10][16]==0&&nwrites==0);
 init();assert(marker_write(2)==0&&media[10][16]==2&&nwrites==1);
 puts("AMD64 dirty marker ordering, injected write failures, recovery state and clean transition PASS");
 return 0;
}'''

def main():
    with tempfile.TemporaryDirectory() as td:
        src=Path(td)/'marker.c';exe=Path(td)/'marker';src.write_text(SRC)
        subprocess.run(['cc','-O2','-fno-builtin','-ffunction-sections','-fdata-sections','-I',str(ROOT),str(src),'-Wl,--gc-sections','-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
if __name__=='__main__':main()
