#include "platform.h"
#include "../../abi.h"
#include <cpuid.h>

static struct { uint32_t addr,first; } controllers[8];
static size_t count;
static uint32_t timer_gsi;
static uint16_t timer_flags;
static uint64_t lapic;

static void out(uint16_t port,uint8_t value)
{
	asm volatile("outb %0,%1" :: "a"(value),"Nd"(port));
}
void irq_controller(uint32_t addr,uint32_t first)
{
	if (addr && !(addr&4095) && count<8) {
		controllers[count].addr=addr;
		controllers[count++].first=first;
	}
}
void irq_timer_override(uint32_t gsi,uint16_t flags)
{
	timer_gsi=gsi; timer_flags=flags;
}
static uint32_t io_read(volatile uint32_t *io,unsigned index)
{
	io[0]=index;
	return io[4];
}
static void io_write(volatile uint32_t *io,unsigned index,uint32_t value)
{
	io[0]=index;
	io[4]=value;
}
int timer_start(void)
{
	unsigned a,b,c,d;
	__cpuid(1,a,b,c,d);
	if (!(d&(1u<<9))) return 0;
	asm volatile("rdmsr":"=a"(a),"=d"(d):"c"(0x1b));
	if ((a&0xc00)!=0x800) return 0; /* xAPIC enabled in MMIO mode */
	lapic=(((uint64_t)d<<32)|a)&0x000ffffffffff000ULL;
	volatile uint32_t *local=physical_window(lapic,1);
	if (!local) return 0;
	uint32_t dest=local[0x20/4]&0xff000000;
	local[0xf0/4]=(local[0xf0/4]&~255u)|0x1ff;
	local[0x80/4]=0;
	if ((timer_flags&3)==2 || ((timer_flags>>2)&3)==2) return 0;
	for (size_t i=0;i<count;i++) {
		volatile uint32_t *io=physical_window(controllers[i].addr,1);
		if (!io || timer_gsi<controllers[i].first) continue;
		unsigned pin=timer_gsi-controllers[i].first;
		if (pin>((io_read(io,1)>>16)&255) || pin>119) continue;
		unsigned index=0x10+2*pin;
		uint32_t route=32;
		if ((timer_flags&3)==3) route|=1u<<13;
		if (((timer_flags>>2)&3)==3) route|=1u<<15;
		/* PIT channel 0, same 100 Hz divisor as the i686 scheduler. */
		out(0x21,255); out(0xa1,255);
		io_write(io,index,route|(1u<<16)); io_write(io,index+1,dest);
		out(0x43,0x36); out(0x40,11932&255); out(0x40,11932>>8);
		io_write(io,index,route);
		return 1;
	}
	return 0;
}
void timer_ack(void)
{
	volatile uint32_t *local=physical_window(lapic,1);
	local[0xb0/4]=0;
}

/* PS/2 keyboard (i8042), polled. The AMD64 IDT/IOAPIC path routes only
 * the PIT timer (vector 32 above); there is no IRQ1 gate and the legacy
 * PICs stay masked. Stdin reads for fd 0 already retry on every timer
 * tick while blocked in IO_WAIT, so polling the controller there -- as
 * the i686 scheduler also does in proc.c -- delivers keys without IRQ
 * routing. The IRQ1/IRQ12 enable bits are therefore left clear in the
 * controller configuration; only Set 1 translation is requested, which
 * matches the keybyte tables shared with the i686 kernel in hw.c. */
