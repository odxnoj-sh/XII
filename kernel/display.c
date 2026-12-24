#include "k.h"
#include "kernel/pci.h"
#include "font/unicode.h"
static uchar seq[5],crt[25],gr[9],attr[21],pal[768],misc;
extern ushort textgrid[2000];
extern const uchar _binary_build_gallant_start[],_binary_build_unicodefont_start[];
int graphics,hasfb;
static int pixeltext,caret;
static ushort shapes[512];
static uint width,height,framebytes,maxwidth,maxheight;
#define LFB_SIZE 0x400000u
#define CELL_W 12u
#define CELL_H 22u
#define TEXT_W (80*CELL_W)
#define TEXT_H (25*CELL_H)
#define NO_SHAPE 1024u
static int flip,front,linear,lfb_available,forcebank;
static void w(ushort p,ushort v){asm volatile("outw %0,%1"::"a"(v),"d"(p));}
static ushort r(ushort p){ushort v;asm volatile("inw %1,%0":"=a"(v):"d"(p));return v;}
static void vbe(int i,int v){w(0x1ce,i);w(0x1cf,v);}
static ushort vberead(int i){w(0x1ce,i);return r(0x1cf);}


static uchar *lfb;
static int probe_lfb(void){
 const struct pcidev *d=pcifind(0x030000,0);
 if(!d)return 0;
 uint bar=pciread(d,16),command=pciread(d,4)&0xffff;
 if((bar&7)||!(command&2)||!(bar&~15u))return 0;
 pciwrite(d,4,command&~2u);
 pciwrite(d,16,~0u);uint mask=pciread(d,16)&~15u;
 pciwrite(d,16,bar);pciwrite(d,4,command);
 if(!mask||0u-mask<LFB_SIZE)return 0;
 lfb=mapio(bar&~15u,LFB_SIZE);
 return !!lfb;
}
static void regs(int port,uchar*s,int n,int save){
 for(int i=0;i<n;i++){out(port,i);if(save)s[i]=in(port+1);else out(port+1,s[i]);}
}
static void attributes(int save){
 for(int i=0;i<21;i++){in(0x3da);out(0x3c0,i);if(save)attr[i]=in(0x3c1);else out(0x3c0,attr[i]);}
 in(0x3da);out(0x3c0,32);
}
static void savetext(void){
 misc=in(0x3cc);regs(0x3c4,seq,5,1);regs(0x3d4,crt,25,1);regs(0x3ce,gr,9,1);attributes(1);
 out(0x3c7,0);for(int i=0;i<768;i++)pal[i]=in(0x3c9);
}
static int allowed(uint x,uint y){
 return x>=320&&y>=200&&x%8==0&&x<=maxwidth&&y<=maxheight&&x*y<=LFB_SIZE;
}
static void textmode(void);
void displayprobe(void){
 w(0x1ce,0);ushort id=r(0x1cf);hasfb=id>=0xb0c2&&id<=0xb0c5;
 if(!hasfb)return;
 vbe(4,2);maxwidth=vberead(1);maxheight=vberead(2);vbe(4,0);
 lfb_available=probe_lfb();
 if(!lfb_available||!allowed(TEXT_W,TEXT_H))return;
 for(int c=33;c<127;c++)shapes[c]=c-31;
 const uchar *atlas=_binary_build_unicodefont_start;
 uint n=mxu_count(atlas),slot=128;
 for(uint i=0;i<n;i++)for(int half=0;half<mxu_entry(atlas,i)->cells;half++)shapes[slot++]=96+i*2+half;
 for(int i=1;i<4;i++)shapes[slot+i]=NO_SHAPE+i;
 savetext();
 pixeltext=1;textmode();
}
static int setmode(uint x,uint y){
 vbe(4,0);vbe(1,x);vbe(2,y);vbe(3,8);vbe(4,lfb_available&&!forcebank?0x41:1);
 linear=lfb_available&&!forcebank&&((vberead(4)&0x41)==0x41);
 if(!linear&&lfb_available&&!forcebank){vbe(4,0);vbe(4,1);}vbe(5,0);
 vbe(6,x);vbe(8,0);vbe(9,0);
 if(vberead(1)!=x||vberead(2)!=y||vberead(3)!=8||
    !(vberead(4)&1)||vberead(6)!=x||vberead(7)<y||
    vberead(8)||vberead(9))return -1;

 flip=vberead(7)>=2*y && (!linear || x*y<=LFB_SIZE/2);
 front=0;width=x;height=y;framebytes=x*y;
 static const uchar colors[][3]={
  {0,0,0},{208,208,208},{136,136,136},{80,80,80},
  {168,168,168},{48,48,48},{0,0,0},{255,255,255},
  {0,0,0},{36,36,36},{48,60,72},{16,28,56},
  {16,56,56},{24,48,32},{64,24,36},{100,88,68}
 };
 out(0x3c8,0);for(uint i=0;i<sizeof(colors);i++)out(0x3c9,((const uchar*)colors)[i]>>2);
 return 0;
}
int displayopen(void){
 if(!hasfb||graphics)return -1;
 if(!pixeltext)savetext();
 graphics=1;forcebank=0;
 if(setmode(640,480)<0){displayclose();return -1;}
 return 0;
}
static int changemode(uint x,uint y,uint flags){
 if(!allowed(x,y)||(flags&~FB_BANKED))return -1;
 if(x==width&&y==height&&forcebank==(int)flags)return 0;
 forcebank=flags;
 if(setmode(x,y)==0)return 0;


 displayclose();
 return -1;
}


