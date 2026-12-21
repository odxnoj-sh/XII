#include "u.h"
#include "../font/unicode.h"
static int W=640,H=480,scale=0,COLS=106;
static int termfont=1,termw=8,termh=18,inkw=8,inkh=16;
static uchar imported[95*24*2];
static int uifont=3,uiw=8,uih=16,termexplicit,uiexplicit;
static uchar uiimported[95*24*2];
extern uchar _binary_build_consolefont_start[];
extern uchar _binary_build_unicodefont_start[];
extern uchar _binary_build_font_start[];
#define U(n) ((n)*scale)
#define TS(n) ((n)*(termscale?termscale:scale))
#define CW TS(termw)
#define CH TS(termh)
#define TBAR U(uih+4)
#define FRAME 2
#define EDGE U(3)
#define WINDOWS 8
#define HISTORY 64
#define MAXROWS 128
#define LINEW 512
#define TERMW 320
#define PATHW 192
#define UNDO_DEPTH 16
#define UNDO_BYTES 4096
#define SNARF_MAX 8192
#define CMD_MAX 2048
#define KEYQ 128
#define BLACK 0
#define GRAY 2
#define WHITE 7
#define FRAME_BYTES (W*H)
#define MENU_MAX (WINDOWS+5)
#define TAGH (U(uih+4))
static int termscale;
static uchar *pixels;
static char *history;
static const char *notice;
static char wmwd[PATHW]="/";
struct rect {int x,y,w,h;};
enum { W_TERM,W_FILE,W_OUT };
enum { U_INS,U_DEL };
struct uop {int kind,row,col,len,off;};
struct window {
	int x,y,w,h,pid,input,output,hidden,used,kind;
	int col,row,scroll,firstrow,bottom;
	int khead,ktail;
	int paintrow,paintfirst,painttotal;
	int escstate,csin,csihave,csival,csiparam[2],csiprivate;
	char keys[KEYQ];
	ushort length[MAXROWS];
	char *lines;
	char name[PATHW],dir[PATHW],tag[64];
	int fnrows,modified;
	int hassel,sr,sc,er,ec;
	int tagsel,tags,tage;
	char shline[PATHW];
	int shlen;
	struct uop undo[UNDO_DEPTH],redo[UNDO_DEPTH];
	int undon,redon,undoff;
	char undodata[UNDO_BYTES];
};
static struct window windows[WINDOWS];
static int order[WINDOWS],count,focus=-1,mx,my,buttons;
static char *filefree[WINDOWS];
static int nfilefree,frameheap;
static char snarf[SNARF_MAX];
static int snarf_len;
static char selbuf[SNARF_MAX];
static char cmdbuf[CMD_MAX];
static char searchbuf[LINEW];
static int seldrag,selwin,selarow,selacol,seltag,selanchor,selmoved;
static int dirty=1,running=1,failed;
static int state;
enum { S_IDLE,S_MENU,S_NEW,S_MOVEWAIT,S_RESIZEBAND,S_MOVEDRAG,S_RESIZEDRAG,S_SELDRAG };
static int menux,menuy,menuw,menuh,menurow,menucount,menuhover,menusel[MENU_MAX];
static char menutext[MENU_MAX][20];
static struct rect opstart,rubber;
static int opwin,opx,opy,opedges,rubberon,rubberstarted;
static char startupapp[128],launchbuf[128];
#define BIND_COUNT 64
struct binding {uchar key,action,explicit;char program[128];};
enum {BA_NONE,BA_TERM,BA_CLOSE,BA_HIDE,BA_NEXT,BA_PREV,BA_MENU,BA_UP,BA_DOWN,BA_LEFT,BA_RIGHT,BA_RUP,BA_RDOWN,BA_RLEFT,BA_RRIGHT,BA_LAUNCH,BA_RELOAD,BA_QUIT};
static struct binding bindings[BIND_COUNT];
static int reloadpending,reloading;
static int starts(const char *s,const char *p){while(*p)if(*s++!=*p++)return 0;return 1;}
static int clamp(int v,int lo,int hi){return v<lo?lo:v>hi?hi:v;}
static int alive(struct window*q){return q->used||q->pid>0;}
static void clearwin(struct window*q){char*p=(char*)q;for(uint i=0;i<sizeof(*q);i++)p[i]=0;}
static void copybytes(char*d,const char*s,int n){for(int i=0;i<n;i++)d[i]=s[i];}
static int rowslot(struct window*q,int row){return q->kind==W_FILE?row:row%HISTORY;}
static char *line(struct window*q,int row){return q->lines+rowslot(q,row)*(q->kind==W_FILE?LINEW:TERMW);}
static int rowlen(struct window*q,int row){return q->length[rowslot(q,row)];}
static int toprow(struct window*q){return q->kind==W_FILE?0:q->firstrow;}
static int bottomrow(struct window*q){return q->kind==W_FILE?q->fnrows-1:q->bottom;}
static int oldest(struct window*q){return toprow(q);}
static void title(char*s,int i){
	const char*p="xsh ";while(*p)*s++=*p++;*s++='1'+i;*s=0;
}
static void buildtag(struct window*q){
	const char*s=q->kind==W_FILE?"New Cut Paste Snarf Undo Redo Put Look Del":q->kind==W_TERM?"New Paste Snarf Look Del":"New Snarf Look Del";
	int n=0;while(*s&&n<63)q->tag[n++]=*s++;q->tag[n]=0;
}

static void fill(int x,int y,int w,int h,int color){
	int right=clamp(x+w,0,W),bottom=clamp(y+h,0,H);
	int left=clamp(x,0,W);if(right<=left)return;
	y=clamp(y,0,H);if(y>=bottom)return;
	for(;y<bottom;y++){
		uchar *dst=pixels+y*W+left;uint n=right-left;
		for(uint i=0;i<n;i++)dst[i]=color;
	}
}
static void outline(int x,int y,int w,int h,int color){
	fill(x,y,w,1,color);fill(x,y+h-1,w,1,color);
	fill(x,y,1,h,color);fill(x+w-1,y,1,h,color);
}
static void glyph(int x,int y,int c,int color){
	if(c<32||c>126)return;
	const uchar*g=_binary_build_font_start+(c-32)*16;
	for(int j=0;j<7;j++){
		uchar bits=g[1+2*j];if(!bits)continue;
		for(int dy=0;dy<scale;dy++){
			int py=y+j*scale+dy;if((uint)py>=(uint)H)continue;
			uchar*d=pixels+py*W;
			for(int i=0;i<5;i++)if(bits&(64>>i)){
				int px=x+i*scale;for(int dx=0;dx<scale;dx++)if((uint)(px+dx)<(uint)W)d[px+dx]=color;
			}
		}
	}
}
static void bitmaprow(int x,int y,const uchar *p,int w,int color,int mag){
	int i=0;while(i<w){
		if(!(p[i/8]&(128>>(i%8)))){i++;continue;}
		int first=i++;while(i<w&&(p[i/8]&(128>>(i%8))))i++;
		fill(x+first*mag,y,(i-first)*mag,mag,color);
	}
}
static void text(int x,int y,const char*s,int color){
	while(*s){int c=(uchar)*s++;
		if(!uifont)glyph(x,y,c,color);
		else if(uifont==3&&c>=32&&c<=126){
			for(int j=0;j<16;j++)bitmaprow(x,y+j*scale,_binary_build_consolefont_start+(c-32)*16+j,8,color,scale);
		}
		else if(c>=32&&c<=126){
			for(int j=0;j<uih;j++){
				const uchar *p=uiimported+((c-32)*uih+j)*2;
				bitmaprow(x,y+j*scale,p,uiw,color,scale);
			}
		}
		x+=U(uiw);
	}
}
static int textw(const char *s){return len(s)*U(uiw);}

static void termglyph(int x,int y,int c,int color){
	if(c<32||c>126)return;
	int mag=termscale?termscale:scale;
	if(termfont==0){
		const uchar *g=_binary_build_font_start+(c-32)*16;
		for(int j=0;j<7;j++){uchar bits=g[1+2*j]<<1;bitmaprow(x,y+4*mag+j*mag,&bits,5,color,mag);}
		return;
	}
	for(int j=0;j<inkh;j++){
		const uchar *p=termfont==1?_binary_build_consolefont_start+(c-32)*16+j:imported+((c-32)*inkh+j)*2;
		bitmaprow(x,y+j*mag,p,inkw,color,mag);
	}
}
static int term_decode(const char *s,int len,int i,unsigned *cp){
	mxutf8 st;mxutf8_init(&st);*cp=0;
	for(int k=i;k<len&&k<i+4;k++){
		int r=mxutf8_feed(&st,(uchar)s[k],cp);
		if(r==MXU_DONE)return mx_cpwidth(*cp);
		if(r==MXU_INVALID||r==MXU_REPROCESS)return 0;
	}
	return 0;
}
static int term_used(const char *s,int len,int i){
	mxutf8 st;mxutf8_init(&st);unsigned cp;
	for(int k=i;k<len&&k<i+4;k++){
		int r=mxutf8_feed(&st,(uchar)s[k],&cp);
		if(r==MXU_DONE||r==MXU_INVALID)return k-i+1;
		if(r==MXU_REPROCESS)return k-i>0?k-i:1;
	}
	return len-i;
}
static int row_cells(const char *s,int n){
	int cells=0,i=0;
	while(i<n){
		if(s[i]=='\t'){cells+=8-cells%8;i++;continue;}
		if((uchar)s[i]<128){cells++;i++;continue;}
		unsigned cp;int w=term_decode(s,n,i,&cp);int used=term_used(s,n,i);
		cells+=w;i+=used>0?used:1;
	}
	return cells;
}
static int term_cells_of(const char *s,int n){return row_cells(s,n);}
static int row_cell_of_byte(const char *s,int n,int pos){
	if(pos<0)pos=0;
	if(pos>n)pos=n;
	int cells=0,i=0;
	while(i<pos){
		if(s[i]=='\t'){cells+=8-cells%8;i++;continue;}
		if((uchar)s[i]<128){cells++;i++;continue;}
		unsigned cp;int w=term_decode(s,n,i,&cp);int used=term_used(s,n,i);
		if(used<1)used=1;
		cells+=w;i+=used;
	}
	return cells;
}
static int row_byte_at_cell(const char *s,int n,int cell){
	if(cell<0)cell=0;
	int cells=0,i=0;
	while(i<n){
		int w=1,used=1;
		if(s[i]=='\t'){w=8-cells%8;used=1;}
		else if((uchar)s[i]<128){w=1;used=1;}
		else{unsigned cp;w=term_decode(s,n,i,&cp);used=term_used(s,n,i);if(used<1)used=1;if(w<1)w=1;}
		if(cell<cells+w)return i;
		cells+=w;i+=used;
	}
	return n;
}
static int row_cellend(const char *b,int n,int cells){
	int i=0,acc=0;
	while(acc<cells&&i<n){
		int w=1,used=1;
		if(b[i]=='\t'){w=8-acc%8;used=1;}
		else if((uchar)b[i]<128){w=1;used=1;}
		else{unsigned cp;w=term_decode(b,n,i,&cp);used=term_used(b,n,i);if(used<1)used=1;if(w<1)w=1;}
		acc+=w;i+=used;
	}
	return i;
}
static void termglyph_cp(int x,int y,unsigned cp,int cells,int color){
	if(!cells)return;
	int mag=termscale?termscale:scale;
	const struct mxuglyph *g=mx_unicode_find(_binary_build_unicodefont_start,cp);
	int gw=g&&g->cells<cells?g->cells:cells;
	if(g){
		for(int j=0;j<16;j++)bitmaprow(x,y+j*mag,g->bits+j*2,gw*8,color,mag);
		return;
	}
	for(int j=0;j<16;j++){
		unsigned char rowb[2];
		if(cells==2){rowb[0]=(j==0||j==15)?0xff:0x80;rowb[1]=(j==0||j==15)?0xff:0x01;}
		else{rowb[0]=(j==0||j==15)?0xff:0x81;rowb[1]=0;}
		bitmaprow(x,y+j*mag,rowb,cells*8,color,mag);
	}
}
static int fontselect(const char *s){
	int n=eq(s,"bunix")?0:eq(s,"console")?1:eq(s,"terminal")||eq(s,"dos")?2:eq(s,"fixedsys")||eq(s,"notepad")?3:-1;
	if(n<0)return -1;
	termfont=n;
	if(n==0){termw=8;termh=16;inkw=5;inkh=7;}
	else {termw=8;termh=18;inkw=8;inkh=16;}
	return 0;
}
static int readexact(int f,void *buf,int n){
	int used=0,r;while(used<n&&(r=read(f,(char*)buf+used,n-used))>0)used+=r;
	return used==n?0:-1;
}
static int loadui(void){
	if(!uifont||uifont==3)return 0;
	const char *path=uifont==1?"/usr/share/fonts/terminal.mxf":"/usr/share/fonts/fixedsys.mxf";
	int f=open(path,RD);if(f<0)return -1;
	uchar h[6],extra;int rc=-1;
	if(readexact(f,h,6)==0&&h[0]=='M'&&h[1]=='X'&&h[2]=='F'&&h[3]=='1'&&h[4]>=1&&h[4]<=9&&h[5]>=1&&h[5]<=16&&
	   readexact(f,uiimported,95*h[5]*2)==0&&read(f,&extra,1)==0){uiw=h[4];uih=h[5];rc=0;}
	close(f);return rc;
}
static int loadfont(void){
	if(termfont<2)return 0;
	const char *path=termfont==2?"/usr/share/fonts/terminal.mxf":"/usr/share/fonts/fixedsys.mxf";
	int f=open(path,RD);if(f<0)return -1;
	uchar h[6],extra;int rc=-1;
	if(readexact(f,h,6)==0&&h[0]=='M'&&h[1]=='X'&&h[2]=='F'&&h[3]=='1'&&h[4]>=1&&h[4]<=16&&h[5]>=1&&h[5]<=24&&
	   readexact(f,imported,95*h[5]*2)==0&&read(f,&extra,1)==0){
		inkw=h[4];inkh=h[5];termw=inkw;termh=inkh+2;rc=0;
	}
	close(f);return rc;
}
static int cols(struct window*q){return clamp((q->w-2*FRAME-U(4))/CW,1,COLS);}
static int termcols(struct window*q){int c=cols(q);if(c>TERMW-1)c=TERMW-1;return c;}
static int rows(struct window*q){return clamp((q->h-TBAR-TAGH-FRAME-U(2))/CH,0,H/CH);}
static int minw(void){return 2*FRAME+U(8)+CW;}
static int minh(void){return TBAR+TAGH+FRAME+CH+U(2);}
static const char *wname(struct window*q,int i,char*buf,int cap){
	(void)cap;
	const char *s=q->name[0]?q->name:buf;
	if(!q->name[0])title(buf,i);
	return s;
}

