#include "k.h"
#include "../font/unicode.h"
void *memset(void *s, int c, uint n)
{
 void *d=s;uint words=n/4,tail=n%4,v=(uint)(uchar)c*0x01010101u;
 asm volatile("cld;rep stosl":"+D"(d),"+c"(words):"a"(v):"memory");
 asm volatile("rep stosb":"+D"(d),"+c"(tail):"a"(v):"memory");return s;
}
void *memcpy(void *s, const void *v, uint n)
{
 void *d=s;const void *q=v;uint words=n/4,tail=n%4;
 asm volatile("cld;rep movsl":"+D"(d),"+S"(q),"+c"(words)::"memory");
 asm volatile("rep movsb":"+D"(d),"+S"(q),"+c"(tail)::"memory");return s;
}

int memcmp(const void *a, const void *b, uint n)
{
    const uchar *x=a, *y=b;
    while(n--){if(*x!=*y)return *x-*y;x++;y++;}
    return 0;
}

int len(const char *s)
{
	int n = 0;
	while (s[n])
		n++;
	return n;
}

int eq(const char *a, const char *b)
{
	while (*a && *a == *b)
		a++, b++;
	return *a == *b;
}

void copy(char *d, const char *s, int n)
{
	if (n <= 0)
		return;
	while (n > 1 && *s)
		*d++ = *s++, n--;
	*d = 0;
}

static int pos;
int serial_available, kbd_available;
static volatile ushort *screen = (void *)0xb8000;
extern uchar _binary_build_unicodefont_start[];
static mxutf8 screenutf8;
static void screen_scroll(void)
{
	for (int i = 0; i < 1920; i++)
		screen[i] = screen[i + 80];
	for (int i = 1920; i < 2000; i++)
		screen[i] = 0x720;
	pos -= 80;
}
static int esc_state, csi_param[2], csi_n, csi_val, csi_have, csi_private;
static void screen_cursor(void)
{
	out(0x3d4, 14);
	out(0x3d5, pos >> 8);
	out(0x3d4, 15);
	out(0x3d5, pos);
}
static void screen_blank(int a, int b)
{
	if (a < 0)
		a = 0;
	if (b > 2000)
		b = 2000;
	for (int i = a; i < b; i++)
		screen[i] = 0x720;
}
static int csi_arg(int i, int dflt)
{
	int v = i < csi_n ? csi_param[i] : -1;
	return v > 0 ? v : dflt;
}
static void csi_dispatch(unsigned char f)
{
	if (csi_private)
		return;
	int row = pos / 80, col = pos % 80;
	switch (f) {
	case 'H': case 'f':
		row = csi_arg(0, 1) - 1;
		col = csi_arg(1, 1) - 1;
		if (row > 24) row = 24;
		if (col > 79) col = 79;
		pos = row * 80 + col;
		break;
	case 'J': {
		int mode = csi_n > 0 && csi_param[0] >= 0 ? csi_param[0] : 0;
		if (mode == 2)
			screen_blank(0, 2000);
		else if (mode == 0)
			screen_blank(pos, 2000);
		else if (mode == 1)
			screen_blank(0, pos + 1);
		break;
	}
	case 'K': {
		int mode = csi_n > 0 && csi_param[0] >= 0 ? csi_param[0] : 0;
		int start = row * 80;
		if (mode == 2)
			screen_blank(start, start + 80);
		else if (mode == 1)
			screen_blank(start, pos + 1);
		else
			screen_blank(pos, start + 80);
		break;
	}
	case 'A': row -= csi_arg(0, 1); if (row < 0) row = 0; pos = row * 80 + col; break;
	case 'B': row += csi_arg(0, 1); if (row > 24) row = 24; pos = row * 80 + col; break;
	case 'C': col += csi_arg(0, 1); if (col > 79) col = 79; pos = row * 80 + col; break;
	case 'D': col -= csi_arg(0, 1); if (col < 0) col = 0; pos = row * 80 + col; break;
	case 'G': col = csi_arg(0, 1) - 1; if (col > 79) col = 79; pos = row * 80 + col; break;
	case 'd': row = csi_arg(0, 1) - 1; if (row > 24) row = 24; pos = row * 80 + col; break;
	default: break;
	}
}
/* VGA text console renderer: decode the byte stream as UTF-8 into code
 * points (never bytes as legacy character indices), then emit one or
 * two 80x25 text cells per code point using the font slots loaded by
 * fontload() -- ASCII at its code point, atlas glyph halves sequentially
 * from slot 128, with hollow-box notdef slots after the atlas. Cursor
 * advance, wrapping and scrolling all work in display cells. */
