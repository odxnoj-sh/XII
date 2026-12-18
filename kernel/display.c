#include "k.h"
static uchar seq[5],crt[25],gr[9],attr[21],pal[768],misc;
static ushort textgrid[2000];
int graphics,hasfb;
static uint width,height,framebytes;
static int flip,front,linear,lfb_available,forcebank;
static void w(ushort p,ushort v){asm volatile("outw %0,%1"::"a"(v),"d"(p));}
static ushort r(ushort p){ushort v;asm volatile("inw %1,%0":"=a"(v):"d"(p));return v;}
static void vbe(int i,int v){w(0x1ce,i);w(0x1cf,v);}
static ushort vberead(int i){w(0x1ce,i);return r(0x1cf);}
/* QEMU Standard VGA exposes VRAM through PCI BAR0. Map only four MiB,
 * enough for two 1920x1080 indexed frames; never expose it to ring 3. */
static uint pci_read(uint cfg){uint v;asm volatile("outl %0,%1"::"a"(cfg),"d"((ushort)0xcf8));asm volatile("inl %1,%0":"=a"(v):"d"((ushort)0xcfc));return v;}
static void pci_write(uint cfg,uint v){asm volatile("outl %0,%1"::"a"(cfg),"d"((ushort)0xcf8));asm volatile("outl %0,%1"::"a"(v),"d"((ushort)0xcfc));}
static int probe_lfb(void){
 for(uint dev=0;dev<32;dev++){
  uint cfg=0x80000000u|(dev<<11);
  if(pci_read(cfg)!=0x11111234u)continue;
  uint bar=pci_read(cfg+16),command=pci_read(cfg+4);
  if((bar&7)||!(command&2)||!(bar&~15u))return 0;
  /* Disable memory decode during BAR sizing; write command low word only
   * (upper status bits are write-one-to-clear). */
  pci_read(cfg+4);w(0xcfc,(ushort)(command&~2u));
  pci_write(cfg+16,~0u);uint mask=pci_read(cfg+16)&~15u;
  pci_write(cfg+16,bar);pci_read(cfg+4);w(0xcfc,(ushort)command);
  if(!mask||0u-mask<0x400000u)return 0;
  return mapvga(bar&~15u)==0;
 }return 0;
}
static void regs(int port,uchar*s,int n,int save){
 for(int i=0;i<n;i++){out(port,i);if(save)s[i]=in(port+1);else out(port+1,s[i]);}
}
static void attributes(int save){
 for(int i=0;i<21;i++){in(0x3da);out(0x3c0,i);if(save)attr[i]=in(0x3c1);else out(0x3c0,attr[i]);}
 in(0x3da);out(0x3c0,32);
}
void displayprobe(void){w(0x1ce,0);ushort id=r(0x1cf);hasfb=id>=0xb0c0&&id<=0xb0c5;if(hasfb)lfb_available=probe_lfb();}
/* Restrict requests to modes supported by the native WM. A rejected mode
 * never changes the user buffer size or leaves text mode unrestorable. */
static int allowed(uint x,uint y){
 return (x==640&&y==480)||(x==1024&&y==768)||
        (x==1280&&y==720)||(x==1920&&y==1080);
}
static int setmode(uint x,uint y){
 vbe(4,0);vbe(1,x);vbe(2,y);vbe(3,8);vbe(4,lfb_available&&!forcebank?0x41:1);
 linear=lfb_available&&!forcebank&&((vberead(4)&0x41)==0x41);
 if(!linear&&lfb_available&&!forcebank){vbe(4,0);vbe(4,1);}vbe(5,0);
 vbe(6,x);vbe(8,0);vbe(9,0);
 if(vberead(1)!=x||vberead(2)!=y||vberead(3)!=8||
    !(vberead(4)&1)||vberead(6)!=x||vberead(7)<y||
    vberead(8)||vberead(9))return -1;
 /* Both scanout pages must fit the supervisor LFB mapping. */
 flip=vberead(7)>=2*y && (!linear || x*y<=0x400000u/2);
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
 misc=in(0x3cc);regs(0x3c4,seq,5,1);regs(0x3d4,crt,25,1);regs(0x3ce,gr,9,1);attributes(1);
 out(0x3c7,0);for(int i=0;i<768;i++)pal[i]=in(0x3c9);
 memcpy(textgrid,(void*)0xb8000,sizeof(textgrid));
 graphics=1;forcebank=0;
 if(setmode(640,480)<0){displayclose();return -1;}
 return 0;
}
static int changemode(uint x,uint y,uint flags){
 if(!allowed(x,y)||(flags&~FB_BANKED))return -1;
 if(x==width&&y==height&&forcebank==(int)flags)return 0;
 forcebank=flags;
 if(setmode(x,y)==0)return 0;
 /* Reprogramming a mode destroys its pixels and palette. On hardware
  * failure restore the text console, not a half-restored graphics mode. */
 displayclose();
 return -1;
}
/* The syscall runs with IRQs masked. Drain pending i8042 bytes between
 * bounded VRAM transfers instead of leaving input waiting for a full frame. */
static void displayinput(void){if(in(0x64)&1){keyirq();wakeio();}}
static void copyspan(const char*s,uint off,uint left,int *bank){
 if(linear){while(left){uint n=left>32768u?32768u:left;
  memcpy((void*)(VGA_LFB+off),s,n);off+=n;s+=n;left-=n;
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
 /* Changing the VBE display start on every pointer update can make QEMU
  * invalidate the entire display. Keep the scanout fixed for partial
  * updates; flip only when a complete new image is ready. */
 int complete=count==1&&rect[0].x==0&&rect[0].y==0&&rect[0].w==width&&rect[0].h==height;
 int back=flip&&complete?1-front:front,bank=-1;
 for(uint i=0;i<count;i++){copyrect(s,(uint)back*framebytes,rect[i],&bank);displayinput();}
 if(flip&&complete){
  vbe(9,back*height);uint y=vberead(9);
  if(y==(uint)back*height)front=back;
  else {
   /* A failed flip must not leave scanout pointing at an unknown page. */
   if(y!=0&&y!=height){vbe(9,0);y=vberead(9);}
   if(y!=0&&y!=height)return -1;
   flip=0;front=y/height;copyrect(s,(uint)front*framebytes,rect[0],&bank);
  }
 }
 return 0;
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
void displayclose(void){
 if(!graphics)return;
 vbe(9,0);vbe(4,0);out(0x3c2,misc);regs(0x3c4,seq,5,0);
 out(0x3d4,17);out(0x3d5,crt[17]&127);regs(0x3d4,crt,25,0);regs(0x3ce,gr,9,0);attributes(0);
 out(0x3c8,0);for(int i=0;i<768;i++)out(0x3c9,pal[i]);
 fontload();memcpy((void*)0xb8000,textgrid,sizeof(textgrid));graphics=0;width=height=framebytes=0;
}