static int tagtext(struct window*q,int i,char*buf,int cap){
	char tmp[16];const char*nm=wname(q,i,tmp,sizeof(tmp));int n=0;
	while(nm[n]&&n<cap-1){buf[n]=nm[n];n++;}
	if(q->tag[0]&&n<cap-1){
		buf[n++]=' ';
		for(int k=0;q->tag[k]&&n<cap-1;k++)buf[n++]=q->tag[k];
	}
	buf[n]=0;return n;
}
static int chunks(struct window*q,int row){
	char *lr=line(q,row);int n=rowlen(q,row);
	int total=term_cells_of(lr,n);
	if(row==q->row){
		int cc=row_cell_of_byte(lr,n,q->col);
		if(cc+1>total)total=cc+1;
	}
	int c=cols(q);
	return total?(total+c-1)/c:1;
}
static int visualrows(struct window*q){
	int n=0;for(int r=oldest(q);r<=bottomrow(q);r++)n+=chunks(q,r);return n;
}
static int maxscroll(struct window*q){int n=visualrows(q)-rows(q);return n>0?n:0;}
static int viewfirst(struct window*q,int nr,int total){
	int first;
	if(q->kind==W_FILE)first=clamp(q->scroll,0,total>nr?total-nr:0);
	else{first=total-q->scroll-nr;if(first<0)first=0;}
	return first;
}
static void drawchunk(struct window*q,int row,int part,int py,int active,int c){
	int len=rowlen(q,row);char*lr=line(q,row);
	int bx=q->x+FRAME+U(2);
	int start=part*c,end=start+c;
	int total=row_cells(lr,len);
	int cursor_cell=-1;
	if(active&&row==q->row){
		cursor_cell=row_cell_of_byte(lr,len,q->col);
		if(cursor_cell>=total)total=cursor_cell+1;
	}
	int sels=0,sele=0,has=0;
	if(q->hassel&&row>=q->sr&&row<=q->er){
		int sc=row==q->sr?q->sc:0,ec=row==q->er?q->ec:len;
		if(sc<0)sc=0;
		if(sc>len)sc=len;
		if(ec<sc)ec=sc;
		if(ec>len)ec=len;
		int ca=row_cell_of_byte(lr,len,sc),cb=row_cell_of_byte(lr,len,ec);
		if(cb>ca){sels=ca;sele=cb;has=1;}
	}
	if(has){
		int lo=sels>start?sels:start,hi=sele<end?sele:end;
		if(lo<hi)fill(bx+(lo-start)*CW,py,(hi-lo)*CW,CH,BLACK);
	}
	int cell=0,i=0;
	while(i<len){
		unsigned cp=0;int w=1,used=1;
		if(lr[i]=='\t'){w=8-cell%8;used=1;}
		else if((uchar)lr[i]<128){cp=(uchar)lr[i];w=1;used=1;}
		else{w=term_decode(lr,len,i,&cp);used=term_used(lr,len,i);if(used<1)used=1;if(w<1)w=1;}
		if(lr[i]!='\t'&&cell+w>start&&cell<end){
			int color=(has&&cell>=sels&&cell<sele)?WHITE:BLACK;
			if(w==1){if(cell>=start&&cell<end)termglyph(bx+(cell-start)*CW,py,(int)cp,color);}
			else{
				int vs=cell>start?cell:start,ve=cell+w<end?cell+w:end;
				if(vs<ve){
					if(cell>=start&&cell+w<=end)termglyph_cp(bx+(cell-start)*CW,py,cp,w,color);
					else termglyph_cp(bx+(vs-start)*CW,py,cp,ve-vs,color);
				}
			}
		}
		cell+=w;i+=used;
	}
	if(cursor_cell>=start&&cursor_cell<end){
		int color=(has&&cursor_cell>=sels&&cursor_cell<sele)?WHITE:BLACK;
		fill(bx+(cursor_cell-start)*CW,py+TS(termh-2),TS(inkw),TS(1),color);
	}
}

static void frame(int i){
	struct window*q=windows+i;int x=q->x,y=q->y,w=q->w,h=q->h;
	int active=i==focus;
	fill(x,y,w,h,WHITE);
	if(active){
		outline(x,y,w,h,BLACK);
		outline(x+1,y+1,w-2,h-2,BLACK);
		fill(x+2,y+2,w-4,TBAR-2,BLACK);
	}else{
		outline(x,y,w,h,BLACK);
		fill(x+1,y+1,w-2,TBAR-1,WHITE);
		fill(x+1,y+TBAR,w-2,1,BLACK);
	}
	int maxc=(w-2*FRAME-4)/U(uiw);if(maxc<0)maxc=0;
	char label[PATHW];const char *nm=wname(q,i,label,sizeof(label));
	char clipped[PATHW];int n=0;while(nm[n]&&n<maxc&&n<PATHW-1){clipped[n]=nm[n];n++;}clipped[n]=0;
	text(x+FRAME+2,y+2,clipped,active?WHITE:BLACK);
	char full[PATHW+80];int flen=tagtext(q,i,full,sizeof(full));
	int tmax=maxc;if(tmax>flen)tmax=flen;
	int tagx=x+FRAME+2,tagy=y+TBAR+U(2);
	int cmdstart=len(nm)+1;
	if(!q->tag[0]||cmdstart>tmax)cmdstart=tmax;
	if(q->tagsel){
		int ts=clamp(q->tags,0,tmax),te=clamp(q->tage,0,tmax);
		if(te>ts)fill(tagx+ts*U(uiw),y+TBAR+U(1),(te-ts)*U(uiw),U(uih+2),BLACK);
	}
	for(int k=0;k<tmax;k++){
		char ch[2]={full[k],0};
		int cmd=k>=cmdstart;
		int sel=q->tagsel&&k>=q->tags&&k<q->tage;
		int color=sel?WHITE:(cmd?GRAY:BLACK);
		text(tagx+k*U(uiw),tagy,ch,color);
	}
	fill(x+FRAME,y+TBAR+TAGH-1,w-2*FRAME,1,BLACK);
	int c=cols(q),nr=rows(q),total=visualrows(q);
	if(!nr)return;
	q->scroll=clamp(q->scroll,0,total>nr?total-nr:0);
	int first=viewfirst(q,nr,total);
	int end=q->kind==W_FILE?first+nr:total-q->scroll;
	int k=0;
	q->paintrow=q->row;q->paintfirst=first;q->painttotal=total;
	for(int row=oldest(q);row<=bottomrow(q);row++){
		int ch=chunks(q,row);
		if(k+ch<=first){k+=ch;continue;}
		if(k>=end)break;
		for(int part=0;part<ch;part++,k++){
			if(k<first||k>=end)continue;
			int py=y+TBAR+TAGH+U(1)+(k-first)*CH;
			drawchunk(q,row,part,py,active,c);
		}
	}
}

static uint changed,fullwindow;
static int pointerdirty,region,rl,rt,rr,rb;
static struct fbupdate update;
static void damage(int x,int y,int w,int h){
	if(w<=0||h<=0)return;
	if(!region){rl=x;rt=y;rr=x+w;rb=y+h;region=1;}
	else{if(x<rl)rl=x;if(y<rt)rt=y;if(x+w>rr)rr=x+w;if(y+h>rb)rb=y+h;}
	if(update.count==1&&update.rect[0].w==(uint)W&&update.rect[0].h==(uint)H)return;
	if(update.count==FB_DAMAGE_MAX){update.count=1;update.rect[0]=(struct fbrect){0,0,W,H};return;}
	update.rect[update.count++]=(struct fbrect){x,y,w,h};
}

static int paintorder(int *ids){
	int n=0;
	for(int z=0;z<count;z++){int i=order[z];if(alive(&windows[i])&&!windows[i].hidden)ids[n++]=i;}
	return n;
}
static int hitwindow(void){
	int ids[WINDOWS],n=paintorder(ids);
	for(int z=n-1;z>=0;z--){int i=ids[z];struct window*q=windows+i;
		if(mx>=q->x&&mx<q->x+q->w&&my>=q->y&&my<q->y+q->h)return i;}
	return -1;
}
static void raisewin(int i){
	int at=-1;for(int z=0;z<count;z++)if(order[z]==i)at=z;
	if(at<0)return;
	for(int z=at;z+1<count;z++)order[z]=order[z+1];
	order[count-1]=i;
}
static void selectwin(int i){
	if(i<0||i>=WINDOWS||!alive(&windows[i]))return;
	windows[i].hidden=0;
	raisewin(i);
	focus=i;
	dirty=1;
}
static void nextfocus(void){
	focus=-1;
	for(int z=count-1;z>=0;z--){int i=order[z];if(alive(&windows[i])&&!windows[i].hidden){focus=i;break;}}
}

static int cursorstate(void){
	switch(state){
	case S_NEW:return 1;
	case S_MOVEWAIT:case S_MOVEDRAG:return 2;
	case S_RESIZEBAND:case S_RESIZEDRAG:return 3;
	}
	return 0;
}
#define CURSOR_W 16
#define CURSOR_H 16
#define CURSOR_HOT 6
static const char *paw[CURSOR_H]={
	"....##.##.......",
	".##.##.##.##....",
	".##.......##....",
	"................",
	"....####........",
	"...######.......",
	"..########......",
	".##########.....",
	".##########.....",
	"..########......",
	"...######.......",
	"................",
	"................",
	"................",
	"................",
	"................",
};
static const char *cross[CURSOR_H]={
	".......#........",
	".......#........",
	".......#........",
	".......#........",
	".......#........",
	"................",
	"................",
	"#####.....#####.",
	"................",
	"................",
	".......#........",
	".......#........",
	".......#........",
	".......#........",
	".......#........",
	"................",
};
static const char *moveart[3]={".#.","###",".#."};
static const char *resizeart[3]={"..#","..#","###"};
static void cursorpixel(int x,int y,int c){
	if(x<0||y<0||x>=W||y>=H)return;
	pixels[y*W+x]=c;
}
static int artink(const char *const *art,int rows,int w,int i,int j){
	if(j<0||j>=rows||i<0||i>=w)return 0;
	return art[j][i]=='#';
}
static void artdraw(int x,int y,const char *const *art,int rows,int w){
	for(int j=-1;j<=rows;j++)for(int i=-1;i<=w;i++){
		if(artink(art,rows,w,i,j))continue;
		int near=0;
		for(int dj=-1;dj<=1;dj++)for(int di=-1;di<=1;di++)
			if(artink(art,rows,w,i+di,j+dj))near=1;
		if(near)cursorpixel(x+i,y+j,WHITE);
	}
	for(int j=0;j<rows;j++)for(int i=0;i<w;i++)
		if(artink(art,rows,w,i,j))cursorpixel(x+i,y+j,BLACK);
}
static void cursor(void){
	int cx=mx-CURSOR_HOT,cy=my-CURSOR_HOT;
	int st=cursorstate();
	if(st==1){artdraw(cx,cy,cross,CURSOR_H,CURSOR_W);return;}
	artdraw(cx,cy,paw,CURSOR_H,CURSOR_W);
	if(st==2)artdraw(cx+12,cy+12,moveart,3,3);
	else if(st==3)artdraw(cx+12,cy+12,resizeart,3,3);
}
#define UNDER_W (CURSOR_W+2)
#define UNDER_H (CURSOR_H+2)
static uchar under[UNDER_H*UNDER_W];
static int savedcursor,savedx,savedy,savedw,savedh;
static void restorecursor(void){
	if(!savedcursor)return;
	for(int j=0;j<savedh;j++)for(int i=0;i<savedw;i++)pixels[(savedy+j)*W+savedx+i]=under[j*savedw+i];
	damage(savedx,savedy,savedw,savedh);savedcursor=0;
}
static void savecursor(void){
	savedx=clamp(mx-CURSOR_HOT-1,0,W);
	savedy=clamp(my-CURSOR_HOT-1,0,H);
	savedw=clamp(UNDER_W,0,W-savedx);
	savedh=clamp(UNDER_H,0,H-savedy);
	for(int j=0;j<savedh;j++)for(int i=0;i<savedw;i++)under[j*savedw+i]=pixels[(savedy+j)*W+savedx+i];
	savedcursor=1;
	cursor();
	damage(savedx,savedy,savedw,savedh);
}

static void menubuild(void){
	menucount=0;
	const char *ops[]={"New","Resize","Move","Delete","Hide"};
	for(int i=0;i<5;i++){const char *s=ops[i];int n=0;while(*s&&n<19)menutext[menucount][n++]=*s++;menutext[menucount][n]=0;menusel[menucount]=-1;menucount++;}
	for(int z=0;z<count&&menucount<MENU_MAX;z++){
		int i=order[z];if(!windows[i].hidden||!alive(&windows[i]))continue;
		char label[PATHW],tmp[16];const char *nm=wname(&windows[i],i,tmp,sizeof(tmp));
		int n=0;while(nm[n]&&n<19&&n<PATHW-1){label[n]=nm[n];n++;}label[n]=0;
		for(int k=0;k<n;k++)menutext[menucount][k]=label[k];menutext[menucount][n]=0;
		menusel[menucount]=i;menucount++;
	}
	int maxw=0;
	for(int i=0;i<menucount;i++)if(textw(menutext[i])>maxw)maxw=textw(menutext[i]);
	menurow=U(uih+4);
	menuw=maxw+U(10);
	menuh=menucount*menurow+U(2);
}
static void openmenu(void){
	menubuild();
	menux=clamp(mx,0,W-menuw);
	menuy=clamp(my,0,H-menuh);
	menuhover=-1;
	state=S_MENU;dirty=1;
}
static void closemenu(void){state=S_IDLE;menuhover=-1;dirty=1;}
static void overlay(void){
	if(state==S_MENU){
		fill(menux,menuy,menuw,menuh,WHITE);
		outline(menux,menuy,menuw,menuh,BLACK);
		for(int i=0;i<menucount;i++){
			int y=menuy+U(1)+i*menurow;
			if(i==menuhover){fill(menux+1,y,menuw-2,menurow,BLACK);}
			text(menux+U(5),y+U(2),menutext[i],i==menuhover?WHITE:BLACK);
		}
	}
	if(rubberon){
		int x=rubber.x,y=rubber.y,w=rubber.w,h=rubber.h;
		if(w<1)w=1;if(h<1)h=1;
		outline(x,y,w,h,BLACK);
	}
}
static void drawnormal(int fb){
	if(dirty){
		savedcursor=0;
		fill(0,0,W,H,WHITE);
		int ids[WINDOWS],n=paintorder(ids);
		for(int z=0;z<n;z++)frame(ids[z]);
		overlay();
		if(notice){int y=H-U(uih)-U(4);fill(0,y,W,U(uih)+U(4),WHITE);outline(0,y,W,U(uih)+U(4),BLACK);text(U(4),y+U(2),notice,BLACK);}
		savecursor();
		update.count=1;update.rect[0]=(struct fbrect){0,0,W,H};
	}else{
		restorecursor();
		if(region){
			int cl=clamp(rl,0,W),ct=clamp(rt,0,H),cr=clamp(rr,0,W),cb=clamp(rb,0,H);
			fill(cl,ct,cr-cl,cb-ct,WHITE);
			int ids[WINDOWS],n=paintorder(ids);
			for(int z=0;z<n;z++){int i=ids[z];struct window*q=windows+i;
				if(q->x<cr&&q->x+q->w>cl&&q->y<cb&&q->y+q->h>ct)frame(i);
			}
			overlay();
			damage(cl,ct,cr-cl,cb-ct);
		}
		for(int z=0;z<count;z++){
			int i=order[z];struct window*q=windows+i;
			if(!alive(q)||q->hidden)continue;
			if(!(changed&(1u<<i))&&!(fullwindow&(1u<<i)))continue;
			frame(i);
			damage(q->x,q->y,q->w,q->h);
			for(int z2=z+1;z2<count;z2++){
				int j=order[z2];struct window*r=windows+j;
				if(!alive(r)||r->hidden)continue;
				if(r->x<q->x+q->w&&r->x+r->w>q->x&&r->y<q->y+q->h&&r->y+r->h>q->y){
					frame(j);
					damage(r->x,r->y,r->w,r->h);
				}
			}
		}
		savecursor();
	}
	if(update.count&&write(fb,&update,sizeof(update))!=sizeof(update)){running=0;failed=1;notice="wm: frame write failed";}
	dirty=0;changed=0;fullwindow=0;pointerdirty=0;region=0;
}
static void draw(int fb){
	update.count=0;update.pixels=(uint)pixels;
	drawnormal(fb);
}