static int kbd_ok;
int graphics;
static uint8_t inb(uint16_t port)
{
	uint8_t value;
	asm volatile("inb %w1,%0" : "=a"(value) : "Nd"(port));
	return value;
}
static int kbdwait(void)
{
	for (int i = 0; i < 100000; i++) {
		int s = inb(0x64);
		if (s == 0xff)
			return -1;
		if (!(s & 2))
			return 0;
	}
	return -1;
}
static int kbdbyte(void)
{
	for (int i = 0; i < 100000; i++)
		if (inb(0x64) & 1)
			return inb(0x60);
	return -1;
}
int kbd_init(void)
{
	int cfg;
	if (inb(0x64) == 0xff)
		return -1;
	if (kbdwait() < 0)
		return -1;
	out(0x64, 0xad);
	for (int i = 0; i < 32 && (inb(0x64) & 1); i++)
		inb(0x60);
	if (kbdwait() < 0)
		return -1;
	out(0x64, 0x20);
	cfg = kbdbyte();
	if (cfg < 0 || cfg == 0xff)
		return -1;
	if (kbdwait() < 0)
		return -1;
	out(0x64, 0x60);
	if (kbdwait() < 0)
		return -1;
	out(0x60, (cfg | 0x41) & ~0x10);
	if (kbdwait() < 0)
		return -1;
	out(0x64, 0xae);
	if (kbdwait() < 0)
		return -1;
	out(0x60, 0xf4);
	if (kbdbyte() != 0xfa)
		return -1;
	kbd_ok = 1;
	return 0;
}
static uint8_t keys[128];
static unsigned kr, kw;
static int shift, ctrl, extended;
static uchar wmheld[128], extheld[128];
static int super;
static int mousewheel;
int hasmouse;
#define MOUSEQ 128u
static struct mouse_event mouseq[MOUSEQ];
static unsigned mr, mw;
static uchar packet[4];
static int packetcount;
static uint packettime;
static int mousecmd(int c){if(kbdwait()<0)return 0;out(0x64,0xd4);if(kbdwait()<0)return 0;out(0x60,c);return kbdbyte()==0xfa;}
void mouse_init(void){
 if(!kbd_ok)return;
 if(kbdwait()<0)return;
 out(0x64,0xa8);
 if(kbdwait()<0)return;
 out(0x64,0x20);
 int cfg=kbdbyte();
 if(cfg<0)return;
 if(kbdwait()<0)return;
 out(0x64,0x60);
 if(kbdwait()<0)return;
 out(0x60,(cfg|2)&~32);
 if(!mousecmd(0xf6))return;
 if(mousecmd(0xf3)&&mousecmd(200)&&mousecmd(0xf3)&&mousecmd(100)&&mousecmd(0xf3)&&mousecmd(80)&&mousecmd(0xf2)){
  int id=kbdbyte();
  mousewheel=id==3||id==4;
 }
 if(mousecmd(0xf3))mousecmd(200);
 hasmouse=mousecmd(0xf4);
}
static int compatible(int a,int b){return !a||!b||((a<0)==(b<0));}
static int mergeable(struct mouse_event a,struct mouse_event b){
 return a.buttons==b.buttons&&a.wheel==b.wheel&&compatible(a.dx,b.dx)&&compatible(a.dy,b.dy)
  &&a.dx+b.dx>=-4096&&a.dx+b.dx<=4096&&a.dy+b.dy>=-4096&&a.dy+b.dy<=4096;
}
static void mousepush(struct mouse_event e){
 if(mr!=mw){struct mouse_event *last=&mouseq[(mw-1)%MOUSEQ];
  if(mergeable(*last,e)){last->dx+=e.dx;last->dy+=e.dy;last->wheel+=e.wheel;return;}}
 if(mw-mr==MOUSEQ){
  unsigned i=mr;
  while(i+1!=mw&&mouseq[i%MOUSEQ].buttons!=mouseq[(i+1)%MOUSEQ].buttons)i++;
  if(i+1!=mw){
   for(unsigned j=i;j+1!=mw;j++){
    mouseq[j%MOUSEQ]=mouseq[(j+1)%MOUSEQ];
   }
   mw--;
  }else mr++;
 }
 mouseq[mw++%MOUSEQ]=e;
}
static void mousebyte(int b){
 if(packetcount&&(uint)(kernel_ticks()-packettime)>10)packetcount=0;
 if(!packetcount&&!(b&8))return;
 packettime=kernel_ticks();packet[packetcount++]=b;
 if(packetcount!=(mousewheel?4:3))return;
 packetcount=0;
 int x=packet[1]-(packet[0]&16?256:0),y=packet[2]-(packet[0]&32?256:0);
 if(packet[0]&64)x=packet[0]&16?-255:255;
 if(packet[0]&128)y=packet[0]&32?-255:255;
 int wheel=0;
 if(mousewheel){wheel=(signed char)((packet[3]&15)<<4)>>4;wheel=-wheel;}
 mousepush((struct mouse_event){x,-y,(packet[0]&7)|(super?MOUSE_SUPER:0),wheel});
}
int mouseread(void *d,uint n){
 if(n<sizeof(struct mouse_event))return -1;
 if(mr==mw)return -4096;
 uint done=0;
 while(mr!=mw&&n-done>=sizeof(struct mouse_event)){
  __builtin_memcpy((char*)d+done,&mouseq[mr++%MOUSEQ],sizeof(struct mouse_event));done+=sizeof(struct mouse_event);
 }
 return done;
}
static int wmkey(int c,int shifted){
 int n=-1;
 if(c>='a'&&c<='z')n=c-'a';else if(c>='0'&&c<='9')n=26+c-'0';else if(c=='\n')n=36;
 return n<0?0:KEY_WM_BIND_BASE+n+(shifted?37:0);
}
static void keypush(int c)
{
 if (kw - kr < sizeof(keys))
	keys[kw++ % sizeof(keys)] = (uint8_t)c;
}
static void keybyte(int k)
{
 static const char normal[] =
	    "\0\0331234567890-=\b\tqwertyuiop[]\n\0asdfghjkl;'\140\0\\zxcvbnm,./\0*\0 ";
 static const char shifted[] =
	    "\0\033!@#$%^&*()_+\b\tQWERTYUIOP{}\n\0ASDFGHJKL:\"~\0|ZXCVBNM<>?\0*\0 ";

	if(k==0xe0){extended=1;return;}
	if(extended){
		extended=0;
		if((k&127)==0x5b||(k&127)==0x5c){int bit=(k&127)==0x5b?1:2;if(k&128)super&=~bit;else super|=bit;return;}
		if((k&127)==0x1d){if(k&128)ctrl&=~2;else ctrl|=2;return;}
		if(k&128){extheld[k&127]=0;return;}
        if(extheld[k]&&!(super&&shift&&graphics&&(k==0x48||k==0x50||k==0x4b||k==0x4d)))return;
		int c=-1;
		switch(k){
		case 0x48:c=KEY_UP;break;case 0x50:c=KEY_DOWN;break;
		case 0x4b:c=KEY_LEFT;break;case 0x4d:c=KEY_RIGHT;break;
		case 0x47:c=KEY_HOME;break;case 0x4f:c=KEY_END;break;
		case 0x49:c=KEY_PGUP;break;case 0x51:c=KEY_PGDN;break;
		case 0x53:c=KEY_DEL;break;case 0x52:c=KEY_INS;break;
		case 0x1c:c='\n';break;
		}
        if(super&&graphics){
            int code=0;
            switch(c){case KEY_UP:code=KEY_WM_UP;break;case KEY_DOWN:code=KEY_WM_DOWN;break;
            case KEY_LEFT:code=KEY_WM_LEFT;break;case KEY_RIGHT:code=KEY_WM_RIGHT;break;case '\n':code=KEY_WM_NEW;break;}
            if(code){
                if(shift&&code>=KEY_WM_UP&&code<=KEY_WM_RIGHT)code=KEY_WM_RESIZE_UP+(code-KEY_WM_UP);
                extheld[k]=1;keypush(code);
            }
            return;
        }
		if(c>=0)keypush(c);
		return;
	}
	if(k==0x1d){ctrl|=1;return;}
	if(k==0x9d){ctrl&=~1;return;}
	if ((k & 127) == 42 || (k & 127) == 54) {
		int bit=(k&127)==42?1:2;
		if(k&128)shift&=~bit;else shift|=bit;
		return;
	}
	if(k&128){wmheld[k&127]=0;return;}
	if(k>=(int)sizeof(normal)||wmheld[k])return;
	if(super&&graphics){
		int code=wmkey(normal[k],shift!=0);
		if(code){wmheld[k]=1;keypush(code);return;}
		code=0;
		switch(normal[k]){
		case '\n':code=KEY_WM_NEW;break;case 'q':code=KEY_WM_CLOSE;break;case 'm':code=KEY_WM_MIN;break;case 'f':code=KEY_WM_MAX;break;case 'j':code=KEY_WM_NEXT;break;case 'k':code=KEY_WM_PREV;break;case 't':code=KEY_WM_FLOAT;break;
		}
		if(code&&!wmheld[k]){wmheld[k]=1;keypush(code);}
		return;
	}
	if(ctrl&&normal[k]>='a'&&normal[k]<='z'){keypush(normal[k]-'a'+1);return;}
	if (normal[k] && kw - kr < 128)
		keypush((shift ? shifted : normal)[k]);
}
static void kbd_drain(void){
 if(!kbd_ok)return;
 for(int i=0;i<32;i++){
  int status=inb(0x64);
  if(!(status&1))break;
  int b=inb(0x60);
  if(status&0xc0){if(status&32)packetcount=0;continue;}
  if(status&32)mousebyte(b);else keybyte(b);
 }
}
int kbd_ready(void)
{
	kbd_drain();
	return kr!=kw;
}
int kbd_get(void)
{
	kbd_drain();
	if (kr==kw)
		return -1;
	return keys[kr++ % sizeof(keys)];
}
int mouse_ready(void)
{
	kbd_drain();
	return mr!=mw;
}