static void screenput(int c)
{
	if (c == 12) {
		for (int i = 0; i < 2000; i++)
			screen[i] = 0x720;
		pos = 0;
		esc_state = 0;
		mxutf8_init(&screenutf8);
		return;
	}
	unsigned char uc = (uchar)c;
	if (esc_state == 1) {
		if (uc == '[') {
			esc_state = 2;
			csi_n = 0; csi_val = 0; csi_have = 0; csi_private = 0;
		} else
			esc_state = 0;
		mxutf8_init(&screenutf8);
		return;
	}
	if (esc_state == 2) {
		if (uc >= '0' && uc <= '9') {
			csi_val = csi_val * 10 + (uc - '0');
			if (csi_val > 999) csi_val = 999;
			csi_have = 1;
			return;
		}
		if (uc == ';') {
			if (csi_n < 2) csi_param[csi_n++] = csi_have ? csi_val : -1;
			csi_val = 0; csi_have = 0;
			return;
		}
		if (uc == '?' || uc == '<' || uc == '>' || uc == '=') { csi_private = 1; return; }
		if (uc >= 0x20 && uc <= 0x2f)
			return;
		if (uc >= 0x40 && uc <= 0x7e) {
			if (csi_n < 2 && (csi_have || csi_n > 0)) csi_param[csi_n++] = csi_have ? csi_val : -1;
			csi_dispatch(uc);
			esc_state = 0;
			mxutf8_init(&screenutf8);
			screen_cursor();
			return;
		}
		esc_state = 0;
		if (uc == 27) { esc_state = 1; mxutf8_init(&screenutf8); return; }
	}
	if (uc == 27) { esc_state = 1; mxutf8_init(&screenutf8); return; }
	unsigned cp;
	int r = mxutf8_feed(&screenutf8, uc, &cp);
	if (r == MXU_PENDING || r == MXU_INVALID)
		return;
	if (r == MXU_REPROCESS) {
		r = mxutf8_feed(&screenutf8, uc, &cp);
		if (r != MXU_DONE)
			return;
	}
	if (cp == '\n')
		pos += 80 - pos % 80;
	else if (cp == '\r')
		pos -= pos % 80;
	else if (cp == 8) {
		if (pos)
			pos--;
	} else if (cp == '\t') {
		int col = pos % 80, nxt = (col / 8 + 1) * 8;
		pos += nxt >= 80 ? 80 - col : nxt - col;
	} else if (cp >= 32 && cp != 127) {
		if (cp < 128) {
			screen[pos++] = 0x700 | (uchar)cp;
		} else {
			int cells = mx_cpwidth(cp);
			if (cells) {
				int atlas_cells;
				int slot = mxu_slot(_binary_build_unicodefont_start, cp, &atlas_cells);
				unsigned blank = 128 + mxu_total_cells(_binary_build_unicodefont_start);
				if (slot < 0)
					slot = cells == 2 ? (int)blank + 2 : (int)blank + 1;
				if (pos % 80 + cells > 80) {
					while (pos % 80)
						screen[pos++] = 0x700 | ' ';
					if (pos >= 2000)
						screen_scroll();
				}
				if (pos + cells > 2000)
					screen_scroll();
				for (int i = 0; i < cells; i++)
					screen[pos++] = 0x700 | (uchar)(slot + i);
			}
		}
	}
	if (pos >= 2000)
		screen_scroll();
	screen_cursor();
}
void vgaconsole(int c)
{
	screenput(c);
}
/* A missing or wedged UART must never stall the kernel. */
static void serialput(int c)
{
	if (!serial_available)
		return;
	for (int i = 0; i < 100000; i++)
		if (in(0x3fd) & 32) {
			out(0x3f8, c);
			return;
		}
	serial_available = 0;
}
void console(int c, int serialonly)
{
 if(graphics)serialonly=1;
 if(c==12&&!serialonly){screenput(12);const char*s="\033[2J\033[H";while(*s)console(*s++,1);c='\r';}

	if (c == '\n')
		serialput('\r');
	serialput(c);
	if (serialonly)
		return;
	screenput(c);
}