static void displayinput(void){if(in(0x64)&1){keyirq();wakeio();}}
static void copyspan(const char*s,uint off,uint left,int *bank){
 if(linear){while(left){uint n=left>32768u?32768u:left;
  memcpy(lfb+off,s,n);off+=n;s+=n;left-=n;
  if(left)displayinput();}return;}
 while(left){
  uint pos=off&65535u,m=65536u-pos;if(m>left)m=left;if(m>32768u)m=32768u;
  if(*bank!=(int)(off>>16)){*bank=off>>16;vbe(5,*bank);}
  char*dst=(char*)(0xa0000u+pos);uint count=m;
  asm volatile("cld;rep movsb":"+D"(dst),"+S"(s),"+c"(count)::"memory");off+=m;left-=m;if(left)displayinput();
 }
}
static void copyrect(const char*s,uint pageoff,struct fbrect r,int *bank){
 uint at=r.y*width+r.x;
 if(r.w==width){copyspan(s+at,pageoff+at,r.w*r.h,bank);return;}
 for(uint y=0;y<r.h;y++,at+=width){copyspan(s+at,pageoff+at,r.w,bank);if((y&31)==31)displayinput();}
}
static int present(const char*s,const struct fbrect *rect,uint count){



 int complete=count==1&&rect[0].x==0&&rect[0].y==0&&rect[0].w==width&&rect[0].h==height;
 int back=flip&&complete?1-front:front,bank=-1;
 for(uint i=0;i<count;i++){copyrect(s,(uint)back*framebytes,rect[i],&bank);displayinput();}
 if(flip&&complete){
  vbe(9,back*height);uint y=vberead(9);
  if(y==(uint)back*height)front=back;
  else {

   if(y!=0&&y!=height){vbe(9,0);y=vberead(9);}
   if(y!=0&&y!=height)return -1;
   flip=0;front=y/height;copyrect(s,(uint)front*framebytes,rect[0],&bank);
  }
 }
 return 0;
}
int displayread(char*s,uint n){
 struct fbinfo info={1280,720,maxwidth,maxheight};
 if(!graphics||n<sizeof(info))return -1;
 if(!allowed(1280,720)){info.width=640;info.height=480;}
 memcpy(s,&info,sizeof(info));return sizeof(info);
}
int displaywrite(char*s,uint n){
 if(!graphics)return -1;
 if(n==sizeof(struct fbpalette)){
  const struct fbpalette *p=(const void*)s;
  if(p->magic!=FB_PALETTE_MAGIC)return -1;
  out(0x3c8,0);
  for(uint i=0;i<256;i++)for(int j=0;j<3;j++)out(0x3c9,p->rgb[i][j]>>2);
  return n;
 }
 if(n==sizeof(struct fbmode)){
  struct fbmode m;memcpy(&m,s,sizeof(m));
  return changemode(m.width,m.height,0)<0?-1:(int)sizeof(m);
 }
 if(n==sizeof(struct fbconfig)){
  struct fbconfig m;memcpy(&m,s,sizeof(m));
  return changemode(m.width,m.height,m.flags)<0?-1:(int)n;
 }
 if(n==sizeof(struct fbupdate)){
  struct fbupdate u;memcpy(&u,s,sizeof(u));
  if(!u.count||u.count>FB_DAMAGE_MAX||!valid(u.pixels,framebytes,0))return -1;
  for(uint i=0;i<u.count;i++){
   struct fbrect r=u.rect[i];
   if(!r.w||!r.h||r.x>=width||r.y>=height||r.w>width-r.x||r.h>height-r.y)return -1;
  }
  if(present((const char*)u.pixels,u.rect,u.count)<0){displayclose();return -1;}
  return (int)n;
 }
 if(n!=framebytes)return -1;
 struct fbrect r={0,0,width,height};
 if(present(s,&r,1)<0){displayclose();return -1;}
 return (int)n;
}
static void vgatext(void){
 vbe(9,0);vbe(4,0);out(0x3c2,misc);regs(0x3c4,seq,5,0);
 out(0x3d4,17);out(0x3d5,crt[17]&127);regs(0x3d4,crt,25,0);regs(0x3ce,gr,9,0);attributes(0);
 out(0x3c8,0);for(int i=0;i<768;i++)out(0x3c9,pal[i]);
 fontload();memcpy((void*)0xb8000,textgrid,sizeof(textgrid));
}
void textcell(int i){
 uint v=textgrid[i],shape=shapes[(v&255)|(v>>3&256)],ink=i==caret?0:4;
 if(!pixeltext){((volatile ushort*)0xb8000)[i]=v;return;}
 volatile uint *at=(void*)(lfb+i/80*CELL_H*TEXT_W+i%80*CELL_W);
 for(uint y=0;y<CELL_H;y++,at+=TEXT_W/4){
  uint row=0,line[CELL_W/4];
  if(shape>NO_SHAPE)row=!y||y==CELL_H-1?0xfff0:(shape<NO_SHAPE+3?0x8000:0)|(shape!=NO_SHAPE+2?0x10:0);
  else if(shape){const uchar *bits=_binary_build_gallant_start+((shape-1)*CELL_H+y)*2;row=bits[0]<<8|bits[1];}
  for(uint x=0;x<CELL_W;x++)((uchar*)line)[x]=row&0x8000>>x?ink:4-ink;
  for(uint x=0;x<CELL_W/4;x++)at[x]=line[x];
 }
}
void textcaret(int pos){
 int old=caret;
 caret=pos;
 if(pixeltext){textcell(old);textcell(pos);return;}
 out(0x3d4,14);out(0x3d5,pos>>8);
 out(0x3d4,15);out(0x3d5,pos);
}
static void textmode(void){
 if(pixeltext&&(setmode(TEXT_W,TEXT_H)<0||!linear))pixeltext=0;
 graphics=width=height=framebytes=0;
 if(pixeltext)for(int i=0;i<2000;i++)textcell(i);
 else vgatext();
}
void displayclose(void){
 if(!graphics)return;
 forcebank=0;textmode();
}
