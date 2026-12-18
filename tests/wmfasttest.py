#!/usr/bin/env python3
"""Host-only WM damage and framebuffer page coherence tests (no QEMU)."""
from pathlib import Path
import subprocess, tempfile
ROOT=Path(__file__).resolve().parent.parent
WM = '#include <assert.h>\n#include <stdio.h>\n#define main wm_main\n#include "user/wm.c"\n#undef main\nuchar _binary_build_font_start[]={@FONT@};\nuchar _binary_build_consolefont_start[]={@CONSOLE@};uchar _binary_build_unicodefont_start[]={@UNICODE@};\nint eq(const char*a,const char*b){while(*a&&*a==*b){a++;b++;}return *a==*b;}\nint integer(const char*s){int n=0;if(!*s)return -1;while(*s){if(*s<\'0\'||*s>\'9\'||n>214748364)return -1;n=n*10+*s++-\'0\';}return n;}\nint len(const char*s){int n=0;while(s[n])n++;return n;}\nstatic uchar framebuf[1920*1080+32];\nstatic char histbuf[WINDOWS*HISTORY*320];\nstatic void reset(void){W=640;H=480;scale=1;COLS=106;focus=-1;zoom=-1;count=0;wallpaper=menu=palettechanged=0;wallimage=0;wallpath[0]=0;gap=2;ratio=55;region=clipon=layoutlocked=0;weights[0]=weights[1]=weights[2]=1000;canceldrag();buttons=0;pixels=framebuf+16;history=histbuf;for(int i=0;i<WINDOWS;i++)windows[i]=(struct window){0};}\nstatic void testmode(char *mode,int width,int height,char*sz,int want){\n reset();char*av[]={"wm","-r",mode,"-s",sz};\n int rc=options(5,av);if(want==0){assert(rc==-1);return;}\n assert(rc==0&&W==width&&H==height&&scale==want&&COLS==W/CW);\n for(int i=0;i<16;i++){framebuf[i]=0xa5;framebuf[16+FRAME_BYTES+i]=0xa5;}\n for(int i=0;i<WINDOWS;i++){windows[i]=(struct window){.pid=i+1,.lines=history+i*HISTORY*COLS};order[i]=i;for(int j=0;j<HISTORY*COLS;j++)windows[i].lines[j]=0;}\n for(int n=1;n<=WINDOWS;n++){\n  for(int i=0;i<WINDOWS;i++)windows[i].hidden=i>=n;\n  count=n;focus=n-1;resettiles();fill(0,0,W,H,BLACK);\n  for(int i=0;i<n;i++){\n   struct window*q=windows+i;assert(q->x>=0&&q->y>=0&&q->x+q->w<=W&&q->y+q->h<=H-BAR);\n   assert(cols(q)>0&&rows(q)>0);\n   for(int j=0;j<i;j++){struct window*t=windows+j;assert(q->x>=t->x+t->w||t->x>=q->x+q->w||q->y>=t->y+t->h||t->y>=q->y+q->h);}\n   for(int j=0;j<COLS*3;j++)output(q,\'A\');frame(i);\n  }\n  for(int i=0;i<16;i++)assert(framebuf[i]==0xa5&&framebuf[16+FRAME_BYTES+i]==0xa5);\n }\n fill(0,0,W,H,BLACK);glyph(10,10,\'A\',TEXT);\n for(int row=0;row<7;row++)for(int col=0;col<5;col++)for(int dy=0;dy<scale;dy++)for(int dx=0;dx<scale;dx++){\n  int v=(_binary_build_font_start[(\'A\'-32)*16+1+2*row]&(64>>col))?TEXT:BLACK;\n  assert(pixels[(10+row*scale+dy)*W+10+col*scale+dx]==v);\n }\n mx=W-1;my=H-1;cursor();for(int i=0;i<16;i++)assert(framebuf[i]==0xa5&&framebuf[16+FRAME_BYTES+i]==0xa5);\n zoom=2;tile();assert(windows[2].w==W-2*GAP);zoom=-1;tile();\n printf("%s scale %s: PASS\\n",mode,sz);\n}\nstatic uchar expected[1920*1080];\nint sys(int n,uint a,uint b,uint c){(void)a;(void)b;assert(n==WRITE);return c;}\nstatic void comparefull(void){\n for(int i=0;i<FRAME_BYTES;i++)expected[i]=pixels[i];\n dirty=1;draw(0);\n for(int i=0;i<FRAME_BYTES;i++)assert(expected[i]==pixels[i]);\n}\nstatic void damage_test(void){\n reset();char *av[]={"wm","-r","1920x1080","-s","2"};assert(options(5,av)==0);\n for(int i=0;i<WINDOWS;i++){windows[i]=(struct window){.pid=i+1,.lines=history+i*HISTORY*COLS};order[i]=i;for(int j=0;j<HISTORY*COLS;j++)windows[i].lines[j]=0;}\n count=4;focus=0;menu=0;notice=0;resettiles();dirty=1;draw(0);\n int master=windows[0].x;movewin(KEY_WM_RIGHT);assert(windows[0].x>master&&focus==0);\n movewin(KEY_WM_LEFT);assert(windows[0].x==master&&focus==0);\n focus=1;int y=windows[1].y;movewin(KEY_WM_DOWN);assert(windows[1].y>y);\n movewin(KEY_WM_UP);assert(windows[1].y==y);draw(0);\n int coords[][2]={{W-1,H-1},{0,0},{100,100},{500,300},{501,301},{1000,2}};\n for(int k=0;k<6;k++){\n  mx=coords[k][0];my=coords[k][1];pointerdirty=1;draw(0);\n  assert(update.count==2);uint area=0;for(uint i=0;i<update.count;i++)area+=update.rect[i].w*update.rect[i].h;\n  assert(area<=2*CURSOR_W*CURSOR_H);comparefull();\n }\n struct window*q=windows+focus;\n for(int k=0;k<400;k++){\n  int row=q->row;output(q,k%171==170?\'\\n\':(k%7?\'A\':\' \'));changed=1u<<focus;\n  if(q->row!=row)fullwindow=changed;\n  draw(0);if(k==0){assert(update.count==3);assert(update.rect[1].h==CH);}\n  comparefull();\n }\n output(q,12);changed=fullwindow=1u<<focus;draw(0);comparefull();\n menu=1;menux=40;menuy=50;dirty=1;draw(0);output(q,\'X\');changed=1u<<focus;draw(0);comparefull();\n menu=0;dirty=1;draw(0);\n puts("1080p cursor damage, 400 text updates, tile swaps and menu overlay: PASS");\n}\n\nstatic void nt_ui_test(void){\n reset();uifont=2;uiw=8;uih=15;\n assert(TBAR==20&&BAR==24&&MENU_ROW==24);\n uiimported[(65-32)*30]=128;fill(0,0,W,H,BLACK);\n text(10,10,"AA",TEXT);assert(pixels[10*W+10]==TEXT&&pixels[10*W+18]==TEXT);\n uifont=0;uiw=6;uih=7;puts("NT UI font metrics and glyph placement: PASS");\n}\nstatic void font_modes_test(void){\n reset();char cf[]="font.terminal = console";assert(configline(cf)==0&&CW==8&&CH==18);\n fill(0,0,W,H,BLACK);termglyph(4,4,\'A\',TEXT);\n for(int y=0;y<16;y++)for(int x=0;x<8;x++)assert(pixels[(4+y)*W+4+x]==((_binary_build_consolefont_start[(\'A\'-32)*16+y]&(128>>x))?TEXT:BLACK));\n char nt[]="font.terminal=terminal";assert(configline(nt)==0&&termfont==2);\n inkw=9;inkh=12;termw=9;termh=14;imported[(65-32)*24+1]=128;\n fill(0,0,W,H,BLACK);termglyph(4,4,\'A\',TEXT);assert(pixels[4*W+12]==TEXT);\n char fx[]="font.terminal=fixedsys",bad[]="font.terminal=unknown";assert(configline(fx)==0&&termfont==3&&configline(bad)<0);\n assert(fontselect("bunix")==0&&termfont==1&&CW==8&&CH==18);const struct mxuglyph*lg=mx_unicode_find(_binary_build_unicodefont_start,0xe9);assert(lg&&lg->cells==1);fill(0,0,W,H,BLACK);termglyph_cp(4,4,0xe9,1,TEXT);for(int y=0;y<16;y++)for(int x=0;x<8;x++)assert(pixels[(4+y)*W+4+x]==((lg->bits[y*2]&(128>>x))?TEXT:BLACK));\n static uchar im[]={32,33,34,35,36,37};wallimage=im;wallw=3;wallh=2;\n for(int mode=1;mode<=4;mode++){wallmode=mode;wallgeometry();background(0,0,W,H-BAR);\n  for(int j=0;j<H-BAR;j++)for(int i=0;i<W;i++){\n   int sx=wallx[i],sy=wally[j];assert((sx==65535||sx<wallw)&&(sy==65535||sy<wallh));\n   assert(pixels[j*W+i]==((sx==65535||sy==65535)?wallcolor():im[sy*wallw+sx]));\n  }\n }\n wallimage=0;wallmode=0;puts("terminal font metrics, 9-pixel raster and four wallpaper modes: PASS");\n}\nstatic void config_test(void){\n reset();char a[]="wallpaper = navy",b[]="gap=6",d[]="master=65",e[]="scale=auto",f[]="resolution=1920x1080",bad[]="gap=99";\n assert(configline(a)==0&&wallpaper==3);assert(configline(b)==0&&gap==6);assert(configline(d)==0&&ratio==65);\n assert(configline(e)==0&&configline(f)==0&&configline(bad)<0);char *av[]={"wm"};assert(options(1,av)==0&&scale==2&&W==1920);\n char cfg0[]="resolution = 640x480";assert(configline(cfg0)==0);char cfg1[]="scale = auto";assert(configline(cfg1)==0);char cfg2[]="font.ui = bunix";assert(configline(cfg2)==0);char cfg3[]="font.terminal = console";assert(configline(cfg3)==0);char cfg4[]="gap = 2";assert(configline(cfg4)==0);char cfg5[]="master = 55";assert(configline(cfg5)==0);char cfg6[]="wallpaper = black";assert(configline(cfg6)==0);puts("config parser, defaults and bounds: PASS");\n}\n\nstatic void wallpaper_test(void){\n reset();char a[]="wallpaper = #123456 # comment",b[]="color.text = #efcabc",bad[]="color.text = #qqqqqq",p[]="wallpaper = /home/w.ppm";\n assert(configline(a)==0&&wallpaper==8&&palette.rgb[16][0]==0x12&&palette.rgb[16][2]==0x56);\n assert(configline(b)==0&&palette.rgb[1][0]==0xef&&palette.rgb[1][2]==0xbc);\n assert(configline(bad)<0&&palette.rgb[1][0]==0xef);\n assert(configline(p)==0&&eq(wallpath,"/home/w.ppm"));\n static uchar sample[]={32,33,34,35,36,37};wallimage=sample;wallw=3;wallh=2;\n for(int i=0;i<W;i++)wallx[i]=i*wallw/W;\n background(0,0,W,H-BAR);assert(pixels[0]==32&&pixels[W-1]==34&&pixels[(H-BAR-1)*W]==35);\n dirty=1;draw(0);\n for(int j=0;j<100;j++){mx=(j*67)%W;my=(j*39)%(H-BAR);pointerdirty=1;draw(0);comparefull();}\n wallimage=0;palettechanged=0;puts("custom RGB palette, image scaling and 100 cursor damage transitions: PASS");\n}\nstatic void bounds(void){\n for(int i=0;i<WINDOWS;i++)if(windows[i].pid&&windows[i].slot.w){\n  assert(fits(windows[i].slot));for(int j=0;j<i;j++)if(windows[j].pid)assert(!overlap(windows[i].slot,windows[j].slot));\n }\n}\nstatic int same(struct rect a,struct rect b){return a.x==b.x&&a.y==b.y&&a.w==b.w&&a.h==b.h;}\nstatic void resize_test(void){\n reset();char*av[]={"wm","-r","1920x1080","-s","2"};assert(options(5,av)==0);\n for(int i=0;i<WINDOWS;i++){windows[i]=(struct window){.pid=i+1,.lines=history+i*HISTORY*COLS};order[i]=i;for(int j=0;j<HISTORY*COLS;j++)windows[i].lines[j]=0;}\n count=4;focus=0;resettiles();int w=windows[0].w;\n assert(shortcut(KEY_WM_RESIZE_RIGHT)&&windows[0].w>w);shortcut(KEY_WM_RESIZE_LEFT);assert(windows[0].w==w);bounds();\n focus=1;int h=windows[1].h;shortcut(KEY_WM_RESIZE_DOWN);assert(windows[1].h>h);\n for(int j=0;j<150;j++)shortcut(KEY_WM_RESIZE_DOWN);bounds();\n resettiles();focus=0;struct rect a=windows[0].slot,b=windows[1].slot;\n struct rect slots[WINDOWS];for(int j=0;j<WINDOWS;j++)slots[j]=windows[j].slot;\n dirty=1;draw(0);shortcut(KEY_WM_FLOAT);assert(windows[0].floating);\n for(int j=0;j<WINDOWS;j++)assert(same(slots[j],windows[j].slot));\n assert(windows[1].x==b.x&&windows[1].y==b.y);draw(0);comparefull();\n struct window*q=windows;mx=q->x+10;my=q->y+10;pointerdirty=1;draw(0);assert(update.count==2);comparefull();\n mx++;pointerdirty=1;draw(0);assert(update.count==2);comparefull();int x=q->x,y=q->y;\n mouse((struct mouse_event){0,0,MOUSE_SUPER|1});mouse((struct mouse_event){50,30,MOUSE_SUPER});assert(q->x==x+50&&q->y==y+30);draw(0);comparefull();\n mx=q->x+10;my=q->y+10;w=q->w;h=q->h;\n mouse((struct mouse_event){0,0,MOUSE_SUPER|2});mouse((struct mouse_event){30,40,MOUSE_SUPER});assert(q->w==w+30&&q->h==h+40);draw(0);comparefull();\n output(windows+1,\'X\');changed=1u<<1;draw(0);comparefull();\n shortcut(KEY_WM_FLOAT);assert(!q->floating&&same(q->slot,a)&&q->x==a.x&&q->w==a.w);draw(0);comparefull();\n // Independent tile shrink, movement into free space, directional swap.\n focus=0;assert(resize_axis(0,-U(32),0));x=q->x;assert(move_tile(0,U(12),0)&&q->x==x+U(12));bounds();draw(0);comparefull();\n resettiles();focus=0;mx=q->x+10;my=q->y+10;mouse((struct mouse_event){0,0,MOUSE_SUPER|1});assert(drag==0);\n int tx=windows[1].x+10,ty=windows[1].y+10;mouse((struct mouse_event){tx-mx,ty-my,MOUSE_SUPER});assert(drag<0&&order[1]==0);bounds();draw(0);comparefull();\n // App rendering stays bounded; animation and pointer updates match full frames.\n windows[0].kind=1;windows[1].kind=2;dirty=1;draw(0);\n for(int j=0;j<64;j++){phase=j;mx=(j*37)%W;my=(j*23)%H;changed=3;pointerdirty=1;draw(0);comparefull();}\n focus=0;shortcut(KEY_WM_FLOAT);draw(0);comparefull();\n for(int j=0;j<20;j++){phase=j;changed=3;draw(0);comparefull();}\n puts("stable slots, independent resize/move, mixed windows, orbit/beacon and partial frame coherence: PASS");\n}\n\nstatic void tools_test(void){\n reset();char*av[]={"wm","-r","1920x1080","-s","2","-a","orbit"};assert(options(7,av)==0&&startup==1);\n dirty=1;assert(newtool(1)==0&&newtool(2)==0&&count==2);bounds();\n assert(windows[0].kind==1&&windows[1].kind==2&&focus==1);draw(0);\n shortcut(KEY_WM_FLOAT);draw(0);struct rect a=windows[0].slot,b=windows[1].slot;\n assert(newtool(1)==0&&count==3);bounds();assert(same(windows[1].slot,b)||same(windows[0].slot,a));draw(0);\n retire(2,1);retire(1,1);retire(0,1);assert(!count&&!layoutlocked&&focus<0);draw(0);\n puts("native tool lifecycle, slot reuse, no pipe or process allocation: PASS");\n}\nint main(void){\n char*m[]={"640x480","1024x768","1280x720","1920x1080"};int w[]={640,1024,1280,1920},h[]={480,768,720,1080};\n for(int i=0;i<4;i++)for(int j=1;j<=3;j++){char z[]={(char)(\'0\'+j),0};testmode(m[i],w[i],h[i],z,(w[i]/j>=320&&h[i]/j>=200)?j:0);}\n for(int i=0;i<4;i++)testmode(m[i],w[i],h[i],"auto",w[i]>=1280?2:1);\n damage_test();config_test();resize_test();tools_test();wallpaper_test();return 0;\n}\n'
# Exercise the historical scrollback bug: repeated backspaces must never move
# behind the oldest retained ring row, and clear must discard all lengths.
WM=WM.replace('int main(void){', r"""
/* Exact guest title assertion, using indexed framebuffer colors. */
static int titlephrase(int x,int y,const char*s,int ink){
 for(int i=0;s[i];i++)for(int row=0;row<7;row++)for(int col=0;col<5;col++){
  int bit=(_binary_build_font_start[(s[i]-32)*16+1+2*row]>>(6-col))&1;
  if((pixels[(y+row)*W+x+i*6+col]==ink)!=bit)return 0;
 }
 return 1;
}
static void swap_cursor_test(void){
 reset();notice=0;running=1;changed=fullwindow=0;pointerdirty=savedcursor=0;
 for(int i=0;i<2;i++){
  windows[i]=(struct window){.pid=i+1,.lines=history+i*HISTORY*COLS};order[i]=i;
 }
 count=2;focus=1;resettiles();assert(windows[1].x==353);
 mx=370;my=7;dirty=1;draw(0);
 assert(shortcut(KEY_WM_LEFT));draw(0);
 assert(focus==1&&windows[1].x==2&&windows[0].x==353);
 assert(titlephrase(6,5,"msh 2",BLACK));
 /* The original guest assertion fails with the cursor over msh 1. */
 assert(!titlephrase(357,5,"msh 1",TEXT));
 mx=370;my=40;pointerdirty=1;draw(0);
 assert(titlephrase(6,5,"msh 2",BLACK)&&titlephrase(357,5,"msh 1",TEXT));
 comparefull();
 assert(shortcut(KEY_WM_RIGHT));draw(0);
 assert(focus==1&&windows[1].x==353&&windows[0].x==2);
 assert(titlephrase(357,5,"msh 2",BLACK)&&titlephrase(6,5,"msh 1",TEXT));
 comparefull();
 puts("640x480 tile identity swap, cursor occlusion and restored glyphs: PASS");
}
static void history_test(void){
 reset();struct window*q=windows;q->lines=history;
 for(int i=0;i<100;i++){output(q,'x');output(q,'\n');}
 assert(q->firstrow==37&&q->row==100);
 for(int i=0;i<300;i++)output(q,8);
 assert(q->row==37&&q->firstrow==37);
 output(q,12);assert(q->row==0&&q->firstrow==0&&q->col==0);
 for(int i=0;i<HISTORY;i++)assert(q->length[i]==0);
 puts("scrollback wrap, bounded backspace and clear: PASS");
}
static void float_gap_test(void){
 reset();char*av[]={"wm","-r","640x480","-s","1"};assert(options(5,av)==0);
 for(int i=0;i<2;i++){windows[i]=(struct window){.pid=i+1,.lines=history+i*HISTORY*COLS};order[i]=i;}
 count=2;focus=0;resettiles();assert(shortcut(KEY_WM_FLOAT)&&windows[0].floating);
 struct window*q=windows;
 for(int j=0;j<80;j++)movewin(KEY_WM_LEFT);assert(q->x==GAP);
 for(int j=0;j<80;j++)movewin(KEY_WM_UP);assert(q->y==GAP);
 for(int j=0;j<80;j++)movewin(KEY_WM_RIGHT);assert(q->x+q->w==W-GAP);
 for(int j=0;j<80;j++)movewin(KEY_WM_DOWN);assert(q->y+q->h==H-BAR-GAP);
 shortcut(KEY_WM_RESIZE_RIGHT);shortcut(KEY_WM_RESIZE_DOWN);
 assert(q->x+q->w<=W-GAP&&q->y+q->h<=H-BAR-GAP);
 mx=q->x+10;my=q->y+10;buttons=0;
 mouse((struct mouse_event){0,0,MOUSE_SUPER|1});
 mouse((struct mouse_event){-1000,-1000,MOUSE_SUPER});
 mouse((struct mouse_event){0,0,0});
 assert(q->x==GAP&&q->y==GAP);
 mx=q->x+10;my=q->y+10;
 mouse((struct mouse_event){0,0,MOUSE_SUPER|2});
 mouse((struct mouse_event){1000,1000,MOUSE_SUPER});
 mouse((struct mouse_event){0,0,0});
 assert(q->x+q->w==W-GAP&&q->y+q->h==H-BAR-GAP);
 char g[]="gap=10";assert(configline(g)==0);
 q->fx=-100;q->fy=-100;q->fw=W;q->fh=H;fitfloat(q);
 assert(q->fx==GAP&&q->fy==GAP&&q->fw==W-2*GAP&&q->fh==H-BAR-2*GAP);
 puts("floating msh gap on move and resize: PASS");
}
int main(void){
""").replace('damage_test();config_test();resize_test();tools_test();','damage_test();config_test();resize_test();tools_test();float_gap_test();history_test();swap_cursor_test();')

