#!/usr/bin/env python3
"""Host test of the terminal shared by the AMD64 console and wm."""
from pathlib import Path
import subprocess
import tempfile

ROOT=Path(__file__).resolve().parent.parent
SRC=r'''#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "font/vt.h"
static struct vtcell grid[2][60*200];
static struct vt v={.screen={grid[0],grid[1]},.cols=10,.rows=4};
static struct vtparser p;
static void feed(const char *s) { while (*s) vt_event(&v,&p,vt_parse(&p,*s++)); }
static void fresh(const char *s) { p=(struct vtparser){0}; vt_reset(&v); feed(s); }
static void row(int y,const char *want)
{
	char text[64];
	int n=0;
	for (int x=0;x<v.cols;x++) text[n++]=v.cell[y*v.cols+x].cp ? v.cell[y*v.cols+x].cp : '.';
	text[n]=0;
	if (strcmp(text,want)) { fprintf(stderr,"row %d is %s, wanted %s\n",y,text,want); exit(1); }
}
int main(void)
{
	fresh("abc\n\033[2;4Hx\033[Ay\b\bz"); row(0,"abczy....."); row(1,"...x......");
	fresh("0123456789"); assert(v.pen.x==10 && !v.pen.y); feed("A"); row(1,"A........."); assert(v.pen.y==1);
	fresh("a\nb\nc\nd\ne"); row(0,"b........."); row(3,"e.........");
	fresh("a\nb\nc\nd\033[2;3r\033[3;1H\n"); row(0,"a........."); row(1,"c........."); row(2,".........."); row(3,"d.........");
	feed("\033[2;1H\033M"); row(1,".........."); row(2,"c.........");
	fresh("abcdef\033[3G\033[2P"); row(0,"abef......"); feed("\033[2@"); row(0,"ab..ef...."); feed("\033[1K"); row(0,"....ef....");
	fresh("a\nb\nc\033[1;1H\033[2L"); row(2,"a........."); row(3,"b........."); feed("\033[M"); row(1,"a.........");
	fresh("main\033[?1049h"); row(0,".........."); feed("alt\033[?25l"); assert(v.hidden && v.alternate);
	feed("\033[?1049l"); row(0,"main......"); assert(v.pen.x==4 && !v.alternate);
	fresh("\033[1;4;31;48;5;200mx\033[22;39my\033[mz");
	assert(v.cell[0].attr==(VT_BOLD|VT_UNDER|VT_FG|VT_BG) && v.cell[0].fg==1 && v.cell[0].bg==200);
	assert(v.cell[1].attr==(VT_UNDER|VT_BG) && !v.cell[2].attr);
	fresh("\033[38;2;255;0;0mr\033[97;104mw"); assert(v.cell[0].fg==16+180 && v.cell[1].fg==15 && v.cell[1].bg==12);
	fresh("\033(0lqk\033(Bq"); assert(v.cell[0].cp==0x250c && v.cell[1].cp==0x2500 && v.cell[2].cp==0x2510 && v.cell[3].cp=='q');
	fresh("\343\201\227x"); assert(v.cell[0].attr==VT_WIDE && v.cell[1].attr==(VT_WIDE|VT_RIGHT) && v.cell[2].cp=='x');
	fresh("a\033[3bz\0337\033[4;4H\0338!"); row(0,"aaaaz!....");
	fresh("\033]image;x\007ok"); row(0,"ok........");
	srand(1);
	for (int i=0;i<3000000;i++) {
		static const char common[]="\033[0123456789;;;?HJKLMPSTXbdmrhl@()Mc78DE\n\r\t\bqx";
		if (i%100000==0) { v.cols=1+rand()%200; v.rows=1+rand()%60; vt_reset(&v); }
		vt_event(&v,&p,vt_parse(&p,rand()%8 ? common[rand()%(sizeof(common)-1)] : rand()));
		assert(v.pen.x>=0 && v.pen.x<=v.cols && v.pen.y>=0 && v.pen.y<v.rows && v.top<v.bottom && v.bottom<=v.rows);
	}
	puts("terminal: cursor, wrap, scroll regions, editing, colours, alternate screen, line drawing and random input PASS");
}'''

def main():
    with tempfile.TemporaryDirectory() as td:
        src=Path(td)/'vt.c';exe=Path(td)/'vt';src.write_text(SRC)
        subprocess.run(['cc','-O1','-g','-Wall','-Wextra','-fsanitize=address,undefined','-I',str(ROOT),str(src),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
if __name__=='__main__':main()