static int panicking;
static void haltpanic(void) __attribute__((noreturn));
static void haltpanic(void)
{
	for (;;)
		asm volatile ("cli; hlt":::"memory");
}
static void emergency(const char *s, int video)
{
	/* Bounded even if the diagnostic string itself is damaged. */
	for (int i = 0; i < 240 && s[i]; i++) {
		if (video)
			screenput((uchar)s[i]);
		else {
			if (s[i] == '\n')
				serialput('\r');
			serialput((uchar)s[i]);
		}
	}
}
static const char kitty[] =
    "    .----------------.\n"
    "   (  Kernel panic!   )\n"
    "    '--------.-------'\n"
    "            /\n"
    "     /\\_/\\\n"
    "    ( o.o ) !!\n"
    "    / > < \\\n"
    "   (       )__\n"
    "    `-----'---'\n\n";
static void panicout(const char *s, const struct frame *f, int video)
{
	char detail[180];
	struct buf b = { detail, 0, sizeof(detail) - 1 };
	emergency(kitty, video);
	emergency("Reason: ", video);
	emergency(s, video);
	emergency("\n", video);
	if (f) {
		field(&b, "vector", f->vector);
		field(&b, "eip", f->eip);
		field(&b, "error", f->error);
		field(&b, "eflags", f->flags);
		if (f->vector == 14) {
			uint cr2;
			asm volatile ("mov %%cr2,%0":"=r"(cr2));
			field(&b, "fault_address", cr2);
		}
	}
	field(&b, "ticks", ticks);
	detail[b.n] = 0;
	emergency(detail, video);
	emergency("\nSystem halted.\n", video);
}
static void fatal(const char *s, const struct frame *f) __attribute__((noreturn));
static void fatal(const char *s, const struct frame *f)
{
	asm volatile ("cli":::"memory");
	if (panicking++) {
		emergency("Recursive kernel panic\n", 0);
		haltpanic();
	}
	/* Serial first: VGA restoration can itself fail on damaged hardware. */
	panicout(s, f, 0);
	if (graphics)
		displayclose();
	screenput(12);
	panicout(s, f, 1);
	haltpanic();
}
void panic(const char *s)
{
	fatal(s, 0);
}
void panictrap(const struct frame *f)
{
	fatal("Unexpected kernel exception", f);
}
static unsigned long long gdt[] =
    { 0, 0xcf9a000000ffffULL, 0xcf92000000ffffULL, 0xcffa000000ffffULL, 0xcff2000000ffffULL, 0 };
static uint tss[26];
struct desc {
	ushort limit;
	uint addr;
} __attribute__((packed));
static struct {
	ushort lo, cs;
	uchar zero, attr;
	ushort hi;
} idt[256];
extern uint vectors[];
void kstack(uint a)
{
	tss[1] = a;
}

char cpu[16];
uint signature;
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

static int kbdbyte(void)
{
	for (int i = 0; i < 100000; i++)
		if (in(0x64) & 1)
			return in(0x60);
	return -1;
}

static int keyboard(void)
{
	if (kbdwait() < 0)
		return -1;
	out(0x64, 0xad);
	for (int i = 0; i < 32 && (in(0x64) & 1); i++)
		in(0x60);
	if (kbdwait() < 0)
		return -1;
	out(0x64, 0x20);
	int cfg = kbdbyte();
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
	return 0;
}