static int allocframe(void){
	if(pixels)return 0;
	void *p=sbrk(FRAME_BYTES);if(p==(void*)-1)return -1;pixels=p;frameheap=1;return 0;
}
static int releaseframe(void){
	if(!(pixels&&frameheap))return 0;
	if(sbrk(-FRAME_BYTES)==(void*)-1)return -1;
	pixels=0;frameheap=0;return 1;
}
static int restoreframe(int released){
	if(!released)return 0;
	for(int tries=0;tries<200;tries++){
		if(allocframe()==0)return 0;
		S(SLEEP,1,0,0);
	}
	running=0;failed=1;notice="wm: frame allocation failed";return -1;
}
static void freefilebuf(char *p){
	if(!p||nfilefree>=WINDOWS)return;
	filefree[nfilefree++]=p;
}
static char *allocfilebuf(void){
	if(nfilefree>0)return filefree[--nfilefree];
	int had=frameheap&&pixels;
	if(had){if(sbrk(-FRAME_BYTES)==(void*)-1)return 0;pixels=0;frameheap=0;}
	char *p=sbrk(MAXROWS*LINEW);
	if(had&&allocframe()<0){
		if(p!=(void*)-1)sbrk(-MAXROWS*LINEW);
		restoreframe(1);
		return 0;
	}
	return p==(void*)-1?0:p;
}
static int failterm(const char*s){notice=s;dirty=1;return -1;}
static struct rect fitrect(struct rect r){
	if(r.w<minw())r.w=minw();
	if(r.h<minh())r.h=minh();
	if(r.w>W)r.w=W;
	if(r.h>H)r.h=H;
	if(r.x<0)r.x=0;
	if(r.y<0)r.y=0;
	if(r.x+r.w>W)r.x=W-r.w;
	if(r.y+r.h>H)r.y=H-r.h;
	return r;
}
static int freeslot(void){
	if(count>=WINDOWS)return -1;
	for(int i=0;i<WINDOWS;i++)if(!alive(&windows[i]))return i;
	return -1;
}
static int newterm(struct rect r){
	int i=freeslot();
	if(i<0)return failterm("xsh: window limit");
	int released=releaseframe();
	if(released<0)return failterm("xsh: frame release failed");
	int a[2],b[2],p=-1;
	if(S(PIPE,a,0,0)<0)goto done;
	if(S(PIPE,b,0,0)<0){close(a[0]);close(a[1]);goto done;}
	p=fork();
	if(!p){
		if(dup(a[0],0)<0||dup(b[1],1)<0||dup(b[1],2)<0)exit(126);
		for(int j=3;j<32;j++)close(j);
		if(S(JOBCTL,JOB_REGISTER,0,0)<0)exit(126);
		if(launchbuf[0]){char*args[]={launchbuf,0};exec(launchbuf,args,env);}
		else {char*args[]={"sh","-i",0};exec("/bin/sh",args,env);}
		put(2,"xsh: exec failed\n");exit(127);
	}
	close(a[0]);close(b[1]);
	if(p<0){close(a[1]);close(b[0]);goto done;}
	r=fitrect(r);
	struct window*q=windows+i;clearwin(q);
	q->used=1;q->kind=W_TERM;q->pid=p;q->input=a[1];q->output=b[0];
	q->x=r.x;q->y=r.y;q->w=r.w;q->h=r.h;q->lines=history+i*HISTORY*TERMW;
	title(q->name,i);
	int dn=0;while(wmwd[dn]&&dn<PATHW-1){q->dir[dn]=wmwd[dn];dn++;}q->dir[dn]=0;
	buildtag(q);
	order[count++]=i;
	selectwin(i);
	done:
	if(restoreframe(released)<0)return -1;
	if(p<0)return failterm("xsh: pipe or fork failed");
	notice=0;return 0;
}
static void cascaderectw(struct rect*r,int num,int den){
	static int cascade;
	int w=W*num/den,h=H*3/5;
	if(w<minw())w=minw();if(h<minh())h=minh();
	int span=U(16);
	int maxx=W-w,maxy=H-h;
	int k=cascade++;
	r->x=maxx>0?(k*span)%(maxx+1):0;
	r->y=maxy>0?(k*span)%(maxy+1):0;
	r->w=w;r->h=h;
	*r=fitrect(*r);
}
static void cascaderect(struct rect*r){cascaderectw(r,3,5);}
static void cascadefile(struct rect*r){cascaderectw(r,4,5);}
static int newapp(const char *path){
	if(!path||path[0]!='/'||len(path)>=sizeof(launchbuf))return failterm("wm: invalid application path");
	for(int i=0;(launchbuf[i]=path[i]);i++);
	struct rect r;cascaderect(&r);
	int rc=newterm(r);launchbuf[0]=0;return rc;
}
static void retire(int i,int terminate);
static void flush(struct window*q);
static void setnotice(const char*s){if(notice!=s){notice=s;dirty=1;}}
static void clearnotice(void){if(notice){notice=0;dirty=1;}}
static int path_join(char*out,int cap,const char*base,const char*name){
	if(!name||!*name||cap<2)return -1;
	int n=0;
	if(name[0]=='/'){
		while(name[n]){
			if(n>=cap-1)return -1;
			out[n]=name[n];n++;
		}
	}else{
		if(base&&base[0]){
			int b=0;
			while(base[b]){
				if(b>=cap-2)return -1;
				out[b]=base[b];b++;
			}
			if(b>0&&out[b-1]!='/'){
				if(b>=cap-1)return -1;
				out[b++]='/';
			}
			n=b;
		}else out[n++]='/';
		int k=0;
		while(name[k]){
			if(n>=cap-1)return -1;
			out[n++]=name[k++];
		}
	}
	out[n]=0;return 0;
}
static int dirname_of(const char*s,char*out,int cap){
	int n=len(s),at=-1;for(int i=0;i<n;i++)if(s[i]=='/')at=i;
	if(at<0){if(cap<2)return -1;out[0]='.';out[1]=0;return 0;}
	if(at==0){if(cap<2)return -1;out[0]='/';out[1]=0;return 0;}
	if(at>=cap)return -1;
	for(int i=0;i<at;i++)out[i]=s[i];out[at]=0;return 0;
}
static void copystr(char*d,int cap,const char*s){int n=0;while(s&&s[n]&&n<cap-1){d[n]=s[n];n++;}d[n]=0;}
static int wordchar(uchar c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='.'||c=='/'||c=='-'||c==':'||c=='+'||c=='~';}
static int prev_char_index(const char*s,int n,int pos){
	if(pos<=0)return 0;if(pos>n)pos=n;
	pos--;
	while(pos>0&&((uchar)s[pos]&0xc0)==0x80)pos--;
	return pos;
}
static int next_char_index(const char*s,int n,int pos){
	if(pos>=n)return n;if(pos<0)pos=0;
	pos++;
	while(pos<n&&((uchar)s[pos]&0xc0)==0x80)pos++;
	return pos;
}
static void clampcursor(struct window*q){
	if(q->kind!=W_FILE)return;
	if(q->fnrows<1)q->fnrows=1;
	q->row=clamp(q->row,0,q->fnrows-1);
	q->col=clamp(q->col,0,rowlen(q,q->row));
}
static int cursor_visual(struct window*q){
	int v=0;for(int r=0;r<q->row;r++)v+=chunks(q,r);
	int cell=row_cell_of_byte(line(q,q->row),rowlen(q,q->row),q->col);
	return v+cell/cols(q);
}
static void ensurecursor(struct window*q){
	if(q->kind!=W_FILE)return;
	clampcursor(q);
	int nr=rows(q);if(nr<=0)return;
	int total=visualrows(q);int max=total>nr?total-nr:0;
	q->scroll=clamp(q->scroll,0,max);
	int vis=cursor_visual(q);
	if(vis<q->scroll)q->scroll=vis;
	else if(vis>=q->scroll+nr)q->scroll=vis-nr+1;
	q->scroll=clamp(q->scroll,0,max);
}
static void revealrow(struct window*q,int row,int col){
	int nr=rows(q);if(nr<=0)return;
	if(row<oldest(q))row=oldest(q);if(row>bottomrow(q))row=bottomrow(q);
	int total=visualrows(q),vis=0;
	for(int r=oldest(q);r<row;r++)vis+=chunks(q,r);
	int len=rowlen(q,row);if(col<0)col=0;if(col>len)col=len;
	vis+=row_cell_of_byte(line(q,row),len,col)/cols(q);
	if(q->kind==W_FILE){
		int max=total>nr?total-nr:0;q->scroll=clamp(q->scroll,0,max);
		if(vis<q->scroll)q->scroll=vis;
		else if(vis>=q->scroll+nr)q->scroll=vis-nr+1;
		q->scroll=clamp(q->scroll,0,max);
	}else{
		int first=total-q->scroll-nr;if(first<0)first=0;
		if(vis<first)q->scroll+=first-vis;
		else if(vis>=first+nr)q->scroll-=vis-(first+nr)+1;
		q->scroll=clamp(q->scroll,0,total>nr?total-nr:0);
	}
}
static int hitpos(struct window*q,int px,int py,int*orow,int*ocol){
	int nr=rows(q);if(nr<=0){*orow=oldest(q);*ocol=0;return 0;}
	int total=visualrows(q),c=cols(q);
	int yoff=py-(q->y+TBAR+TAGH+U(1));
	int vis=yoff>=0?yoff/CH:0;
	int first=viewfirst(q,nr,total);
	int target=first+vis;
	if(target<0)target=0;
	if(target>=total){
		int row=bottomrow(q);if(row<oldest(q))row=oldest(q);
		*orow=row;*ocol=rowlen(q,row);return 0;
	}
	int k=0;
	for(int row=oldest(q);row<=bottomrow(q);row++){
		int ch=chunks(q,row);
		if(target<k+ch){
			int part=target-k;
			int xoff=px-(q->x+FRAME+U(2));
			int cell=xoff>=0?xoff/CW:0;if(cell<0)cell=0;
			int cellpos=part*c+cell;
			int len=rowlen(q,row);
			int totalcells=row_cells(line(q,row),len);
			if(cellpos>totalcells)cellpos=totalcells;
			*orow=row;
			*ocol=row_byte_at_cell(line(q,row),len,cellpos);
			return 1;
		}
		k+=ch;
	}
	int row=bottomrow(q);if(row<oldest(q))row=oldest(q);
	*orow=row;*ocol=rowlen(q,row);return 0;
}
static int tagword_at(struct window*q,int i,int px,char*buf,int cap,int*ws,int*we){
	char full[PATHW+80];int flen=tagtext(q,i,full,sizeof(full));
	*ws=*we=0;
	int ci=(px-(q->x+FRAME+2))/U(uiw);
	if(ci<0||ci>=flen||full[ci]==' '||full[ci]=='\t')return 0;
	int s=ci,e=ci+1;
	while(s>0&&full[s-1]!=' '&&full[s-1]!='\t')s--;
	while(e<flen&&full[e]!=' '&&full[e]!='\t')e++;
	*ws=s;*we=e;
	int n=e-s;if(n>cap-1)n=cap-1;
	for(int k=0;k<n;k++)buf[k]=full[s+k];buf[n]=0;return n;
}
static int word_at(struct window*q,int row,int col,char*buf,int cap){
	if(row<oldest(q)||row>bottomrow(q))return 0;
	char*lr=line(q,row);int len=rowlen(q,row);
	if(col<0||col>=len||!wordchar((uchar)lr[col])){buf[0]=0;return 0;}
	int s=col,e=col+1;
	while(s>0&&wordchar((uchar)lr[s-1]))s--;
	while(e<len&&wordchar((uchar)lr[e]))e++;
	int n=e-s;if(n>cap-1)n=cap-1;
	for(int k=0;k<n;k++)buf[k]=lr[s+k];buf[n]=0;return n;
}
static int body_extract(struct window*q,char*buf,int cap){
	int n=0;
	if(!q->hassel){buf[0]=0;return 0;}
	for(int r=q->sr;r<=q->er;r++){
		if(r<oldest(q)||r>bottomrow(q))continue;
		int len=rowlen(q,r);
		int sc=r==q->sr?q->sc:0,ec=r==q->er?q->ec:len;
		if(sc<0)sc=0;if(sc>len)sc=len;if(ec<sc)ec=sc;if(ec>len)ec=len;
		if(r>q->sr&&n<cap-1)buf[n++]='\n';
		for(int k=sc;k<ec&&n<cap-1;k++)buf[n++]=line(q,r)[k];
	}
	buf[n]=0;return n;
}
static int body_selection_len(struct window*q){
	if(!q->hassel)return 0;
	int n=0;
	for(int r=q->sr;r<=q->er;r++){
		if(r<oldest(q)||r>bottomrow(q))continue;
		int len=rowlen(q,r);
		int sc=r==q->sr?q->sc:0,ec=r==q->er?q->ec:len;
		if(sc<0)sc=0;if(sc>len)sc=len;if(ec<sc)ec=sc;if(ec>len)ec=len;
		if(r>q->sr)n++;
		n+=ec-sc;
	}
	return n;
}
static int tag_extract(struct window*q,int i,char*buf,int cap){
	if(!q->tagsel){buf[0]=0;return 0;}
	char full[PATHW+80];int flen=tagtext(q,i,full,sizeof(full));
	int s=clamp(q->tags,0,flen),e=clamp(q->tage,0,flen);
	int n=0;for(int k=s;k<e&&n<cap-1;k++)buf[n++]=full[k];
	buf[n]=0;return n;
}
static int sel_extract(struct window*q,int i,char*buf,int cap){
	if(q->hassel)return body_extract(q,buf,cap);
	return tag_extract(q,i,buf,cap);
}
static int insert_ok(struct window*q,int row,int col,const char*data,int len){
	if(row<0||row>=q->fnrows||col<0||col>rowlen(q,row))return 0;
	int nl=0;for(int i=0;i<len;i++)if(data[i]=='\n')nl++;
	if(q->fnrows+nl>MAXROWS)return 0;
	int suffix=rowlen(q,row)-col,seg=0,idx=0;
	while(idx<len&&data[idx]!='\n'){seg++;idx++;}
	if(nl==0)return col+seg+suffix<LINEW;
	if(col+seg>=LINEW)return 0;
	while(idx<len){
		idx++;seg=0;while(idx<len&&data[idx]!='\n'){seg++;idx++;}
		int need=idx<len?seg:seg+suffix;
		if(need>=LINEW)return 0;
	}
	return 1;
}
static int apply_insert(struct window*q,int row,int col,const char*data,int len){
	if(!insert_ok(q,row,col,data,len))return 0;
	int pos=0;
	while(pos<len){
		int seg=pos;while(seg<len&&data[seg]!='\n')seg++;
		int chunk=seg-pos;
		if(chunk>0){
			int cur=rowlen(q,row);char*lr=line(q,row);
			for(int i=cur-1;i>=col;i--)lr[i+chunk]=lr[i];
			copybytes(lr+col,data+pos,chunk);
			q->length[row]=cur+chunk;col+=chunk;
		}
		pos=seg;
		if(pos<len&&data[pos]=='\n'){
			int cur=rowlen(q,row);char*lr=line(q,row);
			for(int r=q->fnrows;r>row+1;r--){copybytes(line(q,r),line(q,r-1),rowlen(q,r-1));q->length[r]=q->length[r-1];}
			int suffix=cur-col;
			copybytes(line(q,row+1),lr+col,suffix);
			q->length[row+1]=suffix;
			q->length[row]=col;
			q->fnrows++;row++;col=0;pos++;
		}
	}
	return 1;
}
static int delete_ok(struct window*q,int row,int col,int len){
	if(row<0||row>=q->fnrows||col<0||col>rowlen(q,row))return 0;
	ushort lens[MAXROWS];int nrows=q->fnrows;
	for(int i=0;i<nrows;i++)lens[i]=rowlen(q,i);
	int r=row,c=col,l=len;
	while(l>0){
		if(r>=nrows)break;
		if(c>lens[r])c=lens[r];
		if(c<lens[r]){
			int n=lens[r]-c;if(n>l)l=n;
			lens[r]-=n;l-=n;
		}else if(r+1<nrows){
			if((int)lens[r]+lens[r+1]>=LINEW)return 0;
			lens[r]+=lens[r+1];
			for(int i=r+1;i+1<nrows;i++)lens[i]=lens[i+1];
			nrows--;l--;
		}else break;
	}
	return 1;
}
static int apply_delete(struct window*q,int row,int col,int len){
	if(!delete_ok(q,row,col,len))return 0;
	while(len>0){
		int cur=rowlen(q,row);
		if(col<cur){
			int n=cur-col;if(n>len)n=len;
			char*lr=line(q,row);
			for(int i=col;i<cur-n;i++)lr[i]=lr[i+n];
			q->length[row]=cur-n;len-=n;
		}else if(row+1<q->fnrows){
			int n2=rowlen(q,row+1);char*lr=line(q,row);char*nr=line(q,row+1);
			copybytes(lr+cur,nr,n2);q->length[row]=cur+n2;
			for(int r=row+1;r+1<q->fnrows;r++){copybytes(line(q,r),line(q,r+1),rowlen(q,r+1));q->length[r]=q->length[r+1];}
			q->fnrows--;len--;
		}else break;
	}
	return 1;
}
static int extract_range(struct window*q,int row,int col,int len,char*buf,int cap){
	int n=0,r=row,c=col,left=len;
	while(left>0&&r<q->fnrows){
		int rl=rowlen(q,r);
		if(c<rl){
			int take=rl-c;if(take>left)take=left;
			for(int i=0;i<take&&n<cap-1;i++)buf[n++]=line(q,r)[c+i];
			left-=take;c+=take;
		}else if(r+1<q->fnrows){
			if(n<cap-1)buf[n++]='\n';
			left--;r++;c=0;
		}else break;
	}
	buf[n]=0;return n;
}
static void hist_clear(struct window*q){q->undon=q->redon=q->undoff=0;}
static void record_op(struct window*q,int kind,int row,int col,int len,const char*data){
	q->redon=0;
	if(len<0||len>UNDO_BYTES||q->undon>=UNDO_DEPTH||q->undoff+len>UNDO_BYTES){hist_clear(q);return;}
	copybytes(q->undodata+q->undoff,data,len);
	q->undo[q->undon++]=(struct uop){kind,row,col,len,q->undoff};
	q->undoff+=len;
}
static void setpos(struct window*q,int row,int col){
	if(q->kind!=W_FILE)return;
	clampcursor(q);
	q->row=clamp(row,0,q->fnrows-1);
	q->col=clamp(col,0,rowlen(q,q->row));
	q->hassel=0;q->tagsel=0;
	ensurecursor(q);
}
static int edit_insert(struct window*q,int row,int col,const char*data,int len){
	if(len<=0)return 0;
	if(!apply_insert(q,row,col,data,len))return 0;
	record_op(q,U_INS,row,col,len,data);
	q->modified=1;
	return 1;
}
static int edit_delete(struct window*q,int row,int col,int len,const char*data){
	if(len<=0)return 0;
	if(!apply_delete(q,row,col,len))return 0;
	record_op(q,U_DEL,row,col,len,data);
	q->modified=1;
	return 1;
}
static void do_undo(struct window*q){
	if(q->kind!=W_FILE||!q->undon)return;
	struct uop op=q->undo[q->undon-1];
	const char*data=q->undodata+op.off;
	int ok=op.kind==U_INS?apply_delete(q,op.row,op.col,op.len):apply_insert(q,op.row,op.col,data,op.len);
	if(!ok){setnotice("wm: cannot undo");return;}
	q->undon--;
	if(q->redon<UNDO_DEPTH)q->redo[q->redon++]=op;
	q->modified=1;
	setpos(q,op.row,op.col);
}
static void do_redo(struct window*q){
	if(q->kind!=W_FILE||!q->redon)return;
	struct uop op=q->redo[q->redon-1];
	const char*data=q->undodata+op.off;
	int ok=op.kind==U_INS?apply_insert(q,op.row,op.col,data,op.len):apply_delete(q,op.row,op.col,op.len);
	if(!ok){setnotice("wm: cannot redo");return;}
	q->redon--;
	if(q->undon<UNDO_DEPTH)q->undo[q->undon++]=op;
	q->modified=1;
	setpos(q,op.row,op.col);
}
static int load_file_rows(struct window*q,const char*path){
	struct stat st;if(stat(path,&st)<0||st.type!=REG)return -1;
	int f=open(path,RD);if(f<0)return -1;
	q->fnrows=1;q->length[0]=0;
	int row=0,col=0;
	char b[512];int n;
	while((n=read(f,b,sizeof(b)))>0){
		for(int k=0;k<n;k++){
			uchar c=b[k];
			if(c=='\r')continue;
			if(c=='\n'){
				if(row+1>=MAXROWS){close(f);return -1;}
				row++;col=0;q->length[row]=0;
			}else{
				if(col>=LINEW-1){close(f);return -1;}
				line(q,row)[col++]=c;q->length[row]=col;
			}
		}
	}
	close(f);
	if(n<0)return -1;
	q->fnrows=row+1;
	return 0;
}
static int newfile(const char*path,const char*base,int line){
	char full[PATHW];
	if(path_join(full,sizeof(full),base,path)<0)return failterm("wm: invalid path");
	for(int i=0;i<WINDOWS;i++)if(windows[i].kind==W_FILE&&alive(&windows[i])&&eq(windows[i].name,full)){
		selectwin(i);
		if(line>0){struct window*q=windows+i;q->row=clamp(line-1,0,q->fnrows-1);q->col=0;q->hassel=q->tagsel=0;ensurecursor(q);changed|=1u<<i;}
		clearnotice();return i;
	}
	struct stat st;if(stat(full,&st)<0||st.type!=REG)return failterm("wm: not a regular file");
	int i=freeslot();if(i<0)return failterm("wm: window limit");
	struct window*q=windows+i;clearwin(q);
	q->lines=allocfilebuf();if(!q->lines)return failterm("wm: insufficient memory for file");
	q->used=1;q->kind=W_FILE;q->pid=0;q->input=q->output=-1;
	struct rect r;cascadefile(&r);q->x=r.x;q->y=r.y;q->w=r.w;q->h=r.h;
	copystr(q->name,sizeof(q->name),full);
	dirname_of(full,q->dir,sizeof(q->dir));
	buildtag(q);
	if(load_file_rows(q,full)<0){freefilebuf(q->lines);q->lines=0;q->used=0;return failterm("wm: cannot read file");}
	if(line>0){q->row=clamp(line-1,0,q->fnrows-1);q->col=0;ensurecursor(q);}
	order[count++]=i;selectwin(i);clearnotice();return i;
}
static int newempty(void){
	int i=freeslot();if(i<0)return failterm("wm: window limit");
	char full[PATHW];
	for(int k=0;k<100;k++){
		full[0]=0;
		char cand[16];int n=0;
		cand[n++]='n';cand[n++]='e';cand[n++]='w';
		if(k>0){int v=k;char rev[8];int rn=0;while(v){rev[rn++]=(char)('0'+v%10);v/=10;}while(rn)cand[n++]=rev[--rn];}
		cand[n]=0;
		if(path_join(full,sizeof(full),wmwd,cand)<0){full[0]=0;continue;}
		struct stat st={0};if(stat(full,&st)==0&&st.type!=0){full[0]=0;continue;}
		int used=0;for(int j=0;j<WINDOWS;j++)if(windows[j].kind==W_FILE&&alive(&windows[j])&&eq(windows[j].name,full))used=1;
		if(!used)break;
		full[0]=0;
	}
	if(!full[0])return failterm("wm: no free name");
	struct window*q=windows+i;clearwin(q);
	q->lines=allocfilebuf();if(!q->lines)return failterm("wm: insufficient memory for file");
	q->used=1;q->kind=W_FILE;q->pid=0;q->input=q->output=-1;
	struct rect r;cascadefile(&r);q->x=r.x;q->y=r.y;q->w=r.w;q->h=r.h;
	copystr(q->name,sizeof(q->name),full);
	dirname_of(full,q->dir,sizeof(q->dir));
	buildtag(q);q->fnrows=1;q->length[0]=0;
	order[count++]=i;selectwin(i);clearnotice();return i;
}
static int putfile(int i){
	struct window*q=windows+i;if(q->kind!=W_FILE)return 0;
	char path[PATHW];
	if(q->name[0]=='/')copystr(path,sizeof(path),q->name);
	else if(path_join(path,sizeof(path),q->dir,q->name)<0)return failterm("wm: invalid path");
	struct stat st;int exists=stat(path,&st)==0;
	if(exists&&(st.type!=REG||!(st.mode&0200)))return failterm("wm: cannot write file");
	char tmp[PATHW+16];int n=len(path),slash=-1,p=0;
	for(int k=0;k<n;k++)if(path[k]=='/')slash=k;
	if(slash>=0){if(slash+13>=(int)sizeof(tmp))return failterm("wm: path too long");for(int k=0;k<=slash;k++)tmp[p++]=path[k];}
	const char*pre=".wm-";for(int k=0;pre[k];k++)tmp[p++]=pre[k];
	uint pid=S(GETPID,0,0,0);
	for(int k=7;k>=0;k--)tmp[p++]="0123456789abcdef"[(pid>>(4*k))&15];
	tmp[p]=0;
	int f=open(tmp,WR|CREATE|EXCL);if(f<0)return failterm("wm: cannot create temp file");
	int rc=0;
	for(int r=0;r<q->fnrows;r++){
		int l=rowlen(q,r);
		if(l>0&&send(f,line(q,r),l)<0){rc=-1;break;}
		if(r+1<q->fnrows&&send(f,"\n",1)<0){rc=-1;break;}
	}
	if(close(f)<0)rc=-1;
	if(!rc&&S(CHMOD,tmp,exists?st.mode&0777:0644,0)==0&&S(RENAME,tmp,path,0)==0){q->modified=0;clearnotice();return 1;}
	S(UNLINK,tmp,0,0);return failterm("wm: write failed");
}
static int openword(struct window*q,int row,int col){
	char word[PATHW];if(word_at(q,row,col,word,sizeof(word))<=0)return 0;
	int n=len(word),line=0,colon=-1;
	for(int k=0;k<n;k++)if(word[k]==':')colon=k;
	if(colon>0&&colon<n-1){
		int ok=1,val=0;
		for(int k=colon+1;k<n;k++){if(word[k]<'0'||word[k]>'9'){ok=0;break;}if(val<100000)val=val*10+word[k]-'0';}
		if(ok){word[colon]=0;line=val;}
	}
	char path[PATHW];if(path_join(path,sizeof(path),q->dir,word)<0)return 0;
	struct stat st;if(stat(path,&st)<0||st.type!=REG)return 0;
	return newfile(path,0,line)>=0;
}
static int newout(const char*name,const char*dir,int fd,int pid){
	int i=freeslot();if(i<0)return failterm("wm: window limit");
	struct window*q=windows+i;clearwin(q);
	q->used=1;q->kind=W_OUT;q->pid=pid;q->input=-1;q->output=fd;
	q->lines=history+i*HISTORY*TERMW;
	struct rect r;cascadefile(&r);q->x=r.x;q->y=r.y;q->w=r.w;q->h=r.h;
	copystr(q->name,sizeof(q->name),name);copystr(q->dir,sizeof(q->dir),dir);
	buildtag(q);
	order[count++]=i;selectwin(i);clearnotice();return i;
}
static void runcommand(struct window*q,const char*s,int len){
	int a=0,b=len;
	while(a<b&&(s[a]==' '||s[a]=='\t'||s[a]=='\n'||s[a]=='\r'))a++;
	while(b>a&&(s[b-1]==' '||s[b-1]=='\t'||s[b-1]=='\n'||s[b-1]=='\r'))b--;
	if(b<=a)return;
	if(b-a>=CMD_MAX){setnotice("wm: command too long");return;}
	if(freeslot()<0){setnotice("wm: window limit");return;}
	for(int k=0;k<b-a;k++)cmdbuf[k]=s[a+k];
	cmdbuf[b-a]=0;
	int released=releaseframe();
	if(released<0){setnotice("wm: frame release failed");return;}
	int p[2];if(S(PIPE,p,0,0)<0){
		if(restoreframe(released)==0)setnotice("wm: pipe failed");
		return;
	}
	int pid=fork();
	if(pid==0){
		close(p[0]);
		if(q->dir[0])S(CHDIR,q->dir,0,0);
		int null=open("/dev/null",RD);
		if(null>=0){dup(null,0);if(null>0)close(null);}
		dup(p[1],1);dup(p[1],2);close(p[1]);
		for(int j=3;j<32;j++)close(j);
		char*args[]={"sh","-c",cmdbuf,0};
		exec("/bin/sh",args,env);
		put(2,"wm: exec failed\n");exit(127);
	}
	close(p[1]);
	if(pid<0){
		close(p[0]);
		if(restoreframe(released)==0)setnotice("wm: fork failed");
		return;
	}
	if(newout(cmdbuf,q->dir,p[0],pid)<0){
		close(p[0]);S(JOBCTL,JOB_CLOSE,pid,0);
		int rc=0;wait(pid,&rc);
	}
	restoreframe(released);
}
static void shell_cd(struct window*q,const char*text,int len){
	int a=0,b=len;
	while(a<b&&(text[a]==' '||text[a]=='\t'))a++;
	while(b>a&&(text[b-1]==' '||text[b-1]=='\t'||text[b-1]=='\n'||text[b-1]=='\r'))b--;
	if(b-a<2||text[a]!='c'||text[a+1]!='d')return;
	if(b-a>2&&text[a+2]!=' '&&text[a+2]!='\t')return;
	char arg[PATHW];int n=0,k=a+2;
	while(k<b&&(text[k]==' '||text[k]=='\t'))k++;
	if(k>=b){
		const char*home="/home";
		while(*home&&n<PATHW-1)arg[n++]=*home++;
	}else{
		while(k<b&&n<PATHW-1)arg[n++]=text[k++];
		for(int j=0;j<n;j++)if(arg[j]==' '||arg[j]=='\t'||arg[j]==';'||arg[j]=='|'||arg[j]=='&'||arg[j]=='>'||arg[j]=='<')return;
	}
	arg[n]=0;if(!n)return;
	char dir[PATHW];if(path_join(dir,sizeof(dir),q->dir,arg)<0)return;
	struct stat st;if(stat(dir,&st)<0||st.type!=DIR)return;
	copystr(q->dir,sizeof(q->dir),dir);
}
static void shell_send_raw(struct window*q,const char*data,int len){
	for(int k=0;k<len;k++){
		int next=(q->ktail+1)%KEYQ;
		if(next==q->khead){
			flush(q);next=(q->ktail+1)%KEYQ;
			if(next==q->khead){setnotice("xsh: input queue full");return;}
		}
		q->keys[q->ktail]=(char)data[k];q->ktail=next;
	}
}
static void shell_send_cmd(struct window*q,const char*data,int len){
	shell_cd(q,data,len);
	shell_send_raw(q,data,len);
	shell_send_raw(q,"\n",1);
}
static int delete_selection_edit(struct window*q);
static void snarf_selection(struct window*q,int i){
	int n=sel_extract(q,i,snarf,sizeof(snarf));
	if(n>0)snarf_len=n;
}
static void cut_selection(struct window*q,int i){
	if(q->kind==W_FILE&&q->hassel){
		int n=body_selection_len(q);
		if(n<=0)return;
		int stored=body_extract(q,selbuf,sizeof(selbuf));
		int row=q->sr,col=q->sc;
		if(!apply_delete(q,row,col,n)){setnotice("wm: line too long");return;}
		record_op(q,U_DEL,row,col,n,selbuf);
		q->modified=1;setpos(q,row,col);
		if(stored>0){copybytes(snarf,selbuf,stored);snarf_len=stored;}
		clearnotice();return;
	}
	int n=sel_extract(q,i,selbuf,sizeof(selbuf));
	if(n<=0)return;
	copybytes(snarf,selbuf,n);snarf_len=n;
	q->hassel=0;q->tagsel=0;
	clearnotice();
}
static void paste_clipboard(struct window*q,int i){
	if(snarf_len<=0)return;
	if(q->kind==W_FILE){
		if(q->hassel&&!delete_selection_edit(q))return;
		int r=q->row,c=q->col;
		if(!edit_insert(q,r,c,snarf,snarf_len)){setnotice("wm: cannot paste");return;}
		for(int k=0;k<snarf_len;k++){if(snarf[k]=='\n'){r++;c=0;}else c++;}
		setpos(q,r,c);
		clearnotice();
	}else if(q->kind==W_TERM){
		shell_send_raw(q,snarf,snarf_len);
	}else (void)i;
}
static int cmdeq(const char*s,int len,const char*cmd){
	int n=0;while(cmd[n])n++;
	if(len!=n)return 0;
	for(int k=0;k<len;k++)if(s[k]!=cmd[k])return 0;
	return 1;
}
static int do_look(struct window*q,const char*term,int tlen){
	if(tlen<=0||tlen>=LINEW)return 0;
	for(int k=0;k<tlen;k++)searchbuf[k]=term[k];
	searchbuf[tlen]=0;
	int maxr=bottomrow(q);if(maxr<oldest(q))return 0;
	int startr=q->row,startc=q->col,wraprow,wrapcol;
	if(startr<oldest(q))startr=oldest(q);if(startr>maxr)startr=maxr;
	int slen=rowlen(q,startr);if(startc<0)startc=0;if(startc>slen)startc=slen;
	wraprow=startr;wrapcol=startc;
	if(q->hassel){
		startr=q->er;startc=q->ec;wraprow=q->sr;wrapcol=q->sc;
		if(startr<oldest(q))startr=oldest(q);if(startr>maxr)startr=maxr;
		slen=rowlen(q,startr);if(startc<0)startc=0;if(startc>slen)startc=slen;
		if(wraprow<oldest(q))wraprow=oldest(q);if(wraprow>maxr)wraprow=maxr;
		int wl=rowlen(q,wraprow);if(wrapcol<0)wrapcol=0;if(wrapcol>wl)wrapcol=wl;
	}
	int found=0,fr=0,fc=0;
	for(int pass=0;pass<2&&!found;pass++){
		int r0=pass==0?startr:oldest(q);
		int r1=pass==0?maxr:wraprow;
		int c0=pass==0?startc:0;
		int c1=pass==0?rowlen(q,maxr):wrapcol;
		if(r1<r0&&pass==0)continue;
		for(int r=r0;r<=r1&&!found;r++){
			int len=rowlen(q,r);char*lr=line(q,r);
			int from=r==r0?c0:0;
			int to=r==r1?c1:len;
			if(from<0)from=0;if(from>len)from=len;
			if(to>len)to=len;
			for(int p=from;p+tlen<=to;p++){
				int ok=1;
				for(int k=0;k<tlen;k++)if(lr[p+k]!=term[k]){ok=0;break;}
				if(ok){found=1;fr=r;fc=p;break;}
			}
		}
	}
	if(!found){setnotice("wm: not found");return 0;}
	q->hassel=1;q->sr=fr;q->sc=fc;q->er=fr;q->ec=fc+tlen;q->tagsel=0;
	if(q->kind==W_FILE){q->row=fr;q->col=fc;ensurecursor(q);}
	else revealrow(q,fr,fc);
	clearnotice();dirty=1;return 1;
}
static void look_context(struct window*q,int i){
	char text[LINEW];int n=0;
	if(q->hassel)n=body_extract(q,text,sizeof(text));
	if(n<=0&&q->tagsel){n=tag_extract(q,i,text,sizeof(text));if(cmdeq(text,n,"Look"))n=0;}
	if(n<=0&&q->kind==W_FILE){int wc=q->col;if(wc>=rowlen(q,q->row)&&wc>0)wc--;n=word_at(q,q->row,wc,text,sizeof(text));}
	if(n<=0&&searchbuf[0]){int k=0;while(searchbuf[k]&&k<LINEW-1){text[k]=searchbuf[k];k++;}text[k]=0;n=k;}
	if(n<=0&&snarf_len>0){n=snarf_len;if(n>LINEW-1)n=LINEW-1;for(int k=0;k<n;k++)text[k]=snarf[k];}
	if(n<=0){setnotice("wm: no search text");return;}
	for(int k=0;k<n;k++)if(text[k]=='\n'){n=k;break;}
	if(n>0)do_look(q,text,n);
}
static int runbuiltin(struct window*q,int i,const char*s,int len){
	if(cmdeq(s,len,"New")){newempty();return 1;}
	if(cmdeq(s,len,"Cut")){cut_selection(q,i);return 1;}
	if(cmdeq(s,len,"Paste")){paste_clipboard(q,i);return 1;}
	if(cmdeq(s,len,"Snarf")){snarf_selection(q,i);clearnotice();return 1;}
	if(cmdeq(s,len,"Undo")){if(q->kind==W_FILE)do_undo(q);return 1;}
	if(cmdeq(s,len,"Redo")){if(q->kind==W_FILE)do_redo(q);return 1;}
	if(cmdeq(s,len,"Put")){if(q->kind==W_FILE)putfile(i);return 1;}
	if(cmdeq(s,len,"Look")){look_context(q,i);return 1;}
	if(cmdeq(s,len,"Del")){retire(i,1);return 1;}
	return 0;
}
static void execute_text(struct window*q,int i,const char*s,int len){
	int a=0,b=len;
	while(a<b&&(s[a]==' '||s[a]=='\t'||s[a]=='\n'||s[a]=='\r'))a++;
	while(b>a&&(s[b-1]==' '||s[b-1]=='\t'||s[b-1]=='\n'||s[b-1]=='\r'))b--;
	if(b<=a)return;
	if(runbuiltin(q,i,s+a,b-a))return;
	if(q->kind==W_TERM)shell_send_cmd(q,s+a,b-a);
	else runcommand(q,s+a,b-a);
}
static int tag_hit(struct window*q,int i,int px){
	char full[PATHW+80];int flen=tagtext(q,i,full,sizeof(full));
	int ci=(px-(q->x+FRAME+2))/U(uiw);
	if(ci<0)ci=0;
	if(ci>flen)ci=flen;
	return ci;
}
static void execute_at(int i,int px,int py){
	struct window*q=windows+i;
	char text[CMD_MAX];int n=0;
	int y=py-q->y;
	if(y>=TBAR&&y<TBAR+TAGH){
		if(q->tagsel){
			int ci=tag_hit(q,i,px);
			if(ci>=q->tags&&ci<q->tage)n=tag_extract(q,i,text,sizeof(text));
		}
		if(n<=0){
			char w[PATHW];int ws,we;n=tagword_at(q,i,px,w,sizeof(w),&ws,&we);
			char tmp[16];const char*nm=wname(q,i,tmp,sizeof(tmp));
			if(n>0&&ws<len(nm))n=0;
			if(n>0)for(int k=0;k<n;k++)text[k]=w[k];
		}
	}else if(y>=TBAR+TAGH){
		if(q->hassel)n=body_extract(q,text,sizeof(text));
		else{
			int row,col;hitpos(q,px,py,&row,&col);
			n=word_at(q,row,col,text,sizeof(text));
		}
	}
	if(n>0)execute_text(q,i,text,n);
}
static int tag_command_at(struct window*q,int i,int px,char*buf,int cap){
	int ws,we;int n=tagword_at(q,i,px,buf,cap,&ws,&we);
	if(n<=0)return 0;
	char tmp[16];const char*nm=wname(q,i,tmp,sizeof(tmp));
	if(ws<len(nm)+1){buf[0]=0;return 0;}
	return n;
}
static int right_look(int i,int px,int py){
	struct window*q=windows+i;
	char text[CMD_MAX];int n=0;
	int y=py-q->y;
	if(y>=TBAR&&y<TBAR+TAGH){
		if(q->tagsel){
			int ci=tag_hit(q,i,px);
			if(ci>=q->tags&&ci<q->tage)n=tag_extract(q,i,text,sizeof(text));
		}
		if(n<=0){
			char w[PATHW];int ws,we;n=tagword_at(q,i,px,w,sizeof(w),&ws,&we);
			if(n>0){
				struct stat st;char path[PATHW];
				if(path_join(path,sizeof(path),q->dir,w)==0&&stat(path,&st)==0&&st.type==REG)return newfile(path,0,0)>=0;
				for(int k=0;k<n;k++)text[k]=w[k];
			}
		}
	}else if(y>=TBAR+TAGH){
		if(q->hassel)n=body_extract(q,text,sizeof(text));
		else{
			int row,col;int hit=hitpos(q,px,py,&row,&col);
			if(!hit)return 0;
			if(openword(q,row,col))return 1;
			n=word_at(q,row,col,text,sizeof(text));
		}
	}
	if(n<=0)return 0;
	for(int k=0;k<n;k++)if(text[k]=='\n'){n=k;break;}
	if(n<=0)return 0;
	do_look(q,text,n);return 1;
}
static int delete_selection_edit(struct window*q){
	if(!q->hassel||q->kind!=W_FILE)return 0;
	int n=body_selection_len(q);
	if(n<=0)return 0;
	int row=q->sr,col=q->sc;
	body_extract(q,selbuf,sizeof(selbuf));
	if(!apply_delete(q,row,col,n)){setnotice("wm: line too long");return 0;}
	record_op(q,U_DEL,row,col,n,selbuf);
	q->modified=1;setpos(q,row,col);
	return 1;
}
static void filekey(int i,uchar k){
	struct window*q=windows+i;
	if(q->kind!=W_FILE)return;
	if(k==KEY_PGUP||k==KEY_PGDN){
		int page=rows(q)-1;if(page<1)page=1;
		int total=visualrows(q),nr=rows(q),max=total>nr?total-nr:0;
		int next=clamp(q->scroll+(k==KEY_PGUP?-page:page),0,max);
		if(next!=q->scroll){q->scroll=next;changed|=1u<<i;}
		return;
	}
	if(k==KEY_LEFT||k==2){
		if(q->hassel){q->hassel=0;}
		q->tagsel=0;
		if(q->col>0){int p=prev_char_index(line(q,q->row),rowlen(q,q->row),q->col);q->col=p;}
		else if(q->row>0){q->row--;q->col=rowlen(q,q->row);}
		ensurecursor(q);changed|=1u<<i;return;
	}
	if(k==KEY_RIGHT||k==6){
		if(q->hassel){q->hassel=0;}
		q->tagsel=0;
		int len=rowlen(q,q->row);
		if(q->col<len){int p=next_char_index(line(q,q->row),len,q->col);q->col=p;}
		else if(q->row+1<q->fnrows){q->row++;q->col=0;}
		ensurecursor(q);changed|=1u<<i;return;
	}
	if(k==KEY_UP||k==16){
		if(q->hassel){q->hassel=0;}
		q->tagsel=0;
		if(q->row>0){
			int cell=row_cell_of_byte(line(q,q->row),rowlen(q,q->row),q->col);
			q->row--;
			int len=rowlen(q,q->row);
			q->col=row_byte_at_cell(line(q,q->row),len,cell);
		}
		ensurecursor(q);changed|=1u<<i;return;
	}
	if(k==KEY_DOWN||k==14){
		if(q->hassel){q->hassel=0;}
		q->tagsel=0;
		if(q->row+1<q->fnrows){
			int cell=row_cell_of_byte(line(q,q->row),rowlen(q,q->row),q->col);
			q->row++;
			int len=rowlen(q,q->row);
			q->col=row_byte_at_cell(line(q,q->row),len,cell);
		}
		ensurecursor(q);changed|=1u<<i;return;
	}
	if(k==KEY_HOME||k==1){
		q->hassel=0;q->tagsel=0;q->col=0;ensurecursor(q);changed|=1u<<i;return;
	}
	if(k==KEY_END||k==5){
		q->hassel=0;q->tagsel=0;q->col=rowlen(q,q->row);ensurecursor(q);changed|=1u<<i;return;
	}
	if(k==3){snarf_selection(q,i);changed|=1u<<i;return;}
	if(k==24){cut_selection(q,i);changed|=1u<<i;return;}
	if(k==22){paste_clipboard(q,i);changed|=1u<<i;return;}
	if(k==19){putfile(i);changed|=1u<<i;return;}
	if(k==26){do_undo(q);changed|=1u<<i;return;}
	if(k==25){do_redo(q);changed|=1u<<i;return;}
	if(k==8||k==127||k==KEY_DEL){
		q->tagsel=0;
		if(q->hassel){if(!delete_selection_edit(q))setnotice("wm: line too long");changed|=1u<<i;return;}
		if(k==KEY_DEL){
			int len=rowlen(q,q->row);
			if(q->col<len){
				int p=next_char_index(line(q,q->row),len,q->col);
				int n=p-q->col;char data[8];
				extract_range(q,q->row,q->col,n,data,sizeof(data));
				if(edit_delete(q,q->row,q->col,n,data)){q->col=clamp(q->col,0,rowlen(q,q->row));ensurecursor(q);}
				else setnotice("wm: cannot delete");
			}else if(q->row+1<q->fnrows){
				if(edit_delete(q,q->row,q->col,1,"\n"))ensurecursor(q);
				else setnotice("wm: cannot delete");
			}
		}else{
			if(q->col>0){
				int len=rowlen(q,q->row);
				int p=prev_char_index(line(q,q->row),len,q->col);
				int n=q->col-p;char data[8];
				extract_range(q,q->row,p,n,data,sizeof(data));
				if(edit_delete(q,q->row,p,n,data)){q->col=p;ensurecursor(q);}
				else setnotice("wm: cannot delete");
			}else if(q->row>0){
				int prow=q->row-1;int plen=rowlen(q,prow);
				if(edit_delete(q,prow,plen,1,"\n")){q->row=prow;q->col=plen;ensurecursor(q);}
				else setnotice("wm: cannot delete");
			}
		}
		changed|=1u<<i;return;
	}
	if(k==11){
		q->tagsel=0;
		if(q->hassel){if(!delete_selection_edit(q))setnotice("wm: line too long");changed|=1u<<i;return;}
		int len=rowlen(q,q->row);
		if(q->col<len){
			int n=len-q->col;extract_range(q,q->row,q->col,n,selbuf,sizeof(selbuf));
			if(edit_delete(q,q->row,q->col,n,selbuf))ensurecursor(q);else setnotice("wm: cannot delete");
		}else if(q->row+1<q->fnrows){
			if(edit_delete(q,q->row,q->col,1,"\n"))ensurecursor(q);else setnotice("wm: cannot delete");
		}
		changed|=1u<<i;return;
	}
	if(k==21){
		q->tagsel=0;
		if(q->hassel){if(!delete_selection_edit(q))setnotice("wm: line too long");changed|=1u<<i;return;}
		if(q->col>0){
			int n=q->col;extract_range(q,q->row,0,n,selbuf,sizeof(selbuf));
			if(edit_delete(q,q->row,0,n,selbuf)){q->col=0;ensurecursor(q);}else setnotice("wm: cannot delete");
		}
		changed|=1u<<i;return;
	}
	if(k==23){
		q->tagsel=0;
		if(q->hassel){if(!delete_selection_edit(q))setnotice("wm: line too long");changed|=1u<<i;return;}
		int start=q->col;char*lr=line(q,q->row);
		while(start>0&&(lr[start-1]==' '||lr[start-1]=='\t'))start--;
		while(start>0&&lr[start-1]!=' '&&lr[start-1]!='\t')start--;
		if(start<q->col){
			int n=q->col-start;extract_range(q,q->row,start,n,selbuf,sizeof(selbuf));
			if(edit_delete(q,q->row,start,n,selbuf)){q->col=start;ensurecursor(q);}else setnotice("wm: cannot delete");
		}
		changed|=1u<<i;return;
	}
	if(k=='\n'||k=='\r'){
		if(q->hassel&&!delete_selection_edit(q)){changed|=1u<<i;return;}
		if(edit_insert(q,q->row,q->col,"\n",1))setpos(q,q->row+1,0);
		else setnotice("wm: buffer full");
		changed|=1u<<i;return;
	}
	if(k=='\t'){
		if(q->hassel&&!delete_selection_edit(q)){changed|=1u<<i;return;}
		if(edit_insert(q,q->row,q->col,"\t",1))setpos(q,q->row,q->col+1);
		else setnotice("wm: line too long");
		changed|=1u<<i;return;
	}
	if(k>=32&&k<127){
		if(q->hassel&&!delete_selection_edit(q)){changed|=1u<<i;return;}
		char ch=(char)k;
		if(edit_insert(q,q->row,q->col,&ch,1))setpos(q,q->row,q->col+1);
		else setnotice("wm: line too long");
		changed|=1u<<i;return;
	}
}
static void start_tagsel(int i,int px){
	struct window*q=windows+i;
	char full[PATHW+80];int flen=tagtext(q,i,full,sizeof(full));
	int ci=(px-(q->x+FRAME+2))/U(uiw);
	if(ci<0)ci=0;if(ci>flen)ci=flen;
	int ws=ci,we=ci;
	if(ci<flen&&full[ci]!=' '&&full[ci]!='\t'){
		ws=ci;we=ci+1;
		while(ws>0&&full[ws-1]!=' '&&full[ws-1]!='\t')ws--;
		while(we<flen&&full[we]!=' '&&full[we]!='\t')we++;
	}
	q->tagsel=1;q->tags=ws;q->tage=we;
	seltag=1;selwin=i;selanchor=ci;selmoved=0;seldrag=1;state=S_SELDRAG;
	changed|=1u<<i;
}
static void start_bodysel(int i,int px,int py){
	struct window*q=windows+i;
	q->tagsel=0;q->hassel=0;
	int row,col;hitpos(q,px,py,&row,&col);
	selwin=i;seltag=0;selarow=row;selacol=col;selanchor=0;selmoved=0;seldrag=1;state=S_SELDRAG;
	if(q->kind==W_FILE){q->row=row;q->col=col;ensurecursor(q);}
	changed|=1u<<i;
}
static void update_sel(void){
	if(selwin<0||selwin>=WINDOWS||!alive(&windows[selwin])){state=S_IDLE;seldrag=0;selwin=-1;return;}
	struct window*q=windows+selwin;
	if(seltag){
		char full[PATHW+80];int flen=tagtext(q,selwin,full,sizeof(full));
		int ci=(mx-(q->x+FRAME+2))/U(uiw);
		if(ci<0)ci=0;if(ci>flen)ci=flen;
		if(ci!=selanchor)selmoved=1;
		if(selmoved){
			q->hassel=0;
			int a=selanchor,b=ci;
			if(b<a){q->tags=b;q->tage=a+1;}
			else{q->tags=a;q->tage=b;}
			if(q->tags>flen)q->tags=flen;if(q->tage>flen)q->tage=flen;
			if(q->tage<q->tags)q->tage=q->tags;
			if(q->tags==q->tage&&q->tags<flen)q->tage=q->tags+1;
		}
	}else{
		int row,col;hitpos(q,mx,my,&row,&col);
		if(row!=selarow||col!=selacol)selmoved=1;
		if(!selmoved)q->hassel=0;
		else{
			if(row<selarow||(row==selarow&&col<selacol)){q->sr=row;q->sc=col;q->er=selarow;q->ec=selacol;}
			else{q->sr=selarow;q->sc=selacol;q->er=row;q->ec=col;}
			q->hassel=!(q->sr==q->er&&q->sc==q->ec);
		}
	}
	changed|=1u<<selwin;
}
static void finish_sel(int cancel){
	if(selwin>=0&&selwin<WINDOWS){
		struct window*q=windows+selwin;
		if(cancel){q->hassel=0;q->tagsel=0;}
		else if(!seltag&&!selmoved)q->hassel=0;
		else if(seltag&&q->tags==q->tage)q->tagsel=0;
		changed|=1u<<selwin;
	}
	state=S_IDLE;seldrag=0;selwin=-1;seltag=0;
}
static void newline(struct window*q){
	if(q->bottom>=0x40000000){int shift=q->bottom-(HISTORY+q->bottom%HISTORY);q->row-=shift;q->bottom-=shift;q->firstrow-=shift;}
	if(q->row==q->bottom){
		q->bottom++;
		if(q->bottom-q->firstrow>=HISTORY)q->firstrow=q->bottom-HISTORY+1;
		q->length[q->bottom%HISTORY]=0;
	}
	q->row++;q->col=0;
	if(q->scroll)q->scroll=clamp(q->scroll+1,0,maxscroll(q));
}
static int csiarg(struct window*q,int i,int dflt){int v=i<q->csin?q->csiparam[i]:-1;return v>0?v:dflt;}
static int termrow(struct window*q,int r){
	r+=q->firstrow;
	if(r<q->firstrow)r=q->firstrow;
	if(r>q->bottom)r=q->bottom;
	return r;
}
static int termcol(struct window*q,int cells){
	char *lr=line(q,q->row);int len=q->length[q->row%HISTORY];
	if(cells<0)cells=0;
	int max=termcols(q);
	if(cells>max)cells=max;
	int at=row_cellend(lr,len,cells);
	if(at==len){
		while(len<cells)lr[len++]=' ';
		q->length[q->row%HISTORY]=len;
		at=cells;
	}
	return at;
}
static void termcsi(struct window*q,uchar f){
	if(q->csiprivate)return;
	switch(f){
	case 'H':case 'f':{
		int r=csiarg(q,0,1)-1,c=csiarg(q,1,1)-1;
		q->row=termrow(q,r);q->col=termcol(q,c);break;
	}
	case 'J':{
		int mode=q->csin>0&&q->csiparam[0]>=0?q->csiparam[0]:0;
		if(mode==2){for(int i=0;i<HISTORY;i++)q->length[i]=0;q->row=q->col=q->firstrow=q->bottom=0;q->scroll=0;}
		else if(mode==0)q->length[q->row%HISTORY]=q->col;
		else if(mode==1){
			char *lr=line(q,q->row);int len=q->length[q->row%HISTORY];
			for(int i=q->col;i<len;i++)lr[i-q->col]=lr[i];
			q->length[q->row%HISTORY]=len-q->col;q->col=0;
			for(int r=q->firstrow;r<q->row;r++)q->length[r%HISTORY]=0;
		}
		break;
	}
	case 'K':{
		int mode=q->csin>0&&q->csiparam[0]>=0?q->csiparam[0]:0;
		char *lr=line(q,q->row);int len=q->length[q->row%HISTORY];
		if(mode==0)q->length[q->row%HISTORY]=q->col;
		else if(mode==2){q->length[q->row%HISTORY]=0;q->col=0;}
		else if(mode==1){
			for(int i=q->col;i<len;i++)lr[i-q->col]=lr[i];
			q->length[q->row%HISTORY]=len-q->col;q->col=0;
		}
		break;
	}
	case 'A':q->row=termrow(q,q->row-q->firstrow-csiarg(q,0,1));break;
	case 'B':q->row=termrow(q,q->row-q->firstrow+csiarg(q,0,1));break;
	case 'C':q->col=termcol(q,term_cells_of(line(q,q->row),q->col)+csiarg(q,0,1));break;
	case 'D':{int cc=term_cells_of(line(q,q->row),q->col)-csiarg(q,0,1);q->col=termcol(q,cc<0?0:cc);break;}
	case 'G':q->col=termcol(q,csiarg(q,0,1)-1);break;
	case 'd':q->row=termrow(q,csiarg(q,0,1)-1);break;
	default:break;
	}
}
static void output(struct window*q,uchar c){
	if(q->escstate==1){
		if(c=='['){q->escstate=2;q->csin=q->csihave=q->csival=q->csiprivate=0;return;}
		q->escstate=0;return;
	}
	if(q->escstate==2){
		if(c>='0'&&c<='9'){q->csival=q->csival*10+(c-'0');if(q->csival>999)q->csival=999;q->csihave=1;return;}
		if(c==';'){if(q->csin<2)q->csiparam[q->csin++]=q->csihave?q->csival:-1;q->csival=0;q->csihave=0;return;}
		if(c=='?'||c=='<'||c=='>'||c=='='){q->csiprivate=1;return;}
		if(c>=0x20&&c<=0x2f)return;
		if(c>=0x40&&c<=0x7e){
			if(q->csin<2&&(q->csihave||q->csin>0))q->csiparam[q->csin++]=q->csihave?q->csival:-1;
			termcsi(q,c);q->escstate=0;return;
		}
		q->escstate=0;return;
	}
	if(c==27){q->escstate=1;return;}
	if(c=='\n'){newline(q);return;}if(c=='\r'){q->col=0;return;}
	if(c==8){
		if(q->col){
			char *lr=line(q,q->row);
			int ccell=term_cells_of(lr,q->col);
			if(ccell>0)q->col=row_cellend(lr,q->length[q->row%HISTORY],ccell-1);
			else q->col--;
		}else if(q->row>oldest(q)){q->row--;q->col=q->length[q->row%HISTORY];}
		return;}
	if(c=='\t'){int n=8-term_cells_of(line(q,q->row),q->col)%8;while(n--)output(q,' ');return;}
	if(c==12){q->escstate=0;for(int i=0;i<HISTORY;i++)q->length[i]=0;q->row=q->col=q->firstrow=q->bottom=0;q->scroll=0;return;}
	if(c<32)return;if(q->col>=termcols(q))newline(q);line(q,q->row)[q->col++]=c;
	if(q->col>q->length[q->row%HISTORY])q->length[q->row%HISTORY]=q->col;
}
static void enqueue(struct window*q,uchar c){
	int next=(q->ktail+1)%KEYQ;if(next==q->khead){notice="xsh: input queue full";dirty=1;return;}q->keys[q->ktail]=c;q->ktail=next;
}
static void flush(struct window*q){
	while(q->khead!=q->ktail&&S(READY,q->input,WR,0)>0){
		int n=q->ktail>q->khead?q->ktail-q->khead:KEYQ-q->khead;
		int sent=write(q->input,q->keys+q->khead,n);
		if(sent<=0){q->khead=q->ktail;break;}q->khead=(q->khead+sent)%KEYQ;
	}
}
static void retire(int i,int terminate){
	if(i<0||i>=WINDOWS)return;
	struct window*q=windows+i;
	if(!alive(q))return;
	int at=-1;for(int z=0;z<count;z++)if(order[z]==i)at=z;
	if(at<0)return;
	if(q->pid>0){int rc=0;if(terminate)S(JOBCTL,JOB_CLOSE,q->pid,0);if(wait(q->pid,&rc)>0&&(rc==126||rc==127))notice="xsh: shell startup failed";q->pid=0;}
	if(q->input>=0)close(q->input);
	if(q->output>=0)close(q->output);
	if(q->kind==W_FILE&&q->lines){freefilebuf(q->lines);q->lines=0;}
	q->input=q->output=-1;q->khead=q->ktail=0;q->used=0;q->hidden=0;
	for(;at+1<count;at++)order[at]=order[at+1];count--;
	if(focus==i)nextfocus();
	if(state==S_SELDRAG&&selwin==i){state=S_IDLE;seldrag=0;selwin=-1;seltag=0;}
	dirty=1;
}
static void hidewin(int i){
	if(i<0||i>=WINDOWS||!alive(&windows[i]))return;
	windows[i].hidden=1;
	if(focus==i)nextfocus();
	dirty=1;
}
static void restorewin(int i){
	if(i<0||i>=WINDOWS||!alive(&windows[i]))return;
	windows[i].hidden=0;
	selectwin(i);
}
static void cycle(int delta){
	int n=0,ids[WINDOWS];
	for(int z=0;z<count;z++){int i=order[z];if(alive(&windows[i])&&!windows[i].hidden)ids[n++]=i;}
	if(!n)return;
	int at=0;for(int j=0;j<n;j++)if(ids[j]==focus)at=j;
	int next=(at+delta+n)%n;
	selectwin(ids[next]);
}
static void moverect(int i,int dx,int dy){
	struct window*q=windows+i;
	int x=clamp(q->x+dx,0,W-q->w),y=clamp(q->y+dy,0,H-q->h);
	if(x==q->x&&y==q->y)return;
	region=1;damage(q->x,q->y,q->w,q->h);
	q->x=x;q->y=y;
	damage(q->x,q->y,q->w,q->h);
}
static void resizewin(int i,int dx,int dy,int edges){
	struct window*q=windows+i;
	int x=q->x,y=q->y,w=q->w,h=q->h;
	if(edges&1){x+=dx;w-=dx;}
	if(edges&2){w+=dx;}
	if(edges&4){y+=dy;h-=dy;}
	if(edges&8){h+=dy;}
	if(w<minw()){if(edges&1)x=q->x+q->w-minw();w=minw();}
	if(h<minh()){if(edges&4)y=q->y+q->h-minh();h=minh();}
	if(x<0){w+=x;x=0;}
	if(y<0){h+=y;y=0;}
	if(x+w>W)w=W-x;
	if(y+h>H)h=H-y;
	if(w<minw()||h<minh())return;
	if(x==q->x&&y==q->y&&w==q->w&&h==q->h)return;
	region=1;damage(q->x,q->y,q->w,q->h);
	q->x=x;q->y=y;q->w=w;q->h=h;
	damage(q->x,q->y,q->w,q->h);
}
static int applyop(void){
	int valid=rubber.w>=minw()&&rubber.h>=minh();
	state=S_IDLE;rubberon=0;dirty=1;
	return valid;
}
static void cancelop(void){
	if(state==S_MOVEDRAG||state==S_RESIZEDRAG){
		struct window*q=windows+opwin;
		region=1;damage(q->x,q->y,q->w,q->h);
		q->x=opstart.x;q->y=opstart.y;q->w=opstart.w;q->h=opstart.h;
		damage(q->x,q->y,q->w,q->h);
	}
	rubberon=0;state=S_IDLE;dirty=1;
}
static int menuaction(int item){
	if(item<5){
		switch(item){
		case 0:state=S_NEW;rubberstarted=0;rubberon=0;return 0;
		case 1:if(focus<0)return 0;opwin=focus;opstart=(struct rect){windows[focus].x,windows[focus].y,windows[focus].w,windows[focus].h};rubber=opstart;rubberon=1;state=S_RESIZEBAND;return 0;
		case 2:if(focus<0)return 0;opwin=focus;opstart=(struct rect){windows[focus].x,windows[focus].y,windows[focus].w,windows[focus].h};state=S_MOVEWAIT;return 0;
		case 3:if(focus>=0)retire(focus,1);return 0;
		case 4:if(focus>=0)hidewin(focus);return 0;
		}
		return 0;
	}
	restorewin(menusel[item]);
	return 0;
}

