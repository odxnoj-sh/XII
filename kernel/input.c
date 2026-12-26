#include "k.h"

int kbd_available, hasmouse;
static int super, mousewheel;

static int kbdwait(void)
{
	for (int i = 0; i < 100000; i++) {
		int s = in(0x64);
		if (s == 0xff)
			return -1;
		if (!(s & 2))
			return 0;
	}
	return -1;
}

static int reply(int aux)
{
	for (int i = 0; i < 100000; i++) {
		int s = in(0x64);
		if (!(s & 1))
			continue;
		int b = in(0x60);
		if ((s & 32) == aux)
			return b;
	}
	return -1;
}
static int acked(int aux)
{
	for (int i = 0, b; i < 64 && (b = reply(aux)) >= 0; i++)
		if (b == 0xfa)
			return 1;
	return 0;
}
static int kbdcmd(int c)
{
	if (kbdwait() < 0)
		return 0;
	out(0x60, c);
	return acked(0);
}

static int keyboard(void)
{
	if (in(0x64) == 0xff)
		return -1;
	if (kbdwait() < 0)
		return -1;
	out(0x64, 0xad);
	if (kbdwait() < 0)
		return -1;
	out(0x64, 0xa7);
	for (int i = 0; i < 32 && (in(0x64) & 1); i++)
		in(0x60);
	if (kbdwait() < 0)
		return -1;
	out(0x64, 0x20);
	int cfg = reply(0);
	if (cfg < 0 || cfg == 0xff)
		return -1;
	if (kbdwait() < 0)
		return -1;
	out(0x64, 0x60);
	if (kbdwait() < 0)
		return -1;
	out(0x60, (cfg | 0x43) & ~0x30);
	if (kbdwait() < 0)
		return -1;
	out(0x64, 0xae);
	kbdcmd(0xf5);
	if (!kbdcmd(0xf4))
		return -1;
	return 0;
}

#define MOUSEQ 128u
static struct mouse_event mouseq[MOUSEQ];static unsigned mr,mw;
static int mousecmd(int c){if(kbdwait()<0)return 0;out(0x64,0xd4);if(kbdwait()<0)return 0;out(0x60,c);return acked(32);}
static void mouseinit(void){
 if(kbdwait()<0)return;
 out(0x64,0xa8);
 if(!mousecmd(0xf6))return;
 if(mousecmd(0xf3)&&mousecmd(200)&&mousecmd(0xf3)&&mousecmd(100)&&mousecmd(0xf3)&&mousecmd(80)&&mousecmd(0xf2)){
  int id=reply(32);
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
   for(unsigned j=i;j+1!=mw;j++)mouseq[j%MOUSEQ]=mouseq[(j+1)%MOUSEQ];
   mw--;
  }else mr++;
 }
 mouseq[mw++%MOUSEQ]=e;
}
void mousemove(int dx,int dy,int buttons,int wheel){mousepush((struct mouse_event){dx,dy,buttons|(super?MOUSE_SUPER:0),wheel});}
static uchar packet[4];static int packetcount;static uint packettime;
static void mousebyte(int b){
 if(packetcount&&(uint)(ticks-packettime)>10)packetcount=0;
 if(!packetcount&&!(b&8))return;
 packettime=ticks;packet[packetcount++]=b;
 if(packetcount!=(mousewheel?4:3))return;
 packetcount=0;
 int x=packet[1]-(packet[0]&16?256:0),y=packet[2]-(packet[0]&32?256:0);
 if(packet[0]&64)x=packet[0]&16?-255:255;
 if(packet[0]&128)y=packet[0]&32?-255:255;
 int wheel=0;
 if(mousewheel){wheel=(signed char)((packet[3]&15)<<4)>>4;wheel=-wheel;}
 mousemove(x,-y,packet[0]&7,wheel);
}
int mouseread(void*d,uint n){
 if(n<sizeof(struct mouse_event))return -1;
 if(mr==mw)return retry();
 uint done=0;while(mr!=mw&&n-done>=sizeof(struct mouse_event)){
  memcpy((char*)d+done,&mouseq[mr++%MOUSEQ],sizeof(struct mouse_event));done+=sizeof(struct mouse_event);
 }return done;
}
void inputinit(void)
{
	kbd_available = !keyboard();
	if (kbd_available)
		mouseinit();
}

