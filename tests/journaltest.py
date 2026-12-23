#!/usr/bin/env python3
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
s = (ROOT / 'kernel/storage.c').read_text()
code = s[s.index('static uint minixbase,minixsectors;'):s.index('uint storagecapacity(void)')]
code += s[s.index('static int minixmark(int mark)'):s.index('static uint disk32(')]
code = code.replace(s[s.index('static int flush(void)'):s.index('static int writeall(void)')], '')

SOURCE = r'''
#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "abi.h"
#include "kernel/minixfs.h"
#define BASE 256u
#define SIZE 2048u
static uchar platter[BASE+SIZE][512],disk[BASE+SIZE][512],before[SIZE][512],after[SIZE][512];
static uchar unflushed[BASE+SIZE];
static int budget,tear;static jmp_buf power;
static uint checksum(uint h,const uchar *b,uint n){while(n--)h=(h^*b++)*16777619;return h;}
static void tick(void){if(budget>=0&&!budget--)longjmp(power,1);}
static int diskio(uint lba,void *mem,uint count,int wr)
{
    assert(count&&lba+count<=BASE+SIZE);
    if(!wr){memcpy(mem,disk[lba],count*512);return 0;}
    for(uint i=0;i<count;i++){tick();memcpy(disk[lba+i],(uchar*)mem+i*512,512);unflushed[lba+i]=1;}
    return 0;
}
static int flush(void)
{
    tick();
    for(uint i=0;i<BASE+SIZE;i++)if(unflushed[i]){memcpy(platter[i],disk[i],512);unflushed[i]=0;}
    return 0;
}
@CODE@
static void boot(void)
{
    static uchar pages[CACHED][4096];
    for(uint i=0;i<BASE+SIZE;i++){
        if(unflushed[i]&&tear&&(rand()&1))memcpy(platter[i],disk[i],512);
        unflushed[i]=0;memcpy(disk[i],platter[i],512);
    }
    memset(cache,0,sizeof(cache));for(int i=0;i<CACHED;i++)cache[i].data=pages[i];
    memcpy(marker,disk[0],512);lost=spilled=0;minixbase=BASE;minixsectors=SIZE-4;minixinstalled=1;
}
static uint writes[400],values[400];
static int run(int count,int mark)
{
    uchar b[512],want[512];
    if(minixmark(MARK_DIRTY)<0)return -1;
    for(int i=0;i<count;i++){
        memset(b,values[i],512);
        if(rand()%3==0){
            uint at=rand()%minixsectors;memcpy(want,before[at],512);
            for(int j=0;j<i;j++)if(writes[j]==at)memset(want,values[j],512);
            uchar got[512];assert(!minixsector(at,got)&&!memcmp(got,want,512));
        }
        assert(!minixputsector(writes[i],b));
    }
    return minixmark(mark);
}
int main(void)
{
    int cuts=0,old=0,new=0,unsafe=0;
    for(int journaled=1;journaled>=0;journaled--)for(int round=0;round<(journaled?60:5);round++){
        srand(round);journal=journaled?BASE-JOURNAL_SECTORS:0;
        for(uint i=0;i<BASE+SIZE;i++){memset(platter[i],i<BASE?0:rand(),512);unflushed[i]=0;}
        budget=-1;boot();
        int count=round%4==3?200+rand()%200:1+rand()%40,span=round%4==3?SIZE-4:120,mark=round%5==4?MARK_KEEP:MARK_CLEAN;
        for(int i=0;i<30;i++){writes[i]=rand()%span;values[i]=rand()&255;}
        memcpy(before,disk+BASE,sizeof(before));assert(!run(30,MARK_CLEAN));
        memcpy(before,disk+BASE,sizeof(before));memcpy(after,before,sizeof(after));
        for(int i=0;i<count;i++){writes[i]=rand()%span;values[i]=rand()&255;memset(after[writes[i]],values[i],512);}
        static uchar start[BASE+SIZE][512];memcpy(start,platter,sizeof(start));
        for(int cut=0;;cut++){
            memcpy(platter,start,sizeof(start));memset(unflushed,0,sizeof(unflushed));tear=0;boot();
            tear=cut&1;budget=cut/2;
            int finished=!setjmp(power);
            if(finished)assert(!run(count,mark));
            budget=-1;boot();
            int state=marker[439];
            assert(state<=MARK_KEEP);
            if(state==MARK_DIRTY){
                assert(!journaled||count>=100);assert(!finished||(mark==MARK_KEEP&&!journaled));unsafe++;
            }else{
                if(journaled)assert(!replay());
                boot();
                int a=!memcmp(disk+BASE,before,sizeof(before)),b=!memcmp(disk+BASE,after,sizeof(after));
                assert(a||b);assert(!finished||b);old+=a;new+=b;
                if(b&&mark==MARK_KEEP&&journaled)assert(state==MARK_KEEP);
            }
            cuts++;
            if(finished)break;
        }
    }
    assert(old>1000&&new>1000&&unsafe>100);
    printf("journal: %d power cuts, %d old, %d new, %d marked unsafe: PASS\n",cuts,old,new,unsafe);
}
'''.replace('@CODE@', code)

with tempfile.TemporaryDirectory() as td:
    c = Path(td) / 'journal.c'
    c.write_text(SOURCE)
    exe = Path(td) / 'journal'
    subprocess.run(['cc', '-O2', '-g', '-fsanitize=address,undefined', '-fno-sanitize-recover', '-fno-builtin', '-I', str(ROOT), str(c), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