static void rubberfrom(int x0,int y0){
	rubber=(struct rect){x0<mx?x0:mx,y0<my?y0:my,(x0<mx?mx-x0:x0-mx)+1,(y0<my?my-y0:y0-my)+1};
}
static void mouse(struct mouse_event e){
	int ox=mx,oy=my;
	mx=clamp(mx+e.dx,0,W-1);my=clamp(my+e.dy,0,H-1);
	int now=e.buttons&7,pressed=now&~buttons,released=buttons&~now;
	if(e.wheel&&state==S_IDLE){
		int i=hitwindow();
		if(i>=0&&alive(&windows[i])){
			struct window*q=windows+i;
			int next=clamp(q->scroll+e.wheel*3,0,maxscroll(q));
			if(next!=q->scroll){q->scroll=next;changed|=1u<<i;fullwindow|=1u<<i;}
		}
	}
	switch(state){
	case S_IDLE:
		if(pressed&1){
			int i=hitwindow();
			if(i>=0){
				selectwin(i);
				struct window*q=windows+i;
				int x=mx-q->x,y=my-q->y,edges=0;
				if(x<EDGE)edges|=1;if(x>=q->w-EDGE)edges|=2;
				if(y<EDGE)edges|=4;if(y>=q->h-EDGE)edges|=8;
				if(y<TBAR&&!(edges&12)){opwin=i;opstart=(struct rect){q->x,q->y,q->w,q->h};state=S_MOVEDRAG;opx=mx;opy=my;}
				else if(edges){opwin=i;opstart=(struct rect){q->x,q->y,q->w,q->h};opedges=edges;state=S_RESIZEDRAG;opx=mx;opy=my;}
				else if(y<TBAR+TAGH)start_tagsel(i,mx);
				else start_bodysel(i,mx,my);
			}
		}
		if(pressed&4){
			int i=hitwindow();
			if(i>=0){
				selectwin(i);
				struct window*q=windows+i;
				if(my-q->y>=TBAR)execute_at(i,mx,my);
			}
		}
		if(pressed&2){
			int i=hitwindow();
			if(i>=0){
				selectwin(i);
				struct window*q=windows+i;
				if(my-q->y<TBAR)openmenu();
				else if(!right_look(i,mx,my))openmenu();
			}else openmenu();
		}
		break;
	case S_MENU:
		if(now&2){
			int inside=mx>=menux&&mx<menux+menuw&&my>=menuy&&my<menuy+menuh;
			int hover=inside?(my-menuy-U(1))/menurow:-1;
			if(hover>=menucount)hover=-1;
			if(hover!=menuhover){menuhover=hover;dirty=1;}
		}
		if(released&2){
			int item=menuhover;
			closemenu();
			if(item>=0)menuaction(item);
		}else if(pressed&5)closemenu();
		break;
	case S_NEW:
		if(pressed&1){opx=mx;opy=my;rubberstarted=1;rubberon=1;rubber=(struct rect){mx,my,1,1};dirty=1;}
		else if(pressed&6){cancelop();break;}
		if(rubberstarted&&(now&1)&&(mx!=ox||my!=oy)){rubberfrom(opx,opy);dirty=1;}
		if(rubberstarted&&(released&1)){
			if(applyop())newterm(rubber);
		}
		break;
	case S_MOVEWAIT:
		if(pressed&1){opx=mx;opy=my;state=S_MOVEDRAG;}
		else if(pressed&6)cancelop();
		break;
	case S_RESIZEBAND:
		if(pressed&1){opx=mx;opy=my;rubberstarted=1;dirty=1;}
		else if(pressed&6){cancelop();break;}
		if(rubberstarted&&(now&1)&&(mx!=ox||my!=oy)){rubberfrom(opx,opy);dirty=1;}
		if(rubberstarted&&(released&1)){
			struct window*q=windows+opwin;
			int x=clamp(rubber.x,0,W-1),y=clamp(rubber.y,0,H-1);
			int w=rubber.w,h=rubber.h;
			if(x+w>W)w=W-x;
			if(y+h>H)h=H-y;
			if(w>=minw()&&h>=minh()){
				q->x=x;q->y=y;q->w=w;q->h=h;
			}
			state=S_IDLE;rubberon=0;dirty=1;
		}
		break;
	case S_MOVEDRAG:{
		int dx=mx-opx,dy=my-opy;
		if(dx||dy){moverect(opwin,dx,dy);opx=mx;opy=my;}
		if(pressed&6){cancelop();break;}
		if(!(now&1))state=S_IDLE;
		break;}
	case S_RESIZEDRAG:{
		int dx=mx-opx,dy=my-opy;
		if(dx||dy){resizewin(opwin,dx,dy,opedges);opx=mx;opy=my;}
		if(pressed&6){cancelop();break;}
		if(!(now&1))state=S_IDLE;
		break;}
	case S_SELDRAG:{
		if(now&1)update_sel();
		if(!(now&1)||(pressed&6)){
			int wastag=seltag,moved=selmoved,wi=selwin,px=mx;
			char cmd[CMD_MAX];int n=0;
			if(wastag&&!moved&&!(pressed&6)&&wi>=0&&wi<WINDOWS)n=tag_command_at(windows+wi,wi,px,cmd,sizeof(cmd));
			finish_sel(0);
			if(wastag&&wi>=0&&wi<WINDOWS&&alive(&windows[wi])){
				if(n>0){windows[wi].tagsel=0;execute_text(windows+wi,wi,cmd,n);}
				else if(!moved)windows[wi].hassel=0;
			}
		}
		break;}
	}
	buttons=now;
	if(mx!=ox||my!=oy)pointerdirty=1;
}