static uchar keys[128];
static uint kr, kw;
int rawkeys;
static int shift,ctrl,extended;
static uchar wmheld[128],extheld[128];
static int wmkey(int c,int shifted){
	int n=-1;
	if(c>='a'&&c<='z')n=c-'a';else if(c>='0'&&c<='9')n=26+c-'0';else if(c=='\n')n=36;
	return n<0?0:KEY_WM_BIND_BASE+n+(shifted?37:0);
}
static void rawpush(int c)
{
	if (kw - kr < 128)
		keys[kw++ % 128] = (uchar)c;
}
static void keypush(int c)
{
	if (rawkeys == 2)
		rawpush(0xff);
	rawpush(c);
}
static int passkey(int k)
{
	int c = k & 127, modifier = c == 0x1d || (!extended && (c == 42 || c == 54));
	if (k == 0xe0 || (extended && (c == 0x5b || c == 0x5c)) || (super && !(k & 128))
	    || (extended ? extheld : wmheld)[c])
		return 0;
	if (extended)
		rawpush(0xe0);
	rawpush(k);
	if (!modifier)
		extended = 0;
	return !modifier;
}
void kbdraw(int on)
{
	if(!on&&!rawkeys)return;
	if((on|rawkeys)==2){rawkeys=on;kr=kw;return;}
	rawkeys=on;kr=kw;shift=ctrl=extended=super=0;
	memset(wmheld,0,sizeof(wmheld));memset(extheld,0,sizeof(extheld));
}
void keybyte(int k)
{
	static const char normal[] =
	    "\0\0331234567890-=\b\tqwertyuiop[]\n\0asdfghjkl;'\140\0\\zxcvbnm,./\0*\0 ";
	static const char shifted[] =
	    "\0\033!@#$%^&*()_+\b\tQWERTYUIOP{}\n\0ASDFGHJKL:\"~\0|ZXCVBNM<>?\0*\0 ";

	if(rawkeys==1){rawpush(k);return;}
	if(rawkeys==2&&passkey(k))return;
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
            case KEY_LEFT:code=KEY_WM_LEFT;break;case KEY_RIGHT:code=KEY_WM_RIGHT;break;
            case '\n':code=KEY_WM_NEW;break;}
            if(code){
                if(shift&&code>=KEY_WM_UP&&code<=KEY_WM_RIGHT)code=KEY_WM_RESIZE_UP+(code-KEY_WM_UP);
                extheld[k]=1;keypush(code);
            }return;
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
		case '\n':code=KEY_WM_NEW;break;case 'q':code=KEY_WM_CLOSE;break;
		case 'm':code=KEY_WM_MIN;break;case 'f':code=KEY_WM_MAX;break;
		case 'j':code=KEY_WM_NEXT;break;case 'k':code=KEY_WM_PREV;break;case 't':code=KEY_WM_FLOAT;break;
		}
		if(code&&!wmheld[k]){wmheld[k]=1;keypush(code);}
		return;
	}
	if(ctrl&&normal[k]>='a'&&normal[k]<='z'){keypush(normal[k]-'a'+1);return;}
	if (normal[k] && kw - kr < 128)
		keypush((shift ? shifted : normal)[k]);
}

void keyirq(void){
 if(!kbd_available)return;
 for(int i=0;i<32;i++){
  int status=in(0x64);if(!(status&1))break;
  int b=in(0x60);
  if(status&0xc0){if(status&32)packetcount=0;continue;}
  if(status&32)mousebyte(b);else keybyte(b);
 }
}
int keyready(void){return kr!=kw;}
int mouseready(void){return mr!=mw;}
int keyget(void){return kr==kw?-1:keys[kr++%128];}
int keybreak(void){return kr!=kw&&!rawkeys&&keys[kr%128]==3;}
int dropbreak(void)
{
	for(uint i=kr;i!=kw&&!rawkeys;i++)if(keys[i%128]==3){kr=i+1;return 1;}
	return 0;
}
