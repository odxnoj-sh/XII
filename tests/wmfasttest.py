#!/usr/bin/env python3
"""Host-only WM model, geometry, cursor and damage tests (no QEMU)."""
from pathlib import Path
import subprocess, tempfile
ROOT=Path(__file__).resolve().parent.parent
WM = r'''
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define main wm_main
#include "user/wm.c"
#undef main
uchar _binary_build_font_start[]={@FONT@};
uchar _binary_build_consolefont_start[]={@CONSOLE@};
uchar _binary_build_unicodefont_start[]={@UNICODE@};
uchar _binary_build_gallant_start[]={@GALLANT@};
int eq(const char*a,const char*b){while(*a&&*a==*b){a++;b++;}return *a==*b;}
int integer(const char*s){int n=0;if(!*s)return -1;while(*s){if(*s<'0'||*s>'9'||n>214748364)return -1;n=n*10+*s++-'0';}return n;}
int len(const char*s){int n=0;while(s[n])n++;return n;}
int put(int f,const char*s){(void)f;(void)s;return 0;}
void number(int f,uint v){(void)f;(void)v;}
static int memory;
void *sbrk(long n){(void)n;return memory?0:(void*)-1;}
static uchar imagefile[8+200*30];static int imagepos;
long sys(int n,syscall_arg a,syscall_arg b,syscall_arg c){
 if(n==WRITE)return (int)c;
 if(n==OPEN){imagepos=0;return 9;}
 if(n==LSEEK){imagepos=(int)b;return imagepos;}
 if(n==READ&&a==9){memcpy((void*)b,imagefile+imagepos,c);imagepos+=c;return (int)c;}
 return 0;}
static uchar framebuf[1920*1080+32];
static uint histbuf[WINDOWS*HISTORY*320];
static void reset(void){
 W=640;H=480;scale=1;COLS=106;focus=-1;count=0;state=S_IDLE;buttons=0;menurow=11;
 mx=320;my=240;pixels=framebuf+16;region=0;dirty=1;notice=0;
 clip.l=clip.t=0;clip.r=W;clip.b=H;rubberon=rubberstarted=dragbutton=0;fwdwin=-1;fwdbuttons=0;snarflen=0;wallpaper=-1;
 for(int i=0;i<WINDOWS;i++){windows[i]=(struct window){.paste=-1};order[i]=0;}
 for(int i=0;i<FRAME_BYTES;i++)pixels[i]=WHITE;
}
static void testmode(char *mode,int width,int height,char*sz,int want){
 reset();char*av[]={"wm","-r",mode,"-s",sz};
 screen=(struct fbinfo){1366,768,1366,768};memory=1;
 int rc=options(5,av);if(!rc)rc=layout();if(want==0){assert(rc==-1);return;}
 assert(rc==0&&W==width&&H==height&&scale==want&&COLS==W/CW);
 if(!strcmp(mode,"auto")){memory=0;W=0;scale=1;assert(!layout()&&W==640&&H==480);}
 printf("%s scale %s: PASS\n",mode,sz);
}
static void geometry_test(void){
 reset();
 struct rect r=fitrect((struct rect){10,20,minw()-5,minh()-5});
 assert(r.w==minw()&&r.h==minh());
 r=fitrect((struct rect){-50,-50,100,100});assert(r.x==0&&r.y==0&&r.w==100&&r.h==100);
 r=fitrect((struct rect){W-10,H-10,100,100});assert(r.x==W-100&&r.y==H-100);
 for(int i=0;i<3;i++){windows[i].pid=i+1;windows[i]=(struct window){.pid=i+1,.x=10*i,.y=10*i,.w=200,.h=150,.lines=histbuf+i*HISTORY*COLS};
  order[count++]=i;}
 focus=1;windows[1].x=100;windows[1].y=100;
 moverect(1,-1000,-1000);assert(windows[1].x==0&&windows[1].y==0);
 moverect(1,1000,1000);assert(windows[1].x==W-windows[1].w&&windows[1].y==H-windows[1].h);
 windows[1].x=100;windows[1].y=100;windows[1].w=200;windows[1].h=150;
 resizewin(1,50,0,2);assert(windows[1].w==250);
 resizewin(1,-1000,0,2);assert(windows[1].w==minw());
 resizewin(1,0,-1000,8);assert(windows[1].h==minh());
 for(int mask=1;mask<16;mask++){
  windows[1]=(struct window){.pid=2,.x=100,.y=100,.w=400,.h=300,.lines=histbuf+HISTORY*COLS};
  resizewin(1,7,5,mask);
  struct window*q=windows+1;
  assert(q->x==100+((mask&1)?7:0));
  assert(q->x+q->w==500+((mask&2)?7:0));
  assert(q->y==100+((mask&4)?5:0));
  assert(q->y+q->h==400+((mask&8)?5:0));
 }
 puts("geometry clamping, minimum size and all edge/corner resizes: PASS");
}
static void stack_test(void){
 reset();
 for(int i=0;i<3;i++){windows[i]=(struct window){.pid=i+1,.x=i*10,.y=i*10,.w=200,.h=150,.lines=histbuf+i*HISTORY*COLS};order[count++]=i;}
 selectwin(0);assert(focus==0&&order[count-1]==0);
 selectwin(2);assert(focus==2&&order[count-1]==2);
 hidewin(2);assert(windows[2].hidden&&focus!=2);
 assert(windows[2].pid>0&&windows[2].lines==histbuf+2*HISTORY*COLS);
 restorewin(2);assert(!windows[2].hidden&&focus==2);
 int pid=windows[2].pid;
 retire(2,0);assert(windows[2].pid==0&&count==2&&focus!=2);
 (void)pid;
 windows[0].hidden=1;openmenu();int hidden_items=menucount;
 retire(0,0);openmenu();assert(menucount==hidden_items-1);
 closemenu();
 puts("stacking, hide keeps the process, restore and retire: PASS");
}
static void at(int x,int y,int b){mouse((struct mouse_event){x-mx,y-my,b,0});}
static void click(int x,int y,int b){at(x,y,buttons);at(x,y,b);at(x,y,0);}
static void choosemenu(int x,int y,int b,int item){
 at(x,y,0);at(x,y,b);assert(state==(b==2?S_MENU:S_TEXTMENU));
 at(menux+U(4),menuy+U(1)+item*menurow+menurow/2,b);at(mx,my,0);
}
static void openwindow(int i,int x,int y,int w,int h){
 windows[i]=(struct window){.pid=i+1,.input=7,.output=8,.x=x,.y=y,.w=w,.h=h,.lines=histbuf+i*HISTORY*COLS,.paste=-1,.name="sh"};
 order[count++]=i;focus=i;
}
static void menu_test(void){
 reset();openwindow(0,10,10,200,150);openwindow(1,300,200,200,150);
 openmenu();assert(menucount==5&&!strcmp(menutext[0],"New")&&!strcmp(menutext[4],"Hide"));closemenu();
 choosemenu(600,20,2,OP_HIDE);assert(state==S_PICK&&focus==1);
 click(50,50,2);assert(windows[0].hidden&&!windows[1].hidden&&focus==1&&state==S_IDLE);
 openmenu();assert(menucount==6&&!strcmp(menutext[5],"sh 1"));closemenu();
 choosemenu(600,20,2,5);assert(!windows[0].hidden&&focus==0);
 choosemenu(600,20,2,OP_DELETE);
 at(350,250,2);at(600,20,2);at(600,20,0);assert(windows[1].pid&&state==S_IDLE);
 choosemenu(600,20,2,OP_DELETE);click(350,250,2);assert(!windows[1].pid&&count==1);
 choosemenu(600,20,2,OP_DELETE);click(600,20,2);assert(count==1&&state==S_IDLE);
 bindingaction(&(struct binding){.action=BA_MENU});assert(state==S_MENU);
 keymenu(KEY_DOWN);assert(menuhover==0);keymenu('\n');assert(state==S_NEW);keymenu(27);assert(state==S_IDLE);
 puts("menu picks its target window, cancel, hidden entries and keyboard use: PASS");
}
static void cursor_test(void){
 reset();mx=200;my=200;state=S_IDLE;
 savecursor();
 int black=0;
 for(int j=0;j<UNDER_H;j++)for(int i=0;i<UNDER_W;i++)if(pixels[(savedy+j)*W+savedx+i]==BLACK)black++;
 assert(black>10);
 restorecursor();
 for(int j=0;j<UNDER_H;j++)for(int i=0;i<UNDER_W;i++)pixels[(savedy+j)*W+savedx+i]=BLACK;
 savecursor();
 int white=0;
 for(int j=0;j<UNDER_H;j++)for(int i=0;i<UNDER_W;i++)if(pixels[(savedy+j)*W+savedx+i]==WHITE)white++;
 assert(white>10);
 restorecursor();
 state=S_NEW;savecursor();
 int cross=0;
 for(int j=0;j<UNDER_H;j++)for(int i=0;i<UNDER_W;i++)if(pixels[(savedy+j)*W+savedx+i]==BLACK)cross++;
 assert(cross>10);
 restorecursor();state=S_IDLE;
 puts("paw cursor visible on white and black, crosshair state and restore: PASS");
}
static void damage_test(void){
 reset();
 for(int i=0;i<4;i++){windows[i]=(struct window){.pid=i+1,.x=(i%2)*250,.y=(i/2)*200,.w=300,.h=180,.lines=histbuf+i*HISTORY*COLS};order[count++]=i;}
 dirty=1;draw(0);
 assert(update.count==1&&update.rect[0].w==(uint)W&&update.rect[0].h==(uint)H);
 static uchar copy[640*480];memcpy(copy,pixels,FRAME_BYTES);
 dirty=1;draw(0);
 assert(!memcmp(copy,pixels,FRAME_BYTES));
 puts("full redraw is deterministic and damage covers the frame: PASS");
}
static void bindings_test(void){
 reset();for(int i=0;i<BIND_COUNT;i++)bindings[i]=(struct binding){0};defaultbindings();
 char term[]="bind.super+enter = terminal",hide[]="bind.super+h = hide",bad[]="bind.alt+x = hide",dup[]="bind.super+h = close",app[]="bind.super+x = launch:/bin/ls";
 assert(configline(term)==0&&configline(hide)==0&&configline(bad)<0&&configline(dup)<0&&configline(app)==0);
 int found=0;for(int i=0;i<BIND_COUNT;i++){
  if(bindings[i].key==KEY_WM_BIND_BASE+36)assert(bindings[i].action==BA_TERM);
  if(bindings[i].key==KEY_WM_BIND_BASE+7)assert(bindings[i].action==BA_HIDE||bindings[i].action==BA_LEFT);
  if(bindings[i].key==KEY_WM_BIND_BASE+23)found=bindings[i].action==BA_LAUNCH&&eq(bindings[i].program,"/bin/ls");
 }
 assert(found);
 puts("configurable keybindings, validation and launch actions: PASS");
}
static void unicode_test(void){
 reset();fill(0,0,W,H,WHITE);
 termcell(2,2,0xff0f|WIDE,0);termcell(10,2,0xff0f|WIDE|RIGHT,0);
 int ink=0;for(int j=0;j<10;j++)for(int i=0;i<20;i++)if(pixels[j*W+i]==BLACK)ink++;
 assert(ink>0);
 reset();fill(0,0,W,H,WHITE);
 termcell(2,2,0xff0f|WIDE,0);
 for(int j=0;j<16;j++)for(int i=10;i<30;i++)assert(pixels[j*W+i]==WHITE);
 reset();fill(0,0,W,H,WHITE);
 termcell(2,2,0xe9,0);
 ink=0;for(int j=0;j<10;j++)for(int i=0;i<8;i++)if(pixels[j*W+i]==BLACK)ink++;
 assert(ink>0);
 puts("unicode wide glyph clipping and compressed bounds: PASS");
}
static void history_test(void){
 reset();struct window*q=windows;q->lines=histbuf;q->w=320;q->h=240;
 for(int i=0;i<200;i++){output(q,'x');output(q,'\n');}
 assert(q->firstrow==201-HISTORY&&q->row==200);
 for(int i=0;i<600;i++)output(q,8);
 assert(q->row==201-HISTORY&&q->firstrow==201-HISTORY);
 output(q,12);assert(q->row==0&&q->firstrow==0&&q->col==0);
 for(int i=0;i<HISTORY;i++)assert(q->length[i]==0);
 puts("scrollback wrap, bounded backspace and clear: PASS");
}
static void escape_test(void){
 reset();struct window*q=windows;q->pid=1;q->w=320;q->h=240;q->lines=histbuf;
 for(int i=0;i<HISTORY;i++)q->length[i]=0;
 q->row=q->col=q->firstrow=q->bottom=q->scroll=0;
 for(int k=0;k<20;k++){output(q,'A'+k);output(q,'\n');}
 assert(q->bottom==20&&q->row==20);
 const char*clr="\033[2J\033[H";while(*clr)output(q,*clr++);
 assert(q->row==0&&q->col==0&&q->firstrow==0&&q->scroll==0&&q->escstate==0);
 for(int i=0;i<HISTORY;i++)assert(q->length[i]==0);
 const char*prompt="# ";while(*prompt)output(q,*prompt++);
 assert(q->length[0]==2&&line(q,0)[0]=='#'&&line(q,0)[1]==' ');
 for(int k=0;k<10;k++){output(q,'a'+k);output(q,'\n');}
 const char*home="\033[5;10H";while(*home)output(q,*home++);
 output(q,'X');
 assert(q->row==4&&q->col==10&&q->length[4]==10&&line(q,4)[8]==BLANK&&line(q,4)[9]=='X');
 q->col=3;const char*el="\033[K";while(*el)output(q,*el++);assert(q->length[4]==3);
 puts("terminal CSI clear, home and erase: PASS");
}
static void state_test(void){
 reset();openwindow(0,100,100,200,150);openwindow(1,400,300,200,150);
 choosemenu(600,20,2,OP_MOVE);at(200,200,0);at(200,200,2);assert(state==S_MOVEDRAG&&focus==0);
 at(210,205,2);assert(windows[0].x==110&&windows[0].y==105);
 at(210,205,0);assert(state==S_IDLE);
 choosemenu(600,20,2,OP_RESIZE);click(200,200,2);assert(state==S_RESIZEBAND&&opwin==0);
 at(300,300,0);at(300,300,2);at(400,350,2);at(400,350,0);
 assert(windows[0].x==300&&windows[0].y==300&&windows[0].w==101&&windows[0].h==51);
 struct rect keep=geometry(0);
 choosemenu(600,20,2,OP_RESIZE);click(320,320,1);
 at(320,320,1);at(370,370,1);at(370,370,3);assert(state==S_IDLE);at(370,370,0);
 struct rect now=geometry(0);assert(!memcmp(&keep,&now,sizeof(keep)));
 at(now.x+50,now.y+now.h-1,0);at(mx,my,2);assert(state==S_MOVEDRAG);at(mx-20,my-20,2);
 assert(windows[0].x==280&&windows[0].y==280);keymenu(27);assert(windows[0].x==300&&windows[0].y==300);at(mx,my,0);
 nudge(3,1);assert(windows[0].w==113);nudge(0,0);assert(windows[0].y==288);
 at(windows[0].x+50,windows[0].y+10,0);at(mx,my,1);at(0,0,1);assert(windows[0].x==0&&windows[0].y==0);
 at(60,20,1);assert(windows[0].x==10&&windows[0].y==10);at(60,20,0);
 puts("move, sweep resize, border move, cancel and keyboard resize: PASS");
}
static void say(struct window*q,const char*s){while(*s)output(q,*s++);}
static void select_test(void){
 reset();openwindow(0,0,0,TEXTX+FRAME+U(2)+10*CW,300);
 struct window*q=windows;assert(cols(q)==10);
 say(q,"hello w\303\266rld\nab\n");
 assert(q->soft[0]&&q->length[0]==10&&q->row==3&&line(q,0)[7]==0xf6);
 draw(1);
 at(TEXTX+6*CW,TBAR+U(1)+CH/2,0);at(mx,my,1);assert(state==S_SELECT);
 at(TEXTX+CW,TBAR+U(1)+2*CH+CH/2,1);at(mx,my,0);assert(q->selected&&state==S_IDLE);
 choosemenu(TEXTX+20,TBAR+40,4,0);
 assert(snarflen==8&&!memcmp(snarf,"w\303\266rld\na",8));
 choosemenu(TEXTX+20,TBAR+40,4,1);assert(q->paste==0);
 flush(q);assert(q->paste==-1&&q->ktail==8&&!memcmp(q->keys,snarf,8));
 choosemenu(TEXTX+20,TBAR+40,4,2);assert(snarf[snarflen-1]=='\n');
 for(int i=0;i<60;i++)say(q,"line\n");
 draw(1);assert(q->total>rows(q)&&!q->scroll);
 click(FRAME+2,TBAR+3*CH,1);assert(q->scroll==3);
 click(FRAME+2,TBAR+3*CH,2);assert(q->scroll==0&&state==S_IDLE);
 at(FRAME+2,TBAR,0);at(mx,my,4);assert(state==S_SCROLL);at(mx,my,0);draw(1);assert(q->first==0);
 int first=q->first;say(q,"more\n");draw(1);assert(q->first==first);
 q->autoscroll=1;say(q,"more\n");assert(!q->scroll);
 say(q,"\033[2J\346\227\245\346\234\254");assert(q->col==4&&(line(q,0)[1]&RIGHT)&&(line(q,0)[2]&0x1fffff)==0x672c);
 say(q,"\rx\033[7my");assert(line(q,0)[0]=='x'&&(line(q,0)[1]&INVERSE)&&q->length[0]==4);
 puts("text selection, snarf, paste, send, scrollbar and wrapped cells: PASS");
}
static void image_test(void){
 reset();openwindow(0,10,10,300,200);colorcube(0);
 struct window*q=windows;
 *(uint*)imagefile=IMAGE_MAGIC;*(ushort*)(imagefile+4)=200;*(ushort*)(imagefile+6)=30;
 for(int i=0;i<200*30;i++)imagefile[8+i]=i/200;
 say(q,"\033[4mu\033[24m\033[1mb\033[22mp\n");
 assert((line(q,0)[0]&UNDERLINE)&&(line(q,0)[1]&BOLD)&&!(line(q,0)[2]&(BOLD|UNDERLINE)));
 say(q,"\033]image;10;50;/tmp/i\007ok");
 assert(q->imagecount==1&&q->images[0].row==1&&q->images[0].skip==10&&q->col==2);
 draw(1);
 int x=q->x+TEXTX,y=q->y+TBAR+U(1)+CH;
 for(int j=0;j<20;j++)assert(pixels[(y+j)*W+x+100]==CUBE+10+j);
 assert(pixels[(y+20)*W+x+100]==WHITE);
 say(q,"\033]image;0;1;relative\007\033]other;text\007");assert(q->imagecount==1&&q->escstate==0);
 q->khead=q->ktail=0;say(q,"\033[16t");q->keys[q->ktail]=0;assert(eq(q->keys,"\033[6;18;8t"));
 for(int i=0;i<200;i++)output(q,']');
 say(q,"\033]");for(int i=0;i<200;i++)output(q,'x');assert(q->escstate==0);
 say(q,"\033[2J");assert(!q->imagecount);
 palette.rgb[100][0]=255;palette.rgb[100][1]=palette.rgb[100][2]=0;colorcube(1);assert(cube[180]==100||palette.rgb[cube[180]][0]==255);
 puts("bold, underline, inline images, clipping and malformed sequences: PASS");
}
static void overlap_test(void){
 reset();openwindow(0,50,50,300,200);openwindow(1,150,100,300,200);
 draw(1);static uchar before[640*480];memcpy(before,pixels,FRAME_BYTES);
 say(windows,"hidden behind\n");changed=1;draw(1);
 int differ=0;
 for(int y=0;y<H;y++)for(int x=0;x<W;x++)if(pixels[y*W+x]!=before[y*W+x]){differ++;assert(x<150||y<100);}
 assert(differ);
 at(500,20,0);draw(1);assert(update.count==2&&update.rect[0].w<=UNDER_W);
 puts("background output stays behind upper windows and pointer damage is small: PASS");
}
static void wallpaper_test(void){
 reset();wallimage=0;static ushort axis[640+480];wallx=axis;wally=axis+640;
 assert(setwall("black")==0&&wallcolor()==8);
 assert(setwall("navy")==0&&wallpaper==3);
 background(0,0,8,8);
 assert(pixels[0]==11);
 assert(setwall("#112233")==0&&wallpaper==8);
 assert(palette.rgb[16][0]==0x11&&palette.rgb[16][1]==0x22&&palette.rgb[16][2]==0x33);
 assert(setwall("bogus")<0);
 reset();wallmode=0;wallw=4;wallh=2;
 static uchar img[8]={1,2,3,4,5,6,7,8};
 wallimage=img;wallgeometry();
 background(0,0,W,H);
 assert(pixels[0]==1&&pixels[W-1]==4);
 wallimage=0;
 puts("wallpaper color selection, palette and image sampling: PASS");
}
static void drained(struct window*q,char*out,int cap){
 int n=0;
 while(q->khead!=q->ktail&&n<cap-1){out[n++]=q->keys[q->khead];q->khead=(q->khead+1)%KEYQ;}
 out[n]=0;
}
static void client_test(void){
 reset();
 struct window*q=windows;
 q->pid=1;q->input=7;q->output=8;q->x=100;q->y=100;q->w=400;q->h=300;q->lines=histbuf;
 order[count++]=0;focus=0;
 const char*inv="\033[7mAB\033[27mC";
 while(*inv)output(q,*inv++);
 assert(line(q,0)[0]&INVERSE);
 assert(line(q,0)[1]&INVERSE);
 assert(!(line(q,0)[2]&INVERSE));
 char seq[128];
 q->khead=q->ktail=0;
 const char*size="\033[18t";
 while(*size)output(q,*size++);
 assert(q->sizereport==1);
 drained(q,seq,sizeof(seq));
 assert(eq(seq,"\033[8;15;48t"));
 q->mousemode=3;q->rawmode=1;
 mx=q->x+TEXTX+3*CW;my=q->y+TBAR+U(1)+2*CH;
 buttons=0;state=S_IDLE;
 mouse((struct mouse_event){0,0,1,0});
 drained(q,seq,sizeof(seq));
 assert(eq(seq,"\033[<0;4;3M"));
 mouse((struct mouse_event){0,0,0,0});
 drained(q,seq,sizeof(seq));
 assert(eq(seq,"\033[<0;4;3m"));
 puts("client size reports, SGR attributes and mouse forwarding: PASS");
}
static int inkcolumns(int x,int y,int w,int h){
 int bits=0;for(int j=0;j<h;j++)for(int i=0;i<w;i++)if(pixels[(y+j)*W+x+i]==BLACK)bits|=1<<i;
 return bits;
}
static void gallant_test(void){
 reset();
 char term[]="font.terminal = gallant",ui[]="font.ui = gallant";
 assert(!configline(term)&&!configline(ui)&&!loadfont()&&!loadui());
 assert(CW==12&&CH==22&&TBAR==26&&textw("ab")==24);
 int n=mxu_count(_binary_build_unicodefont_start);
 assert(sizeof(_binary_build_gallant_start)==(95+2*n)*44u);
 for(int i=0;i<n;i++){
  const struct mxuglyph*g=mxu_entry(_binary_build_unicodefont_start,i);
  reset();termcell(100,100,g->cp|(g->cells==2?WIDE:0),0);
  if(g->cells==2)termcell(112,100,g->cp|WIDE|RIGHT,0);
  assert(inkcolumns(100,100,24,22)&&!inkcolumns(90,100,10,22)&&(g->cells==2||!inkcolumns(112,100,12,22)));
 }
 reset();termcell(100,100,'A',0);assert(inkcolumns(100,103,12,1)==0x60&&!inkcolumns(100,100,12,3)&&!inkcolumns(100,117,12,5));
 reset();termcell(100,100,0xfe59|WIDE,0);assert(inkcolumns(100,100,24,22)==0x70);
 reset();struct rect r;cascaderect(&r);assert(r.w==W*3/5*12/8&&r.h==H*3/5*22/18);
 assert(!fontselect("console"));uifont=3;uiw=8;uih=16;termexplicit=uiexplicit=0;
 puts("Sun Gallant cells, extension glyphs, titles and window size: PASS");
}
int main(void){
 testmode("640x480",640,480,"1",1);
 testmode("1024x768",1024,768,"auto",1);
 testmode("1280x720",1280,720,"2",2);
 testmode("1920x1080",1920,1080,"3",3);
 testmode("auto",1366,768,"auto",1);
 testmode("1360x768",1360,768,"auto",1);
 testmode("3840x2160",3840,2160,"auto",3);
 testmode("320x200",320,200,"1",1);
 testmode("640x",0,0,"1",0);
 testmode("640x480x8",0,0,"1",0);
 testmode("319x200",0,0,"1",0);
 testmode("640x480",0,0,"3",0);
 testmode("640x480",0,0,"9",0);
 geometry_test();stack_test();menu_test();state_test();select_test();image_test();overlap_test();cursor_test();damage_test();bindings_test();unicode_test();gallant_test();history_test();escape_test();client_test();wallpaper_test();
 return 0;
}
'''
if __name__=='__main__':
    with tempfile.TemporaryDirectory() as t:
        tmp=Path(t)
        font=bytes.fromhex((ROOT/'font/bunix.hex').read_text())
        console=bytes.fromhex((ROOT/'font/sony-fixed.hex').read_text())
        unicode=bytes.fromhex((ROOT/'font/unicode.hex').read_text())
        gallant=bytes.fromhex((ROOT/'font/gallant.hex').read_text())
        code=(WM.replace('@FONT@',','.join(map(str,font)))
                .replace('@CONSOLE@',','.join(map(str,console)))
                .replace('@UNICODE@',','.join(map(str,unicode)))
                .replace('@GALLANT@',','.join(map(str,gallant))))
        src=tmp/'wm.c';src.write_text(code)
        exe=tmp/'wmtest'
        subprocess.run(['gcc','-O2','-fsanitize=address,undefined','-DXII_AMD64','-fno-builtin','-ffunction-sections','-fdata-sections',
                        '-Wno-pointer-to-int-cast','-Wno-int-to-pointer-cast','-I'+str(ROOT),str(src),
                        '-Wl,--gc-sections','-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