DISPLAY = '#include <assert.h>\n#include <stdio.h>\n#include <string.h>\n#include <stdint.h>\n#include "abi.h"\nstatic uint width=1920,height=1080,framebytes=1920*1080;\nstatic int flip=1,front;\nstatic unsigned char vram[1920*1080*2],image[1920*1080];\nstatic uint copied,offset,flips;\nstatic void vbe(int i,int v){assert(i==9);offset=v;flips++;}\nstatic uint vberead(int i){assert(i==9);return offset;}\nstatic void copyspan(const char*s,uint off,uint left,int*bank){(void)bank;assert(off+left<=sizeof(vram));memcpy(vram+off,s,left);copied+=left;}\nstatic void displayinput(void){}\n@PRESENT@\nint main(void){\n struct fbrect all={0,0,width,height};memset(image,1,sizeof(image));\n assert(present((char*)image,&all,1)==0);assert(!memcmp(vram+front*framebytes,image,framebytes));\n assert(flips==1);\n for(int n=0;n<1000;n++){\n  struct fbrect r[2]={{(n*19)%1800,(n*17)%1000,24,36},{(n*31)%1800,(n*23)%1000,24,36}};\n  for(int i=0;i<2;i++)for(uint j=0;j<r[i].h;j++)memset(image+(r[i].y+j)*width+r[i].x,n+i,r[i].w);\n  copied=0;assert(present((char*)image,r,2)==0);assert(!memcmp(vram+front*framebytes,image,framebytes));\n  assert(copied<=2*24*36&&flips==1);\n  if(n==499){assert(present((char*)image,&all,1)==0);assert(flips==2);flips=1;assert(!memcmp(vram+front*framebytes,image,framebytes));}\n }\n puts("1000 double-buffer damage transitions: PASS");\n}\n'
# NT tests are registered after the existing C source transformations.
import re as _nt_re
_nt_call = r'\bdamage_test\s*\(\s*\)\s*;'
WM, _nt_count = _nt_re.subn(_nt_call, lambda m: 'nt_ui_test();font_modes_test();'+m.group(0), WM)
if _nt_count != 1:
    raise RuntimeError('Expected exactly one damage_test invocation in generated C')
