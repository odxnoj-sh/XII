#include "k.h"
#include "../font/unicode.h"
#include "nic.h"
const struct nic *const nics[] = { &rtl8139, &e1000, 0 };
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

static int pos;
int serial_available;
ushort textgrid[2000];
extern uchar _binary_build_unicodefont_start[];
static mxutf8 screenutf8;
static void cell(int i, ushort v)
{
	textgrid[i] = v;
	textcell(i);
}
static void screen_scroll(void)
{
	for (int i = 0; i < 2000; i++) {
		ushort v = i < 1920 ? textgrid[i + 80] : 0x720;
		if (v != textgrid[i])
			cell(i, v);
	}
	pos -= 80;
}
static int esc_state, csi_param[2], csi_n, csi_val, csi_have, csi_private;
static void screen_blank(int a, int b)
{
	if (a < 0)
		a = 0;
	if (b > 2000)
		b = 2000;
	for (int i = a; i < b; i++)
		cell(i, 0x720);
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

static void screenput(int c)
{
	if (c == 12) {
		for (int i = 0; i < 2000; i++)
			cell(i, 0x720);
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
			textcaret(pos);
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
			cell(pos++, 0x700 | (uchar)cp);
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
						cell(pos++, 0x700 | ' ');
					if (pos >= 2000)
						screen_scroll();
				}
				if (pos + cells > 2000)
					screen_scroll();
				for (int i = 0; i < cells; i++)
					cell(pos++, 0x700 | ((slot + i) & 255) | ((slot + i) & 256) << 3);
			}
		}
	}
	if (pos >= 2000)
		screen_scroll();
	textcaret(pos);
}
void vgaconsole(int c)
{
	screenput(c);
}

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

char cpu[16], cpumodel[49];
uint signature;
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
	inputinit();
	for (int i = 0; i < 2000; i++)
		cell(i, 0x720);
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
	cpubrand(cpumodel);
	if (!(d & 1))
		panic("i686 FPU unavailable");
	fpinit(d);
}

static uchar serialq[512];
static uint sr,sw;
void serialpoll(void){
 if(!serial_available)return;
 for(int i=0;i<32&&sw-sr<sizeof(serialq)&&(in(0x3fd)&1);i++){
  int c=in(0x3f8);serialq[sw++%sizeof(serialq)]=c=='\r'?'\n':c;
 }
}
int takebreak(void){
 if(dropbreak())return 1;
 for(uint i=sr;i!=sw;i++)if(serialq[i%sizeof(serialq)]==3){sr=i+1;return 1;}
 return 0;
}
int input(int dev){
 if(dev!=4&&keyready())return keybreak()&&consolejobactive()?-1:keyget();
 if(dev!=3){serialpoll();if(sr!=sw){if(serialq[sr%sizeof(serialq)]==3&&consolejobactive())return -1;return serialq[sr++%sizeof(serialq)];}}
 return -1;
}
int inputready(int id){
 if(id==7)return mouseready();
 if(id==3)return keyready();
 if(id!=4&&keyready())return 1;
 if(!serial_available)return id==4;
 return sr!=sw||(in(0x3fd)&1);
}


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