int hasmouse;
static int super;
static int mousewheel;
#define MOUSEQ 128u
static struct mouse_event mouseq[MOUSEQ];static unsigned mr,mw;
static int mousecmd(int c){if(kbdwait()<0)return 0;out(0x64,0xd4);if(kbdwait()<0)return 0;out(0x60,c);return kbdbyte()==0xfa;}
static void mouseinit(void){
 if(!kbd_available)return;
 if(kbdwait()<0)return;out(0x64,0xa8);if(kbdwait()<0)return;out(0x64,0x20);int cfg=kbdbyte();if(cfg<0)return;
 if(kbdwait()<0)return;out(0x64,0x60);if(kbdwait()<0)return;out(0x60,(cfg|2)&~32);
 if(!mousecmd(0xf6))return;
 /* IntelliMouse wheel extension: the 200/100/80 sample-rate signature
  * switches devices that support it to 4-byte packets with a wheel byte.
  * Reading the id back confirms the switch; otherwise packets stay 3 bytes. */
 if(mousecmd(0xf3)&&mousecmd(200)&&mousecmd(0xf3)&&mousecmd(100)&&mousecmd(0xf3)&&mousecmd(80)&&mousecmd(0xf2)){
  int id=kbdbyte();
  mousewheel=id==3||id==4;
 }
 /* Optional 200 Hz reporting; unsupported rates retain device defaults. */
 if(mousecmd(0xf3))mousecmd(200);
 hasmouse=mousecmd(0xf4);
}
static int compatible(int a,int b){return !a||!b||((a<0)==(b<0));}
static int mergeable(struct mouse_event a,struct mouse_event b){
 return a.buttons==b.buttons&&a.wheel==b.wheel&&compatible(a.dx,b.dx)&&compatible(a.dy,b.dy)
  &&a.dx+b.dx>=-4096&&a.dx+b.dx<=4096&&a.dy+b.dy>=-4096&&a.dy+b.dy<=4096;
}
static void mousepush(struct mouse_event e){
 /* Never add opposing motion: clipping at the screen edge makes that lossy.
  * Keep transitions distinct, and coalesce only short same-direction bursts. */
 if(mr!=mw){struct mouse_event *last=&mouseq[(mw-1)%MOUSEQ];
  if(mergeable(*last,e)){last->dx+=e.dx;last->dy+=e.dy;last->wheel+=e.wheel;return;}}
 if(mw-mr==MOUSEQ){
  unsigned i=mr;
  while(i+1!=mw&&mouseq[i%MOUSEQ].buttons!=mouseq[(i+1)%MOUSEQ].buttons)i++;
  if(i+1!=mw){
   /* Drop stale motion, not the only record of a button transition. */
   for(unsigned j=i;j+1!=mw;j++)mouseq[j%MOUSEQ]=mouseq[(j+1)%MOUSEQ];mw--;
  }else mr++;
 }
 mouseq[mw++%MOUSEQ]=e;
}
static uchar packet[4];static int packetcount;static uint packettime;
static void mousebyte(int b){
 if(packetcount&&(uint)(ticks-packettime)>10)packetcount=0;
 if(!packetcount&&!(b&8))return;
 packettime=ticks;packet[packetcount++]=b;
 if(packetcount!=(mousewheel?4:3))return;packetcount=0;
 int x=packet[1]-(packet[0]&16?256:0),y=packet[2]-(packet[0]&32?256:0);
 if(packet[0]&64)x=packet[0]&16?-255:255;
 if(packet[0]&128)y=packet[0]&32?-255:255;
 int wheel=0;
 if(mousewheel){wheel=(signed char)((packet[3]&15)<<4)>>4;wheel=-wheel;}
 mousepush((struct mouse_event){x,-y,(packet[0]&7)|(super?MOUSE_SUPER:0),wheel});
}
int mouseread(void*d,uint n){
 if(n<sizeof(struct mouse_event))return -1;if(mr==mw)return retry();
 uint done=0;while(mr!=mw&&n-done>=sizeof(struct mouse_event)){
  memcpy((char*)d+done,&mouseq[mr++%MOUSEQ],sizeof(struct mouse_event));done+=sizeof(struct mouse_event);
 }return done;
}
void hw(void)
{
	out(0x3f9, 0);
	out(0x3fb, 128);
	out(0x3f8, 1);
	out(0x3f9, 0);
	out(0x3fb, 3);
	out(0x3fa, 0xc7);
	out(0x3fc, 11);
	out(0x3ff, 0x5a);
	serial_available = in(0x3ff) == 0x5a;
	kbd_available = in(0x64) != 0xff;
	if (kbd_available && keyboard() < 0)
		kbd_available = 0;
	if (kbd_available)
		mouseinit();
	for (int i = 0; i < 2000; i++)
		screen[i] = 0x720;
	uint a = (uint)tss;
	uint *g = (void *)&gdt[5];
	g[0] = 103 | (a << 16);
	g[1] = (a & 0xff000000) | 0x8900 | ((a >> 16) & 255);
	tss[2] = 16;
	tss[25] = 104 << 16;
	struct desc gd = { sizeof(gdt) - 1, (uint)gdt }, id = { sizeof(idt) - 1, (uint)idt };
	asm volatile ("lgdt %0; ltr %%ax"::"m" (gd), "a"(40):"memory");
	for (int i = 0; i < 256; i++) {
		a = vectors[i];
		idt[i].lo = a;
		idt[i].hi = a >> 16;
		idt[i].cs = 8;
		idt[i].attr = i == 128 ? 0xee : 0x8e;
	}
	asm volatile ("lidt %0"::"m" (id));
	out(0x20, 17);
	out(0xa0, 17);
	out(0x21, 32);
	out(0xa1, 40);
	out(0x21, 4);
	out(0xa1, 2);
	out(0x21, 1);
	out(0xa1, 1);
	out(0x21,hasmouse?0xf8:0xfc);
	out(0xa1,hasmouse?0xef:255);
	out(0x43, 0x36);
	out(0x40, 11932 & 255);
	out(0x40, 11932 >> 8);
	uint b, c, d;
	asm volatile ("cpuid":"=a" (a), "=b"(b), "=c"(c), "=d"(d):"a"(0));
	memcpy(cpu, &b, 4);
	memcpy(cpu + 4, &d, 4);
	memcpy(cpu + 8, &c, 4);
	asm volatile ("cpuid":"=a" (signature), "=b"(b), "=c"(c), "=d"(d):"a"(1));
	if (!(d & 1))
		panic("i686 FPU unavailable");
	fpinit(d);
}