WM = WM.replace('static void config_test(void){', '''static void bindings_test(void){
 reset();for(int i=0;i<BIND_COUNT;i++)bindings[i]=(struct binding){0};defaultbindings();
 char remap[]="bind.super+q = float",dup[]="bind.super+q = close",bad[]="bind.alt+x = close",app[]="bind.super+shift+x = launch:/bin/less";
 assert(configline(remap)==0&&configline(dup)<0&&configline(bad)<0&&configline(app)==0);
 for(int i=0;i<2;i++){windows[i]=(struct window){.pid=i+1,.lines=history+i*HISTORY*COLS};order[i]=i;}count=2;focus=0;resettiles();
 assert(shortcut(KEY_WM_BIND_BASE+16)&&windows[0].floating);
 int found=0;for(int i=0;i<BIND_COUNT;i++)if(bindings[i].key==KEY_WM_BIND_BASE+60)found=bindings[i].action==BA_LAUNCH&&eq(bindings[i].program,"/bin/less");
 assert(found);puts("configurable keybindings, validation, override and application actions: PASS");
}
static void config_test(void){''')
WM, _bind_count = _nt_re.subn(r'damage_test\s*\(\s*\)\s*;', 'bindings_test();damage_test();', WM, count=1)
if _bind_count != 1:
    raise RuntimeError('Expected one WM test entry point')