static void keymenu(int k){
	if(state==S_MENU){
		if(k==KEY_UP||k==KEY_DOWN){
			menuhover=menuhover<0?(k==KEY_DOWN?0:menucount-1):(menuhover+(k==KEY_DOWN?1:menucount-1))%menucount;
			dirty=1;
		}else if(k=='\n'){
			int item=menuhover;closemenu();if(item>=0)menuaction(item);
		}else if(k==27)closemenu();
		return;
	}
	if(state==S_SELDRAG){if(k==27)finish_sel(1);return;}
	if(k==27)cancelop();
}
static int bindingaction(struct binding *b){
	switch(b->action){
	case BA_TERM:{struct rect r;cascaderect(&r);newterm(r);return 1;}
	case BA_CLOSE:retire(focus,1);return 1;
	case BA_HIDE:hidewin(focus);return 1;
	case BA_NEXT:cycle(1);return 1;case BA_PREV:cycle(-1);return 1;
	case BA_MENU:openmenu();return 1;
	case BA_UP:case BA_DOWN:case BA_LEFT:case BA_RIGHT:if(focus>=0)moverect(focus,b->action==BA_LEFT?-U(12):b->action==BA_RIGHT?U(12):0,b->action==BA_UP?-U(12):b->action==BA_DOWN?U(12):0);return 1;
	case BA_RUP:case BA_RDOWN:case BA_RLEFT:case BA_RRIGHT:if(focus>=0)resizewin(focus,b->action==BA_RLEFT?-U(12):b->action==BA_RRIGHT?U(12):0,b->action==BA_RUP?-U(12):b->action==BA_RDOWN?U(12):0,0);
		if(focus>=0){struct window*q=windows+focus;q->w=clamp(q->w,minw(),W-q->x);q->h=clamp(q->h,minh(),H-q->y);dirty=1;}return 1;
	case BA_RELOAD:reloadpending=1;return 1;
	case BA_QUIT:running=0;return 1;
	case BA_LAUNCH:newapp(b->program);return 1;
	}
	return 0;
}
static int shortcut(uchar k){
	for(int i=0;i<BIND_COUNT;i++)if(bindings[i].key==k&&bindings[i].action)return bindingaction(bindings+i);
	if(k>=KEY_WM_BIND_BASE&&k<KEY_WM_BIND_BASE+74)return 1;
	if(k==KEY_WM_NEW){struct rect r;cascaderect(&r);newterm(r);return 1;}
	if(k==KEY_WM_CLOSE){retire(focus,1);return 1;}
	if(k==KEY_WM_MIN){hidewin(focus);return 1;}
	if(k==KEY_WM_NEXT){cycle(1);return 1;}
	if(k==KEY_WM_PREV){cycle(-1);return 1;}
	if(k>=KEY_WM_UP&&k<=KEY_WM_RIGHT){if(focus>=0)moverect(focus,k==KEY_WM_LEFT?-U(12):k==KEY_WM_RIGHT?U(12):0,k==KEY_WM_UP?-U(12):k==KEY_WM_DOWN?U(12):0);return 1;}
	if(k>=KEY_WM_RESIZE_UP&&k<=KEY_WM_RESIZE_RIGHT){
		if(focus>=0)resizewin(focus,k==KEY_WM_RESIZE_LEFT?-U(12):k==KEY_WM_RESIZE_RIGHT?U(12):0,k==KEY_WM_RESIZE_UP?-U(12):k==KEY_WM_RESIZE_DOWN?U(12):0,0);
		return 1;
	}
	return 0;
}
static int keycode(const char *s,int shifted){
	if(eq(s,"enter"))return KEY_WM_BIND_BASE+36+(shifted?37:0);
	if(eq(s,"left"))return shifted?KEY_WM_RESIZE_LEFT:KEY_WM_LEFT;
	if(eq(s,"right"))return shifted?KEY_WM_RESIZE_RIGHT:KEY_WM_RIGHT;
	if(eq(s,"up"))return shifted?KEY_WM_RESIZE_UP:KEY_WM_UP;
	if(eq(s,"down"))return shifted?KEY_WM_RESIZE_DOWN:KEY_WM_DOWN;
	if(len(s)==1&&s[0]>='a'&&s[0]<='z')return KEY_WM_BIND_BASE+s[0]-'a'+(shifted?37:0);
	if(len(s)==1&&s[0]>='0'&&s[0]<='9')return KEY_WM_BIND_BASE+26+s[0]-'0'+(shifted?37:0);
	return -1;
}
static int actioncode(const char *s){
	if(eq(s,"reload"))return BA_RELOAD;if(eq(s,"quit"))return BA_QUIT;
	if(eq(s,"terminal")||eq(s,"new"))return BA_TERM;if(eq(s,"close")||eq(s,"delete"))return BA_CLOSE;if(eq(s,"hide")||eq(s,"minimize"))return BA_HIDE;
	if(eq(s,"menu"))return BA_MENU;
	if(eq(s,"focus-next"))return BA_NEXT;if(eq(s,"focus-prev"))return BA_PREV;
	if(eq(s,"move-up"))return BA_UP;if(eq(s,"move-down"))return BA_DOWN;if(eq(s,"move-left"))return BA_LEFT;if(eq(s,"move-right"))return BA_RIGHT;
	if(eq(s,"resize-up"))return BA_RUP;if(eq(s,"resize-down"))return BA_RDOWN;if(eq(s,"resize-left"))return BA_RLEFT;if(eq(s,"resize-right"))return BA_RRIGHT;
	return -1;
}
static int addbinding(int key,int action,const char *program,int explicit){
	struct binding *b=0,*freebind=0;
	for(int i=0;i<BIND_COUNT;i++){
		if(bindings[i].action&&bindings[i].key==key){b=bindings+i;break;}
		if(!bindings[i].action&&!freebind)freebind=bindings+i;
	}
	if(b&&(!explicit||b->explicit))return -1;if(!b)b=freebind;if(!b)return -1;
	if(action==BA_LAUNCH){if(!program||program[0]!='/'||len(program)>=sizeof(b->program))return -1;for(int i=0;(b->program[i]=program[i]);i++);}
	else b->program[0]=0;
	b->key=key;b->action=action;b->explicit=explicit;return 0;
}
static int bindconfig(char *key,const char *value){
	if(!starts(key,"bind."))return -1;
	char *p=key+5,*name=0;int shift=0,super=0;
	while(*p){char *part=p;while(*p&&*p!='+')p++;int last=!*p;if(!last)*p++=0;
		if(eq(part,"super")){if(super)return -1;super=1;}
		else if(eq(part,"shift")){if(shift)return -1;shift=1;}
		else if(last){if(name)return -1;name=part;}
		else return -1;
	}
	if(!super||!name||!*name)return -1;int code=keycode(name,shift);if(code<0)return -1;
	int action=actioncode(value);const char *program=0;
	if(starts(value,"launch:")){action=BA_LAUNCH;program=value+7;if(!*program)return -1;}
	if(action<0)return -1;return addbinding(code,action,program,1);
}
static void defaultbindings(void){
	addbinding(KEY_WM_BIND_BASE+17,BA_RELOAD,0,0);
	addbinding(KEY_WM_BIND_BASE+36,BA_TERM,0,0);
	addbinding(KEY_WM_BIND_BASE+16,BA_CLOSE,0,0);
	addbinding(KEY_WM_BIND_BASE+12,BA_HIDE,0,0);
	addbinding(KEY_WM_BIND_BASE+9,BA_NEXT,0,0);addbinding(KEY_WM_BIND_BASE+10,BA_PREV,0,0);
	addbinding(KEY_WM_BIND_BASE+7,BA_LEFT,0,0);addbinding(KEY_WM_BIND_BASE+11,BA_RIGHT,0,0);
	addbinding(KEY_WM_BIND_BASE+20,BA_UP,0,0);addbinding(KEY_WM_BIND_BASE+18,BA_DOWN,0,0);
	addbinding(KEY_WM_BIND_BASE+44,BA_RLEFT,0,0);addbinding(KEY_WM_BIND_BASE+48,BA_RRIGHT,0,0);
	addbinding(KEY_WM_BIND_BASE+57,BA_RUP,0,0);addbinding(KEY_WM_BIND_BASE+55,BA_RDOWN,0,0);
	addbinding(KEY_WM_BIND_BASE+16+37,BA_QUIT,0,0);
}
static void usage(int fd){
	put(fd,"usage: wm [--defaults] [-r 640x480|1024x768|1280x720|1920x1080] [-s auto|1|2|3]\n");
}
static int configline(char *p){
	while(*p==' '||*p=='\t'||*p=='\r')p++;
	if(!*p||*p=='#')return 0;
	char *k=p;while(*p&&*p!=' '&&*p!='\t'&&*p!='=')p++;
	if(!*p)return -1;*p++=0;
	while(*p==' '||*p=='\t'||*p=='=')p++;
	char *v=p;while(*p&&*p!=' '&&*p!='\t'&&*p!='\r')p++;
	if(*p){char c=*p;*p++=0;if(c!='#'){while(*p==' '||*p=='\t'||*p=='\r')p++;if(*p&&*p!='#')return -1;}}
	if(starts(k,"bind."))return bindconfig(k,v);
	if(reloading&&!eq(k,"bind"))return 0;
	if(eq(k,"font")||eq(k,"font.terminal")){if(fontselect(v)<0)return -1;termexplicit=1;}
	else if(eq(k,"font.ui")){
		int n=eq(v,"bunix")?0:eq(v,"terminal")?1:eq(v,"fixedsys")?2:(eq(v,"sony")||eq(v,"console"))?3:-1;
		if(n<0)return -1;uifont=n;uiw=n==3?8:6;uih=n==3?16:7;uiexplicit=1;
	}
	else if(eq(k,"font.terminal.scale")){
		if(eq(v,"auto"))termscale=0;else{int n=integer(v);if(n<1||n>3)return -1;termscale=n;}
	}
	else if(eq(k,"cursor.scale")){int n=integer(v);if(n<1||n>2)return -1;}
	else if(eq(k,"resolution")){
		if(eq(v,"640x480")){W=640;H=480;}else if(eq(v,"1024x768")){W=1024;H=768;}
		else if(eq(v,"1280x720")){W=1280;H=720;}else if(eq(v,"1920x1080")){W=1920;H=1080;}else return -1;
	}else if(eq(k,"scale")){if(eq(v,"auto"))scale=0;else {int n=integer(v);if(n<1||n>3)return -1;scale=n;}}
	else if(eq(k,"startup")){
		if(v[0]!='/'||len(v)>=sizeof(startupapp))return -1;
		for(int i=0;(startupapp[i]=v[i]);i++);
	}
	else if(eq(k,"gap")||eq(k,"master")||eq(k,"layout")||eq(k,"wallpaper")||eq(k,"wallpaper.scale")||eq(k,"float.application")||starts(k,"color."))return 0;
	else return -1;
	return 0;
}
static int config(const char *path,int optional){
	struct stat st;if(stat(path,&st)<0)return optional?0:-1;
	if(st.type!=REG||st.size>1023)return -1;
	int fd=open(path,RD);if(fd<0)return -1;
	char buf[1024];int used=0,n;
	while(used<st.size&&(n=read(fd,buf+used,st.size-used))>0)used+=n;
	close(fd);if(used!=st.size)return -1;
	for(int j=0;j<used;j++)if(!buf[j])return -1;
	buf[used]=0;char *p=buf;
	int lineno=0;
	while(*p){char *ln=p;while(*p&&*p!='\n')p++;if(*p)*p++=0;lineno++;
		if(configline(ln)<0){put(2,path);put(2,":");number(2,lineno);put(2,": invalid setting\n");return -1;}
	}
	return 0;
}
static void reloadconfig(void){
	struct binding saved[BIND_COUNT];
	for(int i=0;i<BIND_COUNT;i++){saved[i]=bindings[i];bindings[i]=(struct binding){0};}
	defaultbindings();reloading=1;
	if(config("/etc/wm.conf",0)<0||config("/home/.wmrc",1)<0){
		for(int i=0;i<BIND_COUNT;i++)bindings[i]=saved[i];
		notice="wm: reload failed";
	}else notice=0;
	reloading=reloadpending=0;dirty=1;
}
static int options(int ac,char**av){
	for(int i=1;i<ac;i++){
		if(eq(av[i],"-r")&&i+1<ac){
			const char *r=av[++i];
			if(eq(r,"640x480")){W=640;H=480;}
			else if(eq(r,"1024x768")){W=1024;H=768;}
			else if(eq(r,"1280x720")){W=1280;H=720;}
			else if(eq(r,"1920x1080")){W=1920;H=1080;}
			else return -1;
		}else if(eq(av[i],"-s")&&i+1<ac){
			const char *r=av[++i];
			if(eq(r,"auto"))scale=0;
			else if(eq(r,"1"))scale=1;
			else if(eq(r,"2"))scale=2;
			else if(eq(r,"3"))scale=3;
			else return -1;
		}else return -1;
	}
	if(!scale)scale=W>=1280?2:1;
	if(W/scale<320||H/scale<200)return -1;
	COLS=W/CW;mx=W/2;my=H/2;return 0;
}
int main(int ac,char**av){
	int defaults=ac>1&&eq(av[1],"--defaults");
	defaultbindings();
	if(defaults){ac--;av++;}
	if(ac==2&&eq(av[1],"-h")){usage(1);return 0;}
	if(!defaults&&(config("/etc/wm.conf",0)<0||config("/home/.wmrc",1)<0)){put(2,"wm: invalid config\n");return 2;}
	if(options(ac,av)<0){usage(2);return 2;}
	if(!defaults){
		struct stat st;
		if(stat("/usr/share/fonts/fixedsys.mxf",&st)==0){if(!uiexplicit)uifont=2;}
		if(!termexplicit)fontselect("console");
	}
	if(loadui()<0){put(2,"wm: invalid UI font; import original NT fonts\n");return 2;}
	if(loadfont()<0){put(2,"wm: selected NT font missing or invalid; import original FON files on host\n");return 2;}
	if(!defaults&&!termscale&&termfont>=2&&W>=1920&&scale==1)termscale=2;
	COLS=W/CW;
	history=sbrk(WINDOWS*HISTORY*TERMW);
	if(history==(void*)-1){put(2,"wm: insufficient memory for history\n");return 1;}
	if(allocframe()<0){put(2,"wm: insufficient memory for selected resolution\n");return 1;}
	int kb=open("/dev/kbd",RD),ms=open("/dev/mouse",RD),fb=open("/dev/fb",WR);
	if(kb<0||ms<0||fb<0){if(fb>=0)close(fb);put(2,"wm: display or input unavailable\n");return 1;}
	struct fbconfig mode={(uint)W,(uint)H,0};
	if(write(fb,&mode,sizeof(mode))!=sizeof(mode)){close(fb);put(2,"wm: display rejected selected resolution\n");return 1;}
	char cwd[PATHW];
	if(S(GETCWD,cwd,sizeof(cwd),0)==0&&cwd[0])copystr(wmwd,sizeof(wmwd),cwd);
	if(startupapp[0]){if(newapp(startupapp)<0){while(count)retire(order[count-1],1);close(fb);put(2,"wm: terminal unavailable\n");return 1;}}
	else {struct rect r;cascaderect(&r);if(newterm(r)<0){while(count)retire(order[count-1],1);close(fb);put(2,"wm: terminal unavailable\n");return 1;}}
	while(running){
		for(int batch=0;batch<4&&S(READY,ms,RD,0)>0;batch++){
			struct mouse_event events[32];int n=read(ms,events,sizeof(events));
			if(n<=0)break;
			for(int j=0;j<n/(int)sizeof(events[0]);j++)mouse(events[j]);
		}
		char keys[64];int nk=S(READY,kb,RD,0)>0?read(kb,keys,sizeof(keys)):0;
		for(int batch=0;batch<nk;batch++){uchar k=(uchar)keys[batch];
			if(state!=S_IDLE){keymenu(k);continue;}
			if(shortcut(k))continue;
			if(focus>=0){struct window*q=windows+focus;if(!alive(q))continue;
				if(q->kind==W_FILE){filekey(focus,k);continue;}
				if(k==3&&q->kind==W_TERM&&S(JOBCTL,JOB_INTERRUPT,q->pid,0)>0){q->khead=q->ktail;q->shlen=0;continue;}
				if(k==KEY_PGUP||k==KEY_PGDN){
					int page=rows(q)-1;if(page<1)page=1;
					int next=clamp(q->scroll+(k==KEY_PGUP?page:-page),0,maxscroll(q));
					if(next!=q->scroll){q->scroll=next;changed|=1u<<focus;fullwindow|=1u<<focus;}
					continue;
				}
				if(q->kind==W_TERM){
					if(q->scroll){q->scroll=0;changed|=1u<<focus;fullwindow|=1u<<focus;}
					if(k=='\n'){shell_cd(q,q->shline,q->shlen);q->shlen=0;}
					else if(k==3||k==21){q->shlen=0;}
					else if(k==23){
						while(q->shlen>0&&(q->shline[q->shlen-1]==' '||q->shline[q->shlen-1]=='\t'))q->shlen--;
						while(q->shlen>0&&q->shline[q->shlen-1]!=' '&&q->shline[q->shlen-1]!='\t')q->shlen--;
					}
					else if(k==8||k==127){if(q->shlen>0)q->shlen--;}
					else if(k>=32&&k<127&&q->shlen<(int)sizeof(q->shline)-1)q->shline[q->shlen++]=(char)k;
					enqueue(q,k);
				}else if(q->kind==W_OUT){
					if(q->scroll){q->scroll=0;changed|=1u<<focus;fullwindow|=1u<<focus;}
				}
			}
		}
		for(int i=0;i<WINDOWS;i++)if(alive(&windows[i])&&windows[i].kind==W_TERM&&windows[i].input>=0)flush(windows+i);
		for(int i=0;i<WINDOWS;i++){
			struct window*q=windows+i;
			if(!alive(q)||q->output<0)continue;
			if(S(READY,q->output,RD,0)>0){
				char buf[512];int n=read(q->output,buf,sizeof(buf));
				if(n<=0){
					close(q->output);q->output=-1;
					if(q->kind==W_OUT){
						if(q->pid>0){int rc=0;wait(q->pid,&rc);q->pid=0;}
						if(!q->hidden)changed|=1u<<i;
					}else retire(i,1);
				}else{
					for(int j=0;j<n;j++){int row=q->row;output(q,buf[j]);if(row!=q->row||buf[j]==12)fullwindow|=1u<<i;}
					if(!q->hidden)changed|=1u<<i;
				}
			}
		}
		if(running&&reloadpending)reloadconfig();
		if(running&&(dirty||changed||pointerdirty||region))draw(fb);
		if(running)S(SLEEP,1,0,0);
	}
	while(count)retire(order[count-1],1);
	close(fb);if(failed){put(2,"wm: framebuffer failed\n");return 1;}return 0;
}
