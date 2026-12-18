#include "platform.h"
#include "../../abi.h"
#include "../../font/unicode.h"
#define PAGE 4096ULL
#define FB_VA (5ULL<<30)
#define TABLES 16
static uint64_t directory[512] __attribute__((aligned(4096)));
static uint64_t pt[TABLES][512] __attribute__((aligned(4096)));
extern uint64_t pdpt[];
extern unsigned char _binary_glyphs_start[];
extern unsigned char _binary_unicodeglyphs_start[];
static volatile uint32_t *pixels;
static uint32_t width,height,stride,ink,x,y;
static int esc_state, csi_param[2], csi_n, csi_val, csi_have, csi_private;
static mxutf8 utf8state;
/* Hollow-box notdef glyphs for valid code points with no atlas entry:
 * one cell wide, and two cells wide (left/right halves). */
static const unsigned char boxhalf[16] = {
	0xff, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81,
	0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0xff,
};
static const unsigned char boxwide[32] = {
	0xff, 0xff, 0x80, 0x01, 0x80, 0x01, 0x80, 0x01,
	0x80, 0x01, 0x80, 0x01, 0x80, 0x01, 0x80, 0x01,
	0x80, 0x01, 0x80, 0x01, 0x80, 0x01, 0x80, 0x01,
	0x80, 0x01, 0x80, 0x01, 0x80, 0x01, 0xff, 0xff,
};

struct fbtag {
	uint32_t type,size;
	uint64_t addr;
	uint32_t pitch,width,height;
	uint8_t bpp,kind;
	uint16_t reserved;
	uint8_t red,red_bits,green,green_bits,blue,blue_bits;
} __attribute__((packed));