WM = WM.replace('bindings_test();damage_test();', 'bindings_test();terminal_escape_test();damage_test();')
WM = WM.replace('int main(void){', r"""
static void terminal_escape_test(void){
 reset();
 struct window*q=windows;
 q->pid=1;q->w=320;q->h=240;q->lines=history;
 for(int i=0;i<HISTORY;i++)q->length[i]=0;
 q->row=q->col=q->firstrow=q->scroll=0;
 const char*old="OLD";while(*old)output(q,*old++);
 for(int k=0;k<5;k++){output(q,'A'+k);output(q,'\n');}
 const char*clr="\033[2J\033[H";
 while(*clr)output(q,*clr++);
 assert(q->row==0&&q->col==0&&q->firstrow==0&&q->scroll==0&&q->escstate==0);
 for(int i=0;i<HISTORY;i++)assert(q->length[i]==0);
 clr="\033[2J\033[H";while(*clr)output(q,*clr++);
 assert(q->row==0&&q->col==0);
 const char*prompt="# ";while(*prompt)output(q,*prompt++);
 assert(q->length[0]==2&&line(q,0)[0]=='#'&&line(q,0)[1]==' ');
 for(int k=0;k<10;k++){output(q,'a'+k);output(q,'\n');}
 const char*home="\033[5;10H";while(*home)output(q,*home++);
 assert(q->row==4&&q->col==9&&q->length[4]==9);
 q->col=3;
 const char*el="\033[K";while(*el)output(q,*el++);
 assert(q->length[4]==3);
 const char*sgr="\033[1;31mZ";while(*sgr)output(q,*sgr++);
 assert(q->col==4&&line(q,4)[3]=='Z');
 const char*part="\033[";while(*part)output(q,*part++);
 int before=q->col;output(q,'Q');
 assert(q->col==before);
 output(q,0xc3);output(q,0xa9);
 clr="\033[2J\033[H";while(*clr)output(q,*clr++);
 assert(q->row==0&&q->col==0);
 for(int i=0;i<HISTORY;i++)assert(q->length[i]==0);
 for(int k=0;k<HISTORY*2;k++){output(q,'x');output(q,'\n');}
 assert(q->row>=HISTORY&&q->firstrow>0);
 clr="\033[2J\033[H";while(*clr)output(q,*clr++);
 assert(q->row==0&&q->col==0&&q->firstrow==0&&q->scroll==0);
 // Cursor navigation must not truncate newer rows.
 reset();q=windows;q->pid=1;q->w=320;q->h=240;q->lines=history;
 for(int i=0;i<HISTORY;i++)q->length[i]=0;
 q->row=q->col=q->firstrow=q->bottom=q->scroll=0;
 for(int k=0;k<20;k++){output(q,'A'+k);output(q,'\n');}
 assert(q->bottom==20&&q->row==20);
 int total=visualrows(q);
 const char*up="\033[5A";while(*up)output(q,*up++);
 assert(q->row==15&&q->bottom==20&&visualrows(q)==total);
 const char*down="\033[5B";while(*down)output(q,*down++);
 assert(q->row==20);
 up="\033[2A";while(*up)output(q,*up++);down="\033[1B";while(*down)output(q,*down++);
 assert(q->row==19);
 down="\033[9B";while(*down)output(q,*down++);
 assert(q->row==20);
 up="\033[99A";while(*up)output(q,*up++);
 assert(q->row==q->firstrow);
 down="\033[99B";while(*down)output(q,*down++);
 assert(q->row==q->bottom);
 up="\033[3A";while(*up)output(q,*up++);
 ushort keep[HISTORY];for(int i=0;i<HISTORY;i++)keep[i]=q->length[i];
 output(q,'X');
 assert(q->bottom==20);
 for(int i=0;i<HISTORY;i++)if(i!=q->row%HISTORY)assert(q->length[i]==keep[i]);
 for(int k=0;k<HISTORY*2;k++){output(q,'z');output(q,'\n');}
 assert(q->firstrow>0&&q->bottom>HISTORY);
 up="\033[999A";while(*up)output(q,*up++);
 assert(q->row==q->firstrow);
 down="\033[999B";while(*down)output(q,*down++);
 assert(q->row==q->bottom);
 int b=q->bottom;output(q,'Y');output(q,'\n');
 assert(q->bottom==b+1);
 puts("terminal CSI clear, home, cursor, erase and UTF-8 state: PASS");
}
int main(void){""", 1)


