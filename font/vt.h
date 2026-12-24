#ifndef XII_VT_H
#define XII_VT_H
#include "unicode.h"
enum { VT_BOLD=1, VT_UNDER=2, VT_INVERSE=4, VT_FG=8, VT_BG=16, VT_WIDE=32, VT_RIGHT=64 };
enum { VT_NONE, VT_CHAR, VT_ESC, VT_CSI, VT_OSC };
#define VT_PARAMS 16
struct vtparser {
	mxutf8 utf8;
	unsigned cp;
	int state,n,param[VT_PARAMS],length;
	unsigned char private,middle,final;
	char osc[96];
};
struct vtcell { unsigned cp; unsigned char attr,fg,bg,reserved; };
struct vtpen { int x,y,lines; unsigned char attr,fg,bg; };
struct vt {
	struct vtcell *cell,*screen[2];
	int cols,rows,top,bottom,hidden,alternate;
	unsigned last;
	struct vtpen pen,saved,primary;
};
static inline int vt_parse(struct vtparser *p,unsigned char c)
{
	if (p->state==3) {
		if (c==7 || c==27) { p->osc[p->length]=0; p->state=c==27; return VT_OSC; }
		if (p->length<(int)sizeof(p->osc)-1) p->osc[p->length++]=c;
		return VT_NONE;
	}
	if (p->state==1) {
		if (c>=0x20 && c<=0x2f) { p->middle=c; return VT_NONE; }
		if (c=='[' && !p->middle) {
			p->state=2; p->n=0; p->private=0;
			for (int i=0;i<VT_PARAMS;i++) p->param[i]=0;
			return VT_NONE;
		}
		if (c==']' && !p->middle) { p->state=3; p->length=0; return VT_NONE; }
		p->state=0; p->final=c;
		return VT_ESC;
	}
	if (p->state==2) {
		if (c>='0' && c<='9') {
			if (!p->n) p->n=1;
			int *v=p->param+p->n-1;
			if (*v<10000) *v=*v*10+c-'0';
			return VT_NONE;
		}
		if (c==';' || c==':') { p->n+=p->n ? 1 : 2; if (p->n>VT_PARAMS) p->n=VT_PARAMS; return VT_NONE; }
		if (c>='<' && c<='?') { p->private=c; return VT_NONE; }
		if (c>=0x20 && c<=0x2f) { p->middle=c; return VT_NONE; }
		p->state=0; p->final=c;
		if (c>=0x40 && c<=0x7e && !p->middle) return VT_CSI;
		if (c!=27) return VT_NONE;
	}
	if (c==27) { p->state=1; p->middle=0; mxutf8_init(&p->utf8); return VT_NONE; }
	int r=mxutf8_feed(&p->utf8,c,&p->cp);
	if (r==MXU_REPROCESS) r=mxutf8_feed(&p->utf8,c,&p->cp);
	return r==MXU_DONE ? VT_CHAR : VT_NONE;
}
static inline int vt_arg(const struct vtparser *p,int i,int missing)
{
	return i<p->n && p->param[i] ? p->param[i] : missing;
}
static inline void vt_rgb(unsigned color,unsigned char rgb[3])
{
	static const unsigned char base[16][3]={{0,0,0},{170,0,0},{0,170,0},{170,85,0},{0,0,170},{170,0,170},{0,170,170},
		{170,170,170},{85,85,85},{255,85,85},{85,255,85},{255,255,85},{85,85,255},{255,85,255},{85,255,255},{255,255,255}};
	for (int i=0;i<3;i++) {
		unsigned level=color<16 ? 0 : (color-16)/(i==0 ? 36 : i==1 ? 6 : 1)%6;
		rgb[i]=color<16 ? base[color][i] : color>=232 ? 8+(color-232)*10 : level ? 55+level*40 : 0;
	}
}
static inline void vt_color(const struct vtparser *p,int *i,struct vtpen *pen,int back)
{
	int color=-1;
	if (*i+2<p->n && p->param[*i+1]==5) { color=p->param[*i+2]; *i+=2; }
	else if (*i+4<p->n && p->param[*i+1]==2) {
		const int *v=p->param+*i+2;
		color=16+(v[0]+25)/51*36+(v[1]+25)/51*6+(v[2]+25)/51;
		*i+=4;
	}
	if (color<0 || color>255) return;
	if (back) { pen->bg=color; pen->attr|=VT_BG; }
	else { pen->fg=color; pen->attr|=VT_FG; }
}
static inline void vt_style(struct vtpen *pen,const struct vtparser *p)
{
	for (int i=0;i<p->n || !i;i++) {
		int v=p->param[i];
		if (!v) pen->attr=0;
		else if (v==1) pen->attr|=VT_BOLD;
		else if (v==4) pen->attr|=VT_UNDER;
		else if (v==7) pen->attr|=VT_INVERSE;
		else if (v==22) pen->attr&=~VT_BOLD;
		else if (v==24) pen->attr&=~VT_UNDER;
		else if (v==27) pen->attr&=~VT_INVERSE;
		else if (v==39) pen->attr&=~VT_FG;
		else if (v==49) pen->attr&=~VT_BG;
		else if (v==38 || v==48) vt_color(p,&i,pen,v==48);
		else if ((v>=30 && v<38) || (v>=90 && v<98)) { pen->fg=v<90 ? v-30 : v-82; pen->attr|=VT_FG; }
		else if ((v>=40 && v<48) || (v>=100 && v<108)) { pen->bg=v<100 ? v-40 : v-92; pen->attr|=VT_BG; }
	}
}
static inline void vt_clear(struct vt *v,int from,int to)
{
	struct vtcell empty={0,v->pen.attr&VT_BG,0,v->pen.attr&VT_BG ? v->pen.bg : 0,0};
	for (int i=from;i<to;i++) v->cell[i]=empty;
}
static inline void vt_scroll(struct vt *v,int top,int bottom,int n)
{
	int c=v->cols,size=(bottom-top)*c,by=(n<0 ? -n : n)*c;
	struct vtcell *cell=v->cell+top*c;
	if (by>size) by=size;
	if (n>0) for (int i=0;i<size-by;i++) cell[i]=cell[i+by];
	else for (int i=size;i-->by;) cell[i]=cell[i-by];
	vt_clear(v,n>0 ? bottom*c-by : top*c,n>0 ? bottom*c : top*c+by);
}
static inline void vt_reset(struct vt *v)
{
	v->pen=v->saved=v->primary=(struct vtpen){0};
	v->top=0; v->bottom=v->rows; v->hidden=0; v->alternate=0; v->last=0;
	v->cell=v->screen[0];
	vt_clear(v,0,v->rows*v->cols);
}
static inline void vt_alternate(struct vt *v,int on)
{
	if (on==v->alternate) return;
	if (on) v->primary=v->pen;
	v->alternate=on; v->cell=v->screen[on];
	v->top=0; v->bottom=v->rows;
	if (on) vt_clear(v,0,v->rows*v->cols);
	else v->pen=v->primary;
}
static inline void vt_down(struct vt *v)
{
	if (v->pen.y==v->bottom-1) vt_scroll(v,v->top,v->bottom,1);
	else if (v->pen.y<v->rows-1) v->pen.y++;
}
static inline void vt_put(struct vt *v,unsigned cp)
{
	static const unsigned short lines[]={0x25c6,0x2592,' ',' ',' ',' ',0xb0,0xb1,' ',' ',0x2518,0x2510,0x250c,0x2514,0x253c,
		0x2500,0x2500,0x2500,0x2500,0x2500,0x251c,0x2524,0x2534,0x252c,0x2502,0x2264,0x2265,0x3c0,0x2260,0xa3,0xb7};
	struct vtpen *pen=&v->pen;
	if ((pen->lines&(pen->lines>>2 ? 2 : 1)) && cp>='`' && cp<='~') cp=lines[cp-'`'];
	int wide=mx_cpwidth(cp);
	if (cp<32 || cp==127 || !wide || wide>v->cols) return;
	if (pen->x+wide>v->cols) { pen->x=0; vt_down(v); }
	for (int i=0;i<wide;i++)
		v->cell[pen->y*v->cols+pen->x++]=(struct vtcell){cp,pen->attr|(wide>1 ? VT_WIDE : 0)|(i ? VT_RIGHT : 0),pen->fg,pen->bg,0};
	v->last=cp;
}
static inline void vt_control(struct vt *v,unsigned c)
{
	struct vtpen *pen=&v->pen;
	switch (c) {
	case 8: if (pen->x) pen->x--; break;
	case '\t': pen->x=(pen->x/8+1)*8; if (pen->x>=v->cols) pen->x=v->cols-1; break;
	case '\n': case 11: pen->x=0; vt_down(v); break;
	case 12: pen->x=pen->y=0; vt_clear(v,0,v->rows*v->cols); break;
	case '\r': pen->x=0; break;
	case 14: pen->lines|=4; break;
	case 15: pen->lines&=~4; break;
	}
}
static inline void vt_escape(struct vt *v,const struct vtparser *p)
{
	struct vtpen *pen=&v->pen;
	if (p->middle=='(' || p->middle==')') {
		int g=p->middle=='(' ? 1 : 2;
		pen->lines=p->final=='0' ? pen->lines|g : pen->lines&~g;
		return;
	}
	if (p->middle) return;
	switch (p->final) {
	case '7': v->saved=*pen; break;
	case '8': *pen=v->saved; break;
	case 'c': vt_reset(v); break;
	case 'E': pen->x=0; vt_down(v); break;
	case 'D': vt_down(v); break;
	case 'M': if (pen->y==v->top) vt_scroll(v,v->top,v->bottom,-1); else if (pen->y) pen->y--; break;
	}
}
static inline int vt_clamp(int value,int limit) { return value<0 ? 0 : value>=limit ? limit-1 : value; }
static inline void vt_csi(struct vt *v,const struct vtparser *p)
{
	struct vtpen *pen=&v->pen;
	int n=vt_arg(p,0,1),mode=p->param[0],x=vt_clamp(pen->x,v->cols),row=pen->y*v->cols,at=row+x,left=v->cols-x;
	if (p->private) {
		if (p->private!='?' || (p->final!='h' && p->final!='l')) return;
		for (int i=0;i<p->n;i++) {
			if (p->param[i]==25) v->hidden=p->final=='l';
			else if (p->param[i]==47 || p->param[i]==1047 || p->param[i]==1049) vt_alternate(v,p->final=='h');
		}
		return;
	}
	switch (p->final) {
	case 'A': pen->x=x; pen->y=vt_clamp(pen->y-n,v->rows); break;
	case 'B': case 'e': pen->x=x; pen->y=vt_clamp(pen->y+n,v->rows); break;
	case 'C': case 'a': pen->x=vt_clamp(x+n,v->cols); break;
	case 'D': pen->x=vt_clamp(x-n,v->cols); break;
	case 'E': pen->x=0; pen->y=vt_clamp(pen->y+n,v->rows); break;
	case 'F': pen->x=0; pen->y=vt_clamp(pen->y-n,v->rows); break;
	case 'G': case '`': pen->x=vt_clamp(n-1,v->cols); break;
	case 'H': case 'f': pen->y=vt_clamp(n-1,v->rows); pen->x=vt_clamp(vt_arg(p,1,1)-1,v->cols); break;
	case 'd': pen->y=vt_clamp(n-1,v->rows); break;
	case 'J': vt_clear(v,mode ? 0 : at,mode==1 ? at+1 : v->rows*v->cols); break;
	case 'K': vt_clear(v,mode ? row : at,mode==1 ? at+1 : row+v->cols); break;
	case 'X': vt_clear(v,at,at+(n<left ? n : left)); break;
	case 'L': case 'M':
		if (pen->y>=v->top && pen->y<v->bottom) vt_scroll(v,pen->y,v->bottom,p->final=='M' ? n : -n);
		break;
	case 'S': vt_scroll(v,v->top,v->bottom,n); break;
	case 'T': vt_scroll(v,v->top,v->bottom,-n); break;
	case 'P': case '@':
		if (n>left) n=left;
		if (p->final=='P') for (int i=at;i<row+v->cols-n;i++) v->cell[i]=v->cell[i+n];
		else for (int i=row+v->cols;i-->at+n;) v->cell[i]=v->cell[i-n];
		if (p->final=='P') vt_clear(v,row+v->cols-n,row+v->cols); else vt_clear(v,at,at+n);
		break;
	case 'b': while (n-->0 && v->last) vt_put(v,v->last); break;
	case 'm': vt_style(pen,p); break;
	case 'r': {
		int bottom=vt_arg(p,1,v->rows);
		if (bottom>v->rows) bottom=v->rows;
		if (n>=bottom) break;
		v->top=n-1; v->bottom=bottom; pen->x=pen->y=0;
		break;
	}
	case 's': v->saved=*pen; break;
	case 'u': *pen=v->saved; break;
	}
}
static inline void vt_event(struct vt *v,const struct vtparser *p,int event)
{
	if (event==VT_CSI) vt_csi(v,p);
	else if (event==VT_ESC) vt_escape(v,p);
	else if (event==VT_CHAR && p->cp<32) vt_control(v,p->cp);
	else if (event==VT_CHAR) vt_put(v,p->cp);
}
#endif
