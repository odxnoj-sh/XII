#!/usr/bin/env python3
"""Host-only apex editor buffer, selection, undo, tag and look tests."""
from pathlib import Path
import subprocess, tempfile
ROOT = Path(__file__).resolve().parent.parent
APEX = r'''
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define main apex_main
#include "user/apex.c"
#undef main
int eq(const char*a,const char*b){while(*a&&*a==*b){a++;b++;}return *a==*b;}
int len(const char*s){int n=0;while(s[n])n++;return n;}
int put(int f,const char*s){(void)f;(void)s;return 0;}
void number(int f,uint v){(void)f;(void)v;}
void *sbrk(int n){(void)n;return (void*)-1;}
char **env;
int sys(int n,uint a,uint b,uint c){(void)a;(void)b;if(n==WRITE)return (int)c;return 0;}
static void reset(void){
 rows=24;cols=80;sized=0;active=-1;nwins=0;quit=0;redraw=0;
 snarf_len=0;searchbuf[0]=0;notice=0;
 seldrag=0;selwin=-1;seltag=0;selmoved=0;
 for(int i=0;i<NWIN;i++){wins[i].used=0;pane_y[i]=pane_h[i]=0;}
}
static char *row(struct win*q,int r){return q->rows[r];}
static void start_file(const char*name){
 int i=allocwin(W_FILE);struct win*q=wins+i;
 copystr(q->name,sizeof(q->name),name);
 dirname_of(name,q->dir,sizeof(q->dir));
 buildtag(q);q->nrows=1;q->length[0]=0;
}
static void tabs_test(void){
 reset();
 assert(row_cells("a\tb",3)==9);
 assert(row_cell_of_byte("a\tb",3,2)==8);
 assert(row_byte_at_cell("a\tb",3,4)==1);
 const char*u="A／Z";int n=len(u);
 assert(row_cells(u,n)==4);
 assert(row_cell_of_byte(u,n,1)==1);
 assert(row_cell_of_byte(u,n,4)==3);
 assert(row_byte_at_cell(u,n,1)==1);
 assert(row_byte_at_cell(u,n,2)==1);
 assert(row_byte_at_cell(u,n,3)==4);
 puts("tab stops and wide character cell mapping: PASS");
}
static void edit_test(void){
 reset();start_file("/tmp/t");
 struct win*q=wins;
 assert(edit_insert(q,0,0,"abc\ndef",7));
 assert(q->nrows==2&&q->length[0]==3&&q->length[1]==3);
 assert(!memcmp(row(q,0),"abc",3)&&!memcmp(row(q,1),"def",3));
 hist_clear(q);q->modified=0;setpos(q,0,0);
 q->hassel=1;q->sr=0;q->sc=1;q->er=1;q->ec=2;
 cut_selection(q);
 assert(snarf_len==5&&!memcmp(snarf,"bc\nde",5));
 assert(q->nrows==1&&q->length[0]==2&&!memcmp(row(q,0),"af",2));
 paste_clipboard(q);
 assert(q->nrows==2&&!memcmp(row(q,0),"abc",3)&&!memcmp(row(q,1),"def",3));
 hist_clear(q);q->modified=0;setpos(q,0,0);
 assert(edit_insert(q,0,0,"X",1));
 do_undo(q);
 assert(q->nrows==2&&q->length[0]==3&&q->length[1]==3&&!memcmp(row(q,0),"abc",3));
 do_redo(q);
 assert(q->nrows==2&&q->length[0]==4&&!memcmp(row(q,0),"Xabc",4));
 do_undo(q);
 assert(q->nrows==2&&q->length[0]==3&&!memcmp(row(q,0),"abc",3));
 puts("buffer insert, cut, paste, undo and redo: PASS");
}
static void snarf_test(void){
 reset();start_file("/tmp/t");
 struct win*q=wins;
 assert(edit_insert(q,0,0,"abc",3));
 char full[PATHW+80];int flen=tagtext(q,full,sizeof(full));
 int cutpos=-1;
 for(int k=0;k+3<=flen;k++)if(!memcmp(full+k,"Cut",3)){cutpos=k;break;}
 assert(cutpos>=0);
 q->tagsel=1;q->tags=cutpos;q->tage=cutpos+3;
 runbuiltin(q,"Snarf",5);
 assert(snarf_len==3&&!memcmp(snarf,"Cut",3));
 q->tagsel=0;q->hassel=1;q->sr=0;q->sc=0;q->er=0;q->ec=3;
 runbuiltin(q,"Snarf",5);
 assert(snarf_len==3&&!memcmp(snarf,"abc",3));
 puts("tag and body Snarf builtin: PASS");
}
static void look_test(void){
 reset();start_file("/tmp/t");
 struct win*q=wins;
 assert(edit_insert(q,0,0,"abc\ndef",7));
 setpos(q,0,0);
 assert(do_look(q,"def",3));
 assert(q->hassel&&q->sr==1&&q->sc==0&&q->er==1&&q->ec==3);
 assert(!do_look(q,"def",3));
 puts("look search, selection and wrap failure: PASS");
}
static void tagclick_test(void){
 reset();start_file("/");
 struct win*q=wins;
 layout();
 char full[PATHW+80];int flen=tagtext(q,full,sizeof(full));
 int newpos=-1;
 for(int k=0;k+3<=flen;k++)if(!memcmp(full+k,"New",3)){newpos=k;break;}
 assert(newpos>=0);
 q->tagsel=0;q->hassel=0;
 inmouse(0,newpos,0,0);
 assert(q->tagsel&&q->tags==newpos&&q->tage==newpos+3);
 inmouse(0,newpos,0,1);
 assert(nwins==2&&wins[1].kind==W_FILE&&wins[1].nrows==1);
 assert(wins[1].name[0]=='/');
 puts("tag press selection and New click: PASS");
}
static void bodymouse_test(void){
 reset();start_file("/tmp/t");
 struct win*q=wins;
 assert(edit_insert(q,0,0,"abcdef",6));
 q->hassel=0;q->tagsel=0;setpos(q,0,0);
 layout();
 int by=pane_y[0]+1;
 inmouse(0,0,by,0);
 inmouse(32,2,by,0);
 inmouse(0,2,by,1);
 assert(q->hassel&&q->sr==0&&q->sc==0&&q->er==0&&q->ec==2);
 q->hassel=0;q->tagsel=0;setpos(q,0,0);
 inmouse(0,1,0,0);
 inmouse(0,1,0,1);
 assert(q->tagsel&&q->tags==0&&q->tage==6);
 puts("body drag selection and tag click without command: PASS");
}
static void output_test(void){
 reset();
 int i=allocwin(W_OUT);struct win*q=wins+i;
 out_append(q,"hello\nworld",11);
 assert(q->nrows==2);
 assert(q->length[0]==5&&!memcmp(row(q,0),"hello",5));
 assert(q->length[1]==5&&!memcmp(row(q,1),"world",5));
 puts("output window text append: PASS");
}
int main(void){
 tabs_test();edit_test();snarf_test();look_test();tagclick_test();bodymouse_test();output_test();
 return 0;
}
'''
if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as t:
        tmp = Path(t)
        src = tmp / 'apex.c'
        src.write_text(APEX)
        exe = tmp / 'apextest'
        subprocess.run(['gcc', '-O2', '-fno-builtin', '-ffunction-sections', '-fdata-sections',
                        '-Wno-pointer-to-int-cast', '-Wno-int-to-pointer-cast', '-I' + str(ROOT), str(src),
                        '-Wl,--gc-sections', '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