WM = WM.replace('bindings_test();terminal_escape_test();damage_test();', 'bindings_test();terminal_escape_test();wheel_scroll_test();damage_test();')
WM = WM.replace('int main(void){', r"""
static void wheel_scroll_test(void){
 reset();
 for(int i=0;i<2;i++){windows[i]=(struct window){.pid=i+1,.lines=history+i*HISTORY*COLS};order[i]=i;}
 count=2;focus=0;resettiles();
 struct window*q=windows;
 for(int k=0;k<rows(q)+40;k++){output(q,'x');output(q,'\n');}
 int max=maxscroll(q);assert(max>0);
 mx=q->x+q->w/2;my=q->y+TBAR+10;
 mouse((struct mouse_event){0,0,0,1});
 assert(q->scroll==3);
 mouse((struct mouse_event){0,0,0,1});
 assert(q->scroll==6);
 mouse((struct mouse_event){0,0,0,-1});
 assert(q->scroll==3);
 for(int k=0;k<20;k++)mouse((struct mouse_event){0,0,0,-1});
 assert(q->scroll==0);
 for(int k=0;k<200;k++)mouse((struct mouse_event){0,0,0,1});
 assert(q->scroll==max);
 for(int k=0;k<200;k++)mouse((struct mouse_event){0,0,0,-1});
 assert(q->scroll==0);
 // A wheel event over a tool window or outside any window is ignored.
 windows[1].kind=2;mx=windows[1].x+windows[1].w/2;my=windows[1].y+TBAR+10;
 mouse((struct mouse_event){0,0,0,1});
 assert(q->scroll==0);
 puts("mouse wheel scrollback, clamping and return to live: PASS");
}
int main(void){""", 1)

with tempfile.TemporaryDirectory() as temp:
    tmp=Path(temp)
    font=bytes.fromhex((ROOT/'font/bunix.hex').read_text())
    src=(ROOT/'kernel/display.c').read_text()
    present=src[src.index('static void copyrect('):src.index('int displaywrite(')]
    for name,code in [('wm',WM.replace('@FONT@',','.join(map(str,font))).replace('@CONSOLE@',','.join(map(str,bytes.fromhex((ROOT/'font/sony-fixed.hex').read_text())))).replace('@UNICODE@',','.join(map(str,bytes.fromhex((ROOT/'font/unicode.hex').read_text()))))),('display',DISPLAY.replace('@PRESENT@',present))]:
        file=tmp/(name+'.c');file.write_text(code)
        exe=tmp/name
        subprocess.run(['gcc','-O2','-fno-builtin','-ffunction-sections','-fdata-sections','-Wno-pointer-to-int-cast','-I'+str(ROOT),str(file),'-Wl,--gc-sections','-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