static uchar keys[128];
static uint kr, kw;
static int shift,ctrl,extended;
static uchar wmheld[128],extheld[128];
static int wmkey(int c,int shifted){
	int n=-1;
	if(c>='a'&&c<='z')n=c-'a';else if(c>='0'&&c<='9')n=26+c-'0';else if(c=='\n')n=36;
	return n<0?0:KEY_WM_BIND_BASE+n+(shifted?37:0);
}
static void keypush(int c)
{
	if (kw - kr < 128)
		keys[kw++ % 128] = (uchar)c;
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

/* Drain available bytes from both ports; each IRQ may cover multiple bytes.
 * Bound work so a broken controller cannot monopolize the kernel. */
void keyirq(void){
 if(!kbd_available)return;
 for(int i=0;i<32;i++){
  int status=in(0x64);if(!(status&1))break;
  int b=in(0x60);
  if(status&0xc0){if(status&32)packetcount=0;continue;}
  if(status&32)mousebyte(b);else keybyte(b);
 }
}

/* Buffered UART input lets Ctrl-C reach a running program without a read.
 * Never remove ordinary serial bytes just to inspect the interrupt key. */
static uchar serialq[512];
static uint sr,sw;
void serialpoll(void){
 if(!serial_available)return;
 for(int i=0;i<32&&sw-sr<sizeof(serialq)&&(in(0x3fd)&1);i++){
  int c=in(0x3f8);serialq[sw++%sizeof(serialq)]=c=='\r'?'\n':c;
 }
}
int takebreak(void){
 for(uint i=kr;i!=kw;i++)if(keys[i%128]==3){kr=i+1;return 1;}
 for(uint i=sr;i!=sw;i++)if(serialq[i%sizeof(serialq)]==3){sr=i+1;return 1;}
 return 0;
}
int input(int dev){
 if(dev!=4&&kr!=kw){if(keys[kr%128]==3&&consolejobactive())return -1;return keys[kr++%128];}
 if(dev!=3){serialpoll();if(sr!=sw){if(serialq[sr%sizeof(serialq)]==3&&consolejobactive())return -1;return serialq[sr++%sizeof(serialq)];}}
 return -1;
}
int inputready(int id){
 if(id==7)return mr!=mw;
 if(id==3)return kr!=kw;
 if(id!=4&&kr!=kw)return 1;
 if(!serial_available)return id==4;
 return sr!=sw||(in(0x3fd)&1);
}

/* Publish bytes only after every RDRAND sample succeeds. */
int hwentropy(uint addr,uint size)
{
    if(size>256)return -5;
    if(!valid(addr,size,1))return -14;
    if(!size)return 0;
    uint a,b,c,d,words[64];
    asm volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(1));
    if(!(c&(1u<<30)))return -38;
    int result=0;
    for(uint i=0;i<(size+3)/4;i++){
        uchar ready;
        int left=10;
        do {asm volatile("rdrand %0; setc %1":"=r"(words[i]),"=qm"(ready)::"cc");}
        while(!ready && --left);
        if(!ready){result=-5;break;}
    }
    if(!result)memcpy((void*)addr,words,size);
    memset(words,0,sizeof(words));
    return result;
}
