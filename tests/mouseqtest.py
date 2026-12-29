#!/usr/bin/env python3
"""Host test of the kernel PS/2 decoder and bounded event queue."""
from pathlib import Path
import subprocess, tempfile
root=Path(__file__).resolve().parent.parent
s=(root/'kernel/input.c').read_text()
queue=s[s.index('#define MOUSEQ'):s.index('static int mousecmd')]
code=s[s.index('static int compatible'):s.index('int mouseread')]
source=r'''#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "abi.h"
#include "font/unicode.h"
static uint ticks;static int super,graphics=1,mousewheel;
'''+queue+code+s[s.index('static uchar keys[128]'):s.index('void keyirq(void)')]+r'''
static void tap(int k){keybyte(k);keybyte(k|128);}
static void third(int k){keybyte(0xe0);keybyte(0x38);tap(k);keybyte(0xe0);keybyte(0xb8);}
static void want(const char *s){for(;*s;s++)assert(kr!=kw&&keys[kr++%128]==(uchar)*s);assert(kr==kw);}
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
 kr=kw;tap(0x12);third(0x12);third(0x17);keybyte(42);third(0x17);third(0x04);keybyte(0xaa);
 want("e\xfe\u0259\xfe\u0131\xfe\u0130#");
 graphics=0;third(0x22);want("\u011f");
 static const char az[]="reset\n11 \u00fc \u00dc\n17 i \u0130\n27 \u0131 I\n28 \u0259 \u018f\n03 2 \" @\n";
 assert(keymap(az,sizeof(az)-1)==sizeof(az)-1);
 tap(0x11);tap(0x28);tap(0x3a);tap(0x11);tap(0x17);tap(0x27);tap(0x03);tap(0x3a);keybyte(42);tap(0x03);keybyte(0xaa);third(0x03);third(0x11);
 want("\u00fc\u0259\u00dc\u0130I2\"@w");
 keybyte(0x1d);tap(0x11);keybyte(0x9d);want("\027");
 assert(keymap("11 ab\n",6)<0&&keymap("99 a\n",5)<0&&keymap("11 \xff\n",5)<0&&keymap("11",2)<0&&keymap("1x a",4)<0&&keymap("11 \xc4",4)<0);
 keybyte(0xe0);keybyte(0x38);kbdraw(2);third(0x11);kr=kw;kbdraw(0);tap(0x11);want("\u00fc");
 for(int i=0;i<500;i++)tap(0x11);
 assert(kw-kr<=128&&(kw-kr)%2==0);
 puts("keyboard layouts, AltGr, Caps Lock, broken layouts and a full queue: PASS");
 puts("PS/2 signed motion, opposite movement, timeout, buttons, Super and resize scancodes: PASS");
}
'''
with tempfile.TemporaryDirectory() as d:
    p=Path(d)/'mouse.c';p.write_text(source)
    exe=Path(d)/'test'
    subprocess.run(['cc','-O2','-I'+str(root),str(p),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