uint64_t framebuffer_init(const void *tag,size_t size,uint64_t limit,uint64_t *bytes)
{
	const struct fbtag *f=tag;
	if (pixels || size<sizeof(*f) || f->kind!=1 || f->bpp!=32 ||
	    f->width<8 || f->height<16 || f->width>f->pitch/4 ||
	    (f->pitch&3) || (f->addr&3) || !f->addr) return 0;
	if (f->red_bits!=8 || f->green_bits!=8 || f->blue_bits!=8 ||
	    f->red>24 || f->green>24 || f->blue>24) return 0;
	uint32_t r=170u<<f->red,g=170u<<f->green,b=170u<<f->blue; /* VGA text light grey (attr 7), not pure white: the emboldened fork glyphs glare at 255 */
	if ((r&g)||(g&b)||(r&b)) return 0;
	uint64_t len=(uint64_t)f->pitch*f->height,offset=f->addr&(PAGE-1);
	if (f->addr>=limit || len>limit-f->addr || len>TABLES*512*PAGE-offset) return 0;
	uint64_t base=f->addr-offset;
	for (size_t i=0;i*PAGE<len+offset;i++) {
		pt[i/512][i%512]=(base+i*PAGE)|0x1b;
		directory[i/512]=(uintptr_t)pt[i/512]|3;
	}
	pdpt[5]=(uintptr_t)directory|3;
	asm volatile("" ::: "memory");
	pixels=(void *)(FB_VA+offset);
	width=f->width; height=f->height; stride=f->pitch/4; ink=r|g|b;
	for (uint32_t row=0;row<height;row++)
		for (uint32_t col=0;col<width;col++) pixels[row*stride+col]=0;
	*bytes=len;
	return f->addr;
}
static void framebuffer_clear(void)
{
	for (uint32_t row=0;row<height;row++)
		for (uint32_t col=0;col<width;col++) pixels[row*stride+col]=0;
}
static void draw_cells(const unsigned char *bits,int rowbytes,int pixw,int cells)
{
	if (x+(uint32_t)pixw>width) { x=0; y+=16; }
	if (y+16>height) {
		for (uint32_t row=0;row<height;row++)
			for (uint32_t col=0;col<width;col++)
				pixels[row*stride+col]=row+16<height ? pixels[(row+16)*stride+col] : 0;
		y=(height/16-1)*16;
	}
	for (uint32_t row=0;row<16;row++)
		for (int col=0;col<pixw && x+(uint32_t)col<width;col++)
			pixels[(y+row)*stride+x+col]=(bits[row*rowbytes+col/8]&(128>>(col%8))) ? ink : 0;
	x+=cells*8;
}
static int csi_arg(int i,int dflt)
{
	int v=i<csi_n?csi_param[i]:-1;
	return v>0?v:dflt;
}
static void csi_dispatch(unsigned char f)
{
	if (csi_private) return;
	uint32_t maxy=height>=16?(height-1)/16*16:0;
	switch (f) {
	case 'H': case 'f': {
		uint32_t nx=(uint32_t)(csi_arg(1,1)-1)*8, ny=(uint32_t)(csi_arg(0,1)-1)*16;
		x=nx>width?width:nx; y=ny>maxy?maxy:ny; break;
	}
	case 'J': {
		int mode=csi_n>0&&csi_param[0]>=0?csi_param[0]:0;
		if (mode==2) framebuffer_clear();
		else if (mode==0) {
			for (uint32_t row=y;row<height;row++)
				for (uint32_t col=row==y?x:0;col<width;col++) pixels[row*stride+col]=0;
		} else if (mode==1) {
			for (uint32_t row=0;row<height;row++) {
				uint32_t lim=row<y?width:(row<y+16?x+8:0);
				if (lim>width) lim=width;
				for (uint32_t col=0;col<lim;col++) pixels[row*stride+col]=0;
			}
		}
		break;
	}
	case 'K': {
		int mode=csi_n>0&&csi_param[0]>=0?csi_param[0]:0;
		uint32_t x0=mode==2?0:mode==1?0:x, x1=mode==1?x+8:width;
		if (x1>width) x1=width;
		for (uint32_t row=y;row<y+16&&row<height;row++)
			for (uint32_t col=x0;col<x1;col++) pixels[row*stride+col]=0;
		break;
	}
	case 'A': { uint32_t d=(uint32_t)csi_arg(0,1)*16; y=y>d?y-d:0; break; }
	case 'B': y+=(uint32_t)csi_arg(0,1)*16; if (y>maxy) y=maxy; break;
	case 'C': x+=(uint32_t)csi_arg(0,1)*8; if (x>width) x=width; break;
	case 'D': { uint32_t d=(uint32_t)csi_arg(0,1)*8; x=x>d?x-d:0; break; }
	case 'G': { uint32_t nx=(uint32_t)(csi_arg(0,1)-1)*8; x=nx>width?width:nx; break; }
	case 'd': { uint32_t ny=(uint32_t)(csi_arg(0,1)-1)*16; y=ny>maxy?maxy:ny; break; }
	default: break;
	}
}
void framebuffer_put(char c)
{
	if (!pixels || graphics) return;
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
	if (cp=='\r') { x=0; return; }
	if (cp=='\n') { x=0; y+=16; return; }
	if (cp==8) { if (x>=8) x-=8; return; }
	if (cp=='\t') { uint32_t nx=(x/64+1)*64; x=nx; if (x>width) { x=0; y+=16; } return; }
	if (cp==12) { framebuffer_clear(); x=y=0; return; }
	if (cp<32 || cp==127) return;
	if (cp<128) {
		draw_cells(_binary_glyphs_start+16*(cp-32),1,8,1);
		return;
	}
	int cells=mx_cpwidth(cp);
	if (!cells) return;
	const struct mxuglyph *g=mx_unicode_find(_binary_unicodeglyphs_start,cp);
	if (g)
		draw_cells(g->bits,2,g->cells*8,g->cells);
	else if (cells==2)
		draw_cells(boxwide,2,16,2);
	else
		draw_cells(boxhalf,1,8,1);
}
static int fb_mode_set;
static uint32_t fb_w, fb_h;
static unsigned char vframe[1920*1080];
static int fb_pal_set;
static unsigned char fb_pal[256*3];
static uint32_t pal32[256];
static int fb_present_ready;
static void fb_build_pal(void){
	static const unsigned char def[16][3]={
		{0,0,0},{208,208,208},{136,136,136},{80,80,80},
		{168,168,168},{48,48,48},{0,0,0},{255,255,255},
		{0,0,0},{36,36,36},{48,60,72},{16,28,56},
		{16,56,56},{24,48,32},{64,24,36},{100,88,68}
	};
	for (int c=0;c<256;c++){
		uint32_t v=0;
		if (fb_pal_set)
			v=((uint32_t)fb_pal[c*3]<<16)|((uint32_t)fb_pal[c*3+1]<<8)|fb_pal[c*3+2];
		else if (c<16)
			v=((uint32_t)def[c][0]<<16)|((uint32_t)def[c][1]<<8)|def[c][2];
		pal32[c]=v;
	}
}
static uint32_t fb_console[800*600];
static int fb_console_saved;
static int fb_console_fits(void){
	return (uint64_t)stride*height <= sizeof(fb_console)/sizeof(fb_console[0]);
}
static void fb_present(void){
	uint32_t tw=width,th=(uint32_t)((uint64_t)fb_h*width/fb_w);
	if (th>height){th=height;tw=(uint32_t)((uint64_t)fb_w*height/fb_h);}
	if (!tw||!th) return;
	uint32_t offx=(width-tw)/2,offy=(height-th)/2;
	if (!fb_present_ready){
		for (uint32_t row=0;row<height;row++)
			for (uint32_t col=0;col<stride;col++)
				pixels[row*stride+col]=0;
		fb_present_ready=1;
	}
	uint32_t sy=0,syacc=0;
	for (uint32_t dy=0;dy<th;dy++){
		const uchar *src=vframe+(uint64_t)sy*fb_w;
		volatile uint32_t *dst=pixels+(uint64_t)(offy+dy)*stride+offx;
		uint32_t sx=0,sxacc=0;
		for (uint32_t dx=0;dx<tw;dx++){
			dst[dx]=pal32[src[sx]];
			sxacc+=fb_w;
			while (sxacc>=tw){sxacc-=tw;sx++;}
		}
		syacc+=fb_h;
		while (syacc>=th){syacc-=th;sy++;}
	}
}
void fb_device_open(void){
	graphics=1;
	if (fb_console_fits()){
		for (uint64_t i=0;i<(uint64_t)stride*height;i++) fb_console[i]=pixels[i];
		fb_console_saved=1;
	}
	fb_present_ready=0;
	fb_pal_set=0;fb_build_pal();
}
void fb_device_close(void){
	if (fb_console_saved){
		for (uint64_t i=0;i<(uint64_t)stride*height;i++) pixels[i]=fb_console[i];
		fb_console_saved=0;
	}
	fb_present_ready=0;
	graphics=0;fb_pal_set=0;fb_build_pal();
}
static int fb_mode_ok(uint32_t w,uint32_t h){
	return (w==640&&h==480)||(w==1024&&h==768)||(w==1280&&h==720)||(w==1920&&h==1080);
}
static int fb_apply_mode(uint32_t w,uint32_t h){
	if (!fb_mode_ok(w,h)) return -1;
	if (fb_mode_set && (fb_w!=w||fb_h!=h)) for (uint64_t i=0;i<(uint64_t)fb_w*fb_h;i++) vframe[i]=0;
	fb_w=w;fb_h=h;fb_mode_set=1;fb_present_ready=0;
	return 0;
}
long fb_device_write(const void *buf,size_t len){
	if (len==sizeof(struct fbmode)){
		struct fbmode m;
		__builtin_memcpy(&m,buf,sizeof(m));
		if (fb_apply_mode(m.width,m.height)<0) return -1;
		return (long)len;
	}
	if (len==sizeof(struct fbconfig)){
		struct fbconfig c;
		__builtin_memcpy(&c,buf,sizeof(c));
		if (c.flags&~FB_BANKED) return -1;
		if (fb_apply_mode(c.width,c.height)<0) return -1;
		return (long)len;
	}
	if (len==sizeof(struct fbpalette)){
		const struct fbpalette *p=(const void *)buf;
		if (p->magic!=FB_PALETTE_MAGIC) return -1;
		__builtin_memcpy(fb_pal,p->rgb,sizeof(fb_pal));
		fb_pal_set=1;
		fb_build_pal();
		return (long)len;
	}
	if (len==sizeof(struct fbupdate)){
		uint pixels,count;
		__builtin_memcpy(&pixels,buf,sizeof(pixels));
		__builtin_memcpy(&count,buf+4,sizeof(count));
		if (count<1||count>FB_DAMAGE_MAX) return -1;
		if (!fb_mode_set) return -1;
		uint64_t framebytes=(uint64_t)fb_w*fb_h;
		if (!task_accessible(pixels,framebytes,0)) return -1;
		for (uint i=0;i<count;i++){
			struct fbrect r;
			__builtin_memcpy(&r,(const void *)(buf+8+(size_t)i*16),sizeof(r));
			if (r.w==0||r.h==0||r.x>=fb_w||r.y>=fb_h||r.w>fb_w-r.x||r.h>fb_h-r.y) return -1;
			for (uint j=0;j<r.h;j++){
				if (task_copy_in(pixels+((uint64_t)(r.y+j)*fb_w+r.x),vframe+((uint64_t)(r.y+j)*fb_w+r.x),(size_t)r.w)) return -1;
			}
		}
		fb_present();
		return (long)len;
	}
	if (!fb_mode_set) return -1;
	uint64_t framebytes=(uint64_t)fb_w*fb_h;
	if (len!=(size_t)framebytes) return -1;
	if (!task_accessible((uint64_t)(uintptr_t)buf,framebytes,0)) return -1;
	for (size_t i=0;i<len;i++) vframe[i]=((const uchar *)buf)[i];
	fb_present();
	return (long)len;
}
