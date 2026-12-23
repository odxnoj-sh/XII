#include "platform.h"
#include "../../abi.h"
#include "../../font/unicode.h"
#define PAGE 4096ULL
#define FB_VA (5ULL<<30)
#define TABLES 34
#define CELLS 131072
#define LINE 7680
#define WIDE (1u<<30)
#define RIGHT (1u<<31)
static uint64_t directory[512] __attribute__((aligned(4096)));
static uint64_t pt[TABLES][512] __attribute__((aligned(4096)));
extern uint64_t pdpt[];
extern unsigned char _binary_glyphs_start[];
extern unsigned char _binary_unicodeglyphs_start[];
static volatile uint8_t *pixels;
static uint32_t width,height,pitch,depth,red,green,blue;
static uint32_t grid[CELLS],cols,rows,zoom,x,y;
static int esc_state, csi_param[2], csi_n, csi_val, csi_have, csi_private;
static mxutf8 utf8state;

struct fbtag {
	uint32_t type,size;
	uint64_t addr;
	uint32_t pitch,width,height;
	uint8_t bpp,kind;
	uint16_t reserved;
	uint8_t red,red_bits,green,green_bits,blue,blue_bits;
} __attribute__((packed));

static uint32_t color(unsigned r,unsigned g,unsigned b)
{
	return r<<red | g<<green | b<<blue;
}
static void span(uint32_t col,uint32_t row,const uint32_t *line,uint32_t n)
{
	volatile uint8_t *out=pixels+(uint64_t)row*pitch+col*depth;
	if (depth==4) {
		for (uint32_t i=0;i<n;i++) ((volatile uint32_t *)out)[i]=line[i];
		return;
	}
	for (uint32_t i=0;i<n;i++,out+=3) {
		out[0]=line[i]; out[1]=line[i]>>8; out[2]=line[i]>>16;
	}
}
static void wash(void)
{
	static const uint32_t black[LINE];
	for (uint32_t row=0;row<height;row++) span(0,row,black,width);
}
int framebuffer_present(void) { return pixels!=0; }
static void write_combining(void)
{
	unsigned a,b,c,d;
	asm volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(1));
	if (!(d&(1u<<16))) return;
	asm volatile("rdmsr":"=a"(a),"=d"(d):"c"(0x277));
	a=(a&~0xff00u)|0x100;
	asm volatile("wrmsr"::"a"(a),"d"(d),"c"(0x277));
}
uint64_t framebuffer_init(const void *tag,size_t size,uint64_t limit,uint64_t *bytes)
{
	const struct fbtag *f=tag;
	if (pixels || size<sizeof(*f) || f->kind!=1 || (f->bpp!=32 && f->bpp!=24) ||
	    f->width<320 || f->height<200 || f->width>LINE || f->width>f->pitch/(f->bpp/8) ||
	    (f->bpp==32 && ((f->pitch|f->addr)&3)) || !f->addr) return 0;
	if (f->red_bits!=8 || f->green_bits!=8 || f->blue_bits!=8 ||
	    f->red>f->bpp-8 || f->green>f->bpp-8 || f->blue>f->bpp-8) return 0;
	red=f->red; green=f->green; blue=f->blue;
	if ((color(170,0,0)&color(0,170,0)) || (color(0,170,0)&color(0,0,170)) ||
	    (color(170,0,0)&color(0,0,170))) return 0;
	uint64_t len=(uint64_t)f->pitch*f->height,offset=f->addr&(PAGE-1);
	if (f->addr>=limit || len>limit-f->addr || len>TABLES*512*PAGE-offset) return 0;
	uint64_t base=f->addr-offset;
	write_combining();
	for (size_t i=0;i*PAGE<len+offset;i++) {
		pt[i/512][i%512]=(base+i*PAGE)|0x0b;
		directory[i/512]=(uintptr_t)pt[i/512]|3;
	}
	pdpt[5]=(uintptr_t)directory|3;
	asm volatile("" ::: "memory");
	pixels=(void *)(FB_VA+offset);
	width=f->width; height=f->height; pitch=f->pitch; depth=f->bpp/8;
	zoom=width>=2560 ? 2 : 1;
	cols=width/(8*zoom); rows=height/(16*zoom);
	wash();
	*bytes=len;
	return f->addr;
}
static void paint(uint32_t col,uint32_t row)
{
	uint32_t cell=grid[row*cols+col],cp=cell&0x1fffff,half=cell>>31,ink=color(170,170,170);
	const struct mxuglyph *g=cp<128 ? 0 : mx_unicode_find(_binary_unicodeglyphs_start,cp);
	uint32_t line[16];
	if (graphics) return;
	for (uint32_t j=0;j<16;j++) {
		uint8_t bits;
		if (!cp) bits=0;
		else if (cp<128) bits=_binary_glyphs_start[16*(cp-32)+j];
		else if (g) bits=g->bits[j*2+half];
		else if (!j || j==15) bits=0xff;
		else bits=(half ? 0 : 0x80)|((cell&WIDE) && !half ? 0 : 1);
		for (uint32_t i=0;i<8*zoom;i++) line[i]=bits&(128>>(i/zoom)) ? ink : 0;
		for (uint32_t z=0;z<zoom;z++) span(col*8*zoom,(row*16+j)*zoom+z,line,8*zoom);
	}
}
static void place(uint32_t col,uint32_t row,uint32_t cell)
{
	uint32_t *old=grid+row*cols+col;
	if (*old==cell) return;
	*old=cell;
	paint(col,row);
}
static void blank(uint32_t from,uint32_t to)
{
	if (to>rows*cols) to=rows*cols;
	for (;from<to;from++) place(from%cols,from/cols,0);
}
static void emit(uint32_t cp,uint32_t wide)
{
	if (x+1+wide>cols) { x=0; y++; }
	if (y>=rows) {
		for (uint32_t i=0;i<(rows-1)*cols;i++) place(i%cols,i/cols,grid[i+cols]);
		blank((rows-1)*cols,rows*cols);
		y=rows-1;
	}
	place(x++,y,wide ? cp|WIDE : cp);
	if (wide) place(x++,y,cp|WIDE|RIGHT);
}
static int csi_arg(int i,int dflt)
{
	int v=i<csi_n?csi_param[i]:-1;
	return v>0?v:dflt;
}
static void csi_dispatch(unsigned char f)
{
	uint32_t n=csi_arg(0,1),at=y*cols+x;
	int mode=csi_n>0&&csi_param[0]>=0?csi_param[0]:0;
	if (csi_private) return;
	if (y>=rows) at=rows*cols;
	switch (f) {
	case 'H': case 'f': y=n-1; x=csi_arg(1,1)-1; break;
	case 'J':
		blank(mode ? 0 : at,mode==1 ? at+1 : rows*cols); break;
	case 'K':
		if (y<rows) blank(mode ? y*cols : at,mode==1 ? at+1 : (y+1)*cols);
		break;
	case 'A': y=y>n?y-n:0; break;
	case 'B': y+=n; break;
	case 'C': x+=n; break;
	case 'D': x=x>n?x-n:0; break;
	case 'G': x=n-1; break;
	case 'd': y=n-1; break;
	default: return;
	}
	if (x>cols) x=cols;
	if (y>=rows && f!='J' && f!='K') y=rows-1;
}
void framebuffer_put(char c)
{
	if (!pixels) return;
	unsigned char uc=(unsigned char)c;
	if (esc_state==1) {
		if (uc=='[') { esc_state=2; csi_n=0; csi_val=0; csi_have=0; csi_private=0; }
		else esc_state=0;
		mxutf8_init(&utf8state); return;
	}
	if (esc_state==2) {
		if (uc>='0'&&uc<='9') { csi_val=csi_val*10+(uc-'0'); if (csi_val>999) csi_val=999; csi_have=1; return; }
		if (uc==';') { if (csi_n<2) csi_param[csi_n++]=csi_have?csi_val:-1; csi_val=0; csi_have=0; return; }
		if (uc=='?'||uc=='<'||uc=='>'||uc=='=') { csi_private=1; return; }
		if (uc>=0x20&&uc<=0x2f) return;
		if (uc>=0x40&&uc<=0x7e) {
			if (csi_n<2&&(csi_have||csi_n>0)) csi_param[csi_n++]=csi_have?csi_val:-1;
			csi_dispatch(uc); esc_state=0; mxutf8_init(&utf8state); return;
		}
		esc_state=0;
		if (uc==27) { esc_state=1; mxutf8_init(&utf8state); return; }
	}
	if (uc==27) { esc_state=1; mxutf8_init(&utf8state); return; }
	unsigned cp;
	int r=mxutf8_feed(&utf8state,uc,&cp);
	if (r==MXU_PENDING || r==MXU_INVALID) return;
	if (r==MXU_REPROCESS) {
		r=mxutf8_feed(&utf8state,uc,&cp);
		if (r!=MXU_DONE) return;
	}
	switch (cp) {
	case '\r': x=0; return;
	case '\n': x=0; y++; return;
	case 8: if (x) x--; return;
	case '\t': x=(x/8+1)*8; if (x>cols) { x=0; y++; } return;
	case 12: blank(0,rows*cols); x=y=0; return;
	}
	if (cp<32 || cp==127) return;
	int n=mx_cpwidth(cp);
	if (n) emit(cp,n==2);
}
static uint32_t fb_w,fb_h,factor,offx,offy,palette[256];
static void fb_palette(const uchar (*rgb)[3])
{
	for (int c=0;c<256;c++) palette[c]=color(rgb[c][0],rgb[c][1],rgb[c][2]);
}
void fb_device_open(void)
{
	static const uchar grey[256][3]={{0,0,0},{208,208,208},{136,136,136},{80,80,80},
		{168,168,168},{48,48,48},{0,0,0},{255,255,255}};
	graphics=1;
	fb_w=fb_h=0;
	fb_palette(grey);
}
void fb_device_close(void)
{
	graphics=0;
	if (!pixels) return;
	wash();
	for (uint32_t i=0;i<rows*cols;i++) if (grid[i]) paint(i%cols,i/cols);
}
static int fb_mode(uint32_t w,uint32_t h)
{
	if (!pixels || w<320 || h<200 || w>width || h>height) return -22;
	fb_w=w; fb_h=h;
	factor=width/w<height/h ? width/w : height/h;
	offx=(width-w*factor)/2; offy=(height-h*factor)/2;
	wash();
	return 0;
}
static int fb_rect(uint64_t src,struct fbrect r)
{
	static uchar in[LINE];
	static uint32_t line[LINE];
	for (uint32_t j=0;j<r.h;j++) {
		if (task_copy_in(src+(uint64_t)(r.y+j)*fb_w+r.x,in,r.w)) return -14;
		for (uint32_t i=0,k=0;i<r.w;i++)
			for (uint32_t z=0;z<factor;z++) line[k++]=palette[in[i]];
		for (uint32_t z=0;z<factor;z++) span(offx+r.x*factor,offy+(r.y+j)*factor+z,line,r.w*factor);
	}
	return 0;
}
long fb_device_read(void *buf,size_t len)
{
	struct fbinfo info={width,height,width,height};
	if (!pixels || len<sizeof(info)) return -22;
	__builtin_memcpy(buf,&info,sizeof(info));
	return sizeof(info);
}
long fb_device_write(const void *buf,size_t len)
{
	int rc=0;
	if (len==sizeof(struct fbmode) || len==sizeof(struct fbconfig)) {
		const struct fbmode *m=buf;
		if (len==sizeof(struct fbconfig) && (((const struct fbconfig *)buf)->flags&~FB_BANKED)) return -22;
		rc=fb_mode(m->width,m->height);
	} else if (len==sizeof(struct fbpalette)) {
		const struct fbpalette *p=buf;
		if (p->magic!=FB_PALETTE_MAGIC) return -22;
		fb_palette(p->rgb);
	} else if (len==sizeof(struct fbupdate)) {
		struct fbupdate u;
		__builtin_memcpy(&u,buf,sizeof(u));
		if (!fb_w || !u.count || u.count>FB_DAMAGE_MAX) return -22;
		if (!task_accessible(u.pixels,(uint64_t)fb_w*fb_h,0)) return -14;
		for (uint i=0;i<u.count;i++) {
			struct fbrect r=u.rect[i];
			if (!r.w || !r.h || r.x>=fb_w || r.y>=fb_h || r.w>fb_w-r.x || r.h>fb_h-r.y) return -22;
		}
		for (uint i=0;i<u.count && !rc;i++) rc=fb_rect(u.pixels,u.rect[i]);
	} else if (fb_w && len==(uint64_t)fb_w*fb_h) {
		rc=fb_rect((uintptr_t)buf,(struct fbrect){0,0,fb_w,fb_h});
	} else return -22;
	return rc ? rc : (long)len;
}
