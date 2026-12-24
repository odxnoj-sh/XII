#!/usr/bin/env python3
"""Host test of the kernel PS/2 decoder and bounded event queue."""
from pathlib import Path
import subprocess, tempfile
root=Path(__file__).resolve().parent.parent
s=(root/'kernel/input.c').read_text()
queue=s[s.index('#define MOUSEQ'):s.index('static int mousecmd')]
code=s[s.index('static int compatible'):s.index('int mouseread')]
source='''#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "abi.h"
static uint ticks;static int super,graphics=1,mousewheel;
'''+queue+code+s[s.index('static uchar keys[128]'):s.index('void keyirq(void)')]+'''
static struct mouse_event pop(void){assert(mr!=mw);return mouseq[mr++%MOUSEQ];}
int main(void){
 mousebyte(0);mousebyte(8);mousebyte(5);mousebyte(3);
 struct mouse_event e=pop();assert(e.dx==5&&e.dy==-3&&e.buttons==0);
 mousebyte(0x39);mousebyte(253);mousebyte(254);
 e=pop();assert(e.dx==-3&&e.dy==2&&e.buttons==1);
 mousebyte(0x4a);mousebyte(0);mousebyte(2);
 e=pop();assert(e.dx==255&&e.dy==-2&&e.buttons==2);
 for(int i=0;i<1000;i++)mousepush((struct mouse_event){1,2,0});
 mousepush((struct mouse_event){0,0,1});
 mousepush((struct mouse_event){0,0,0});
 int x=0,y=0,press=0,release=0,old=0;
 while(mr!=mw){e=pop();x+=e.dx;y+=e.dy;if(e.buttons&&!old)press++;if(!e.buttons&&old)release++;old=e.buttons;}
 assert(x==1000&&y==2000&&press==1&&release==1);
 for(int i=0;i<10000;i++)mousepush((struct mouse_event){255,-255,0});
 while(mr!=mw){e=pop();assert(e.dx<=32767&&e.dy>=-32767);}
 /* Opposite motion must survive even when the pointer hits an edge. */
 mousepush((struct mouse_event){100,0,0});mousepush((struct mouse_event){-5,0,0});
 assert(pop().dx==100);assert(pop().dx==-5);assert(mr==mw);
 mousebyte(8);ticks+=11;mousebyte(0);mousebyte(8);mousebyte(2);mousebyte(1);
 e=pop();assert(e.dx==2&&e.dy==-1);assert(mr==mw);
 keybyte(0xe0);keybyte(0x5b);mousebyte(9);mousebyte(0);mousebyte(0);
 e=pop();assert(e.buttons==(1|MOUSE_SUPER));
 keybyte(0xe0);keybyte(0x4b);assert(keys[kr++]==KEY_WM_LEFT);keybyte(0xe0);keybyte(0xcb);
 keybyte(42);keybyte(0xe0);keybyte(0x4d);keybyte(0xe0);keybyte(0x4d);
 assert(keys[kr++]==KEY_WM_RESIZE_RIGHT);assert(keys[kr++]==KEY_WM_RESIZE_RIGHT);
 keybyte(0xe0);keybyte(0xcd);keybyte(0xaa);keybyte(0x14);assert(keys[kr++]==KEY_WM_BIND_BASE+19);
 keybyte(0xe0);keybyte(0xdb);assert(!super);
 puts("PS/2 signed motion, opposite movement, timeout, buttons, Super and resize scancodes: PASS");
}
'''
with tempfile.TemporaryDirectory() as d:
    p=Path(d)/'mouse.c';p.write_text(source)
    exe=Path(d)/'test'
    subprocess.run(['cc','-O2','-I'+str(root),str(p),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
