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
int eq(const char*a,const char*b){while(*a&&*a==*b){a++;b++;}return *a==*b;}
int integer(const char*s){int n=0;if(!*s)return -1;while(*s){if(*s<'0'||*s>'9'||n>214748364)return -1;n=n*10+*s++-'0';}return n;}
int len(const char*s){int n=0;while(s[n])n++;return n;}
int put(int f,const char*s){(void)f;(void)s;return 0;}
void number(int f,uint v){(void)f;(void)v;}
static char testheap[WINDOWS*MAXROWS*LINEW];
static int testheapused;
void *sbrk(int n){if(n>0&&testheapused+n<=(int)sizeof(testheap)){void*p=testheap+testheapused;testheapused+=n;return p;}return (void*)-1;}
char **env;
int sys(int n,uint a,uint b,uint c){(void)a;(void)b;if(n==WRITE)return (int)c;return 0;}
static uchar framebuf[1920*1080+32];
static char histbuf[WINDOWS*HISTORY*TERMW];
static char filebuf[MAXROWS*LINEW];
static void reset(void){
 W=640;H=480;scale=1;COLS=106;focus=-1;count=0;state=S_IDLE;buttons=0;menurow=11;
 mx=320;my=240;pixels=framebuf+16;history=histbuf;region=0;dirty=1;notice=0;
 frameheap=0;nfilefree=0;testheapused=0;
 snarf_len=0;searchbuf[0]=0;seldrag=0;selwin=-1;seltag=0;
 for(int i=0;i<WINDOWS;i++){windows[i]=(struct window){0};order[i]=0;}
 for(int i=0;i<FRAME_BYTES;i++)pixels[i]=WHITE;
}
static void testmode(char *mode,int width,int height,char*sz,int want){
 reset();char*av[]={"wm","-r",mode,"-s",sz};
 int rc=options(5,av);if(want==0){assert(rc==-1);return;}
 assert(rc==0&&W==width&&H==height&&scale==want&&COLS==W/CW);
 printf("%s scale %s: PASS\n",mode,sz);
}
static void geometry_test(void){
 reset();
 struct rect r=fitrect((struct rect){10,20,minw()-5,minh()-5});
 assert(r.w==minw()&&r.h==minh());
 r=fitrect((struct rect){-50,-50,100,100});assert(r.x==0&&r.y==0&&r.w==100&&r.h==100);
 r=fitrect((struct rect){W-10,H-10,100,100});assert(r.x==W-100&&r.y==H-100);
 for(int i=0;i<3;i++){windows[i].pid=i+1;windows[i]=(struct window){.pid=i+1,.x=10*i,.y=10*i,.w=200,.h=150,.lines=history+i*HISTORY*TERMW};
  order[count++]=i;}
 focus=1;windows[1].x=100;windows[1].y=100;
 moverect(1,-1000,-1000);assert(windows[1].x==0&&windows[1].y==0);
 moverect(1,1000,1000);assert(windows[1].x==W-windows[1].w&&windows[1].y==H-windows[1].h);
 windows[1].x=100;windows[1].y=100;windows[1].w=200;windows[1].h=150;
 resizewin(1,50,0,2);assert(windows[1].w==250);
 resizewin(1,-1000,0,2);assert(windows[1].w==minw());
 resizewin(1,0,-1000,8);assert(windows[1].h==minh());
 for(int mask=1;mask<16;mask++){
  windows[1]=(struct window){.pid=2,.x=100,.y=100,.w=400,.h=300,.lines=history+HISTORY*TERMW};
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
 for(int i=0;i<3;i++){windows[i]=(struct window){.pid=i+1,.x=i*10,.y=i*10,.w=200,.h=150,.lines=history+i*HISTORY*TERMW};order[count++]=i;}
 selectwin(0);assert(focus==0&&order[count-1]==0);
 selectwin(2);assert(focus==2&&order[count-1]==2);
 hidewin(2);assert(windows[2].hidden&&focus!=2);
 assert(windows[2].pid>0&&windows[2].lines==history+2*HISTORY*TERMW);
 restorewin(2);assert(!windows[2].hidden&&focus==2);
 int pid=windows[2].pid;
 retire(2,0);assert(windows[2].pid==0&&count==2&&focus!=2);
 (void)pid;
 windows[0].hidden=1;openmenu();int hidden_items=menucount;
 retire(0,0);openmenu();assert(menucount==hidden_items-1);
 closemenu();
 puts("stacking, hide keeps the process, restore and retire: PASS");
}
static void menu_test(void){
 reset();
 openmenu();assert(state==S_MENU&&menucount==5);
 assert(!strcmp(menutext[0],"New")&&!strcmp(menutext[4],"Hide"));
 menuaction(0);assert(state==S_NEW);
 closemenu();
 windows[0]=(struct window){.pid=1,.x=10,.y=10,.w=200,.h=150,.lines=history};
 order[count++]=0;focus=0;
 openmenu();assert(menucount==5);
 windows[0].hidden=1;
 openmenu();assert(menucount==6&&!strcmp(menutext[5],"xsh 1"));
 menuaction(5);assert(!windows[0].hidden&&focus==0);
 openmenu();menuaction(4);assert(windows[0].hidden&&focus<0);
 puts("menu items, hidden entries and operations: PASS");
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
 for(int i=0;i<4;i++){windows[i]=(struct window){.pid=i+1,.x=(i%2)*250,.y=(i/2)*200,.w=300,.h=180,.lines=history+i*HISTORY*TERMW};order[count++]=i;}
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
 termglyph_cp(2,2,0xff0f,2,BLACK);
 int ink=0;for(int j=0;j<10;j++)for(int i=0;i<20;i++)if(pixels[j*W+i]==BLACK)ink++;
 assert(ink>0);
 reset();fill(0,0,W,H,WHITE);
 termglyph_cp(2,2,0xff0f,1,BLACK);
 for(int j=0;j<16;j++)for(int i=10;i<30;i++)assert(pixels[j*W+i]==WHITE);
 reset();fill(0,0,W,H,WHITE);
 termglyph_cp(2,2,0xe9,1,BLACK);
 ink=0;for(int j=0;j<10;j++)for(int i=0;i<8;i++)if(pixels[j*W+i]==BLACK)ink++;
 assert(ink>0);
 puts("unicode wide glyph clipping and compressed bounds: PASS");
}
static void history_test(void){
 reset();struct window*q=windows;q->lines=history;q->w=320;q->h=240;
 for(int i=0;i<100;i++){output(q,'x');output(q,'\n');}
 assert(q->firstrow==37&&q->row==100);
 for(int i=0;i<300;i++)output(q,8);
 assert(q->row==37&&q->firstrow==37);
 output(q,12);assert(q->row==0&&q->firstrow==0&&q->col==0);
 for(int i=0;i<HISTORY;i++)assert(q->length[i]==0);
 puts("scrollback wrap, bounded backspace and clear: PASS");
}
static void escape_test(void){
 reset();struct window*q=windows;q->pid=1;q->w=320;q->h=240;q->lines=history;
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
 assert(q->row==4&&q->col==9&&q->length[4]==9);
 q->col=3;const char*el="\033[K";while(*el)output(q,*el++);assert(q->length[4]==3);
 puts("terminal CSI clear, home and erase: PASS");
}
static void state_test(void){
 reset();
 windows[0]=(struct window){.pid=1,.x=100,.y=100,.w=200,.h=150,.lines=history};
 order[count++]=0;focus=0;
 openmenu();menuaction(2);assert(state==S_MOVEWAIT);
 mx=200;my=200;buttons=0;
 mouse((struct mouse_event){0,0,1,0});
 assert(state==S_MOVEDRAG);
 mouse((struct mouse_event){10,5,1,0});
 assert(windows[0].x==110&&windows[0].y==105);
 mouse((struct mouse_event){0,0,0,0});
 assert(state==S_IDLE);
 openmenu();menuaction(1);assert(state==S_RESIZEBAND);
 mx=300;my=300;
 mouse((struct mouse_event){0,0,1,0});
 mouse((struct mouse_event){100,80,1,0});
 mouse((struct mouse_event){0,0,0,0});
 assert(windows[0].x==300&&windows[0].y==300&&windows[0].w==101&&windows[0].h==81);
 struct window keep=windows[0];
 openmenu();menuaction(1);mx=320;my=320;
 mouse((struct mouse_event){0,0,1,0});
 mouse((struct mouse_event){50,50,1,0});
 mouse((struct mouse_event){0,0,2,0});
 assert(state==S_IDLE);
 assert(windows[0].x==keep.x&&windows[0].y==keep.y&&windows[0].w==keep.w&&windows[0].h==keep.h);
 puts("state machine: menu move, rectangle resize and cancel: PASS");
}
static void acme_test(void){
 reset();
 assert(row_cells("a\tb",3)==9);
 assert(row_cell_of_byte("a\tb",3,2)==8);
 assert(row_byte_at_cell("a\tb",3,4)==1);
 assert(row_cellend("a\tb",3,2)==2);

 reset();
 newout("a","/",-1,0);newout("b","/",-1,0);
 assert(windows[0].lines==history&&windows[1].lines==history+HISTORY*TERMW);
 assert(line(&windows[1],1)==windows[1].lines+TERMW);
 output(&windows[1],'x');
 assert(rowlen(&windows[1],0)==1&&line(&windows[1],0)[0]=='x');
 reset();
 int i=0;struct window*q=windows+i;
 q->used=1;q->kind=W_FILE;q->input=q->output=-1;q->lines=filebuf;
 q->x=10;q->y=10;q->w=400;q->h=300;
 copystr(q->name,sizeof(q->name),"/tmp/t");dirname_of(q->name,q->dir,sizeof(q->dir));buildtag(q);
 order[count++]=i;selectwin(i);
 q->fnrows=1;q->length[0]=0;
 assert(edit_insert(q,0,0,"abc\ndef",7));
 assert(q->fnrows==2&&rowlen(q,0)==3&&rowlen(q,1)==3);
 assert(!memcmp(line(q,0),"abc",3)&&!memcmp(line(q,1),"def",3));
 hist_clear(q);q->modified=0;setpos(q,0,0);
 q->hassel=1;q->sr=0;q->sc=1;q->er=1;q->ec=2;
 cut_selection(q,i);
 assert(snarf_len==5&&!memcmp(snarf,"bc\nde",5));
 assert(q->fnrows==1&&rowlen(q,0)==2&&!memcmp(line(q,0),"af",2));
 paste_clipboard(q,i);
 assert(q->fnrows==2&&!memcmp(line(q,0),"abc",3)&&!memcmp(line(q,1),"def",3));
 hist_clear(q);q->modified=0;setpos(q,0,0);
 assert(edit_insert(q,0,0,"X",1));
 do_undo(q);
 assert(q->fnrows==2&&rowlen(q,0)==3&&rowlen(q,1)==3&&!memcmp(line(q,0),"abc",3)&&!memcmp(line(q,1),"def",3));
 do_redo(q);
 assert(q->fnrows==2&&rowlen(q,0)==4&&!memcmp(line(q,0),"Xabc",4));
 do_undo(q);
 assert(q->fnrows==2&&rowlen(q,0)==3&&!memcmp(line(q,0),"abc",3)&&!memcmp(line(q,1),"def",3));
 hist_clear(q);
 char full[PATHW+80];int flen=tagtext(q,i,full,sizeof(full));
 int cutpos=-1;for(int k=0;k+3<=flen;k++)if(!memcmp(full+k,"Cut",3)){cutpos=k;break;}
 assert(cutpos>=0);
 q->tagsel=1;q->tags=cutpos;q->tage=cutpos+3;
 runbuiltin(q,i,"Snarf",5);
 assert(snarf_len==3&&!memcmp(snarf,"Cut",3));
 q->tagsel=0;q->hassel=0;
 int lookpos=-1;for(int k=0;k+4<=flen;k++)if(!memcmp(full+k,"Look",4)){lookpos=k;break;}
 assert(lookpos>=0);
 mx=q->x+FRAME+2+(lookpos+1)*U(uiw);my=q->y+TBAR+U(2);
 buttons=0;state=S_IDLE;
 mouse((struct mouse_event){0,0,1,0});
 mouse((struct mouse_event){0,0,0,0});
 assert(q->hassel&&q->sr==0&&q->sc==0&&q->er==0&&q->ec==3&&!q->tagsel);
 q->hassel=0;q->tagsel=0;
 mx=q->x+FRAME+2;my=q->y+TBAR+U(2);
 buttons=0;state=S_IDLE;
 mouse((struct mouse_event){0,0,1,0});
 mouse((struct mouse_event){0,0,0,0});
 assert(q->tagsel&&q->tags==0&&q->tage==6&&!q->hassel);
 int newpos=-1;for(int k=0;k+3<=flen;k++)if(!memcmp(full+k,"New",3)){newpos=k;break;}
 assert(newpos>=0);
 q->tagsel=1;q->tags=newpos;q->tage=newpos+3;
 mx=q->x+FRAME+2+newpos*U(uiw);my=q->y+TBAR+U(2);
 buttons=0;state=S_IDLE;
 mouse((struct mouse_event){0,0,4,0});
 assert(count==2&&windows[1].kind==W_FILE&&windows[1].fnrows==1);
 selectwin(0);q=windows;
 q->tagsel=0;q->hassel=0;setpos(q,0,0);
 assert(do_look(q,"def",3));
 assert(q->hassel&&q->sr==1&&q->sc==0&&q->ec==3);
 assert(!do_look(q,"def",3));
 q->hassel=0;q->tagsel=0;setpos(q,0,0);
 int bx=q->x+FRAME+U(2),by=q->y+TBAR+TAGH+U(1);
 mx=bx;my=by;buttons=0;state=S_IDLE;
 mouse((struct mouse_event){0,0,1,0});
 mouse((struct mouse_event){2*CW,0,1,0});
 mouse((struct mouse_event){0,0,0,0});
 assert(q->hassel&&q->sr==0&&q->sc==0&&q->er==0&&q->ec==2);
 q->hassel=0;
 mx=bx;my=by+10*CH;buttons=0;state=S_IDLE;
 mouse((struct mouse_event){0,0,2,0});
 assert(state==S_MENU);
 closemenu();
 puts("acme buffers, tabs, selection, snarf, undo/redo, look, tags and mouse: PASS");
}
int main(void){
 testmode("640x480",640,480,"1",1);
 testmode("1024x768",1024,768,"auto",1);
 testmode("1280x720",1280,720,"2",2);
 testmode("1920x1080",1920,1080,"3",3);
 testmode("320x200",0,0,"1",0);
 testmode("640x480",0,0,"9",0);
 geometry_test();stack_test();menu_test();state_test();cursor_test();damage_test();bindings_test();unicode_test();history_test();escape_test();acme_test();
 return 0;
}
'''
if __name__=='__main__':
    with tempfile.TemporaryDirectory() as t:
        tmp=Path(t)
        font=bytes.fromhex((ROOT/'font/bunix.hex').read_text())
        console=bytes.fromhex((ROOT/'font/sony-fixed.hex').read_text())
        unicode=bytes.fromhex((ROOT/'font/unicode.hex').read_text())
        code=(WM.replace('@FONT@',','.join(map(str,font)))
                .replace('@CONSOLE@',','.join(map(str,console)))
                .replace('@UNICODE@',','.join(map(str,unicode))))
        src=tmp/'wm.c';src.write_text(code)
        exe=tmp/'wmtest'
        subprocess.run(['gcc','-O2','-fno-builtin','-ffunction-sections','-fdata-sections',
                        '-Wno-pointer-to-int-cast','-Wno-int-to-pointer-cast','-I'+str(ROOT),str(src),
                        '-Wl,--gc-sections','-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
