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
#define KEYQ 128
#define BLACK 0
#define WHITE 7
#define FRAME_BYTES (W*H)
#define MENU_MAX (WINDOWS+5)
static int termscale;
static uchar *pixels;
static char *history;
static uchar *historyattr;
static const char *notice;
struct rect {int x,y,w,h;};
struct window {
	int x,y,w,h,pid,input,output,hidden;
	int col,row,scroll,firstrow,bottom;
	int khead,ktail;
	int paintrow,paintfirst,painttotal;
	int escstate,csin,csihave,csival,csiparam[2],csiprivate;
	int mousemode,rawmode,sizereport,sizepending;
	char keys[KEYQ];
	ushort length[HISTORY];
	char *lines;
	uchar *attrs,attr;
};
static struct window windows[WINDOWS];
static int order[WINDOWS],count,focus=-1,mx,my,buttons;
static int fwdwin=-1,fwdbuttons;
static int dirty=1,running=1,failed;
static int state;
enum { S_IDLE,S_MENU,S_NEW,S_MOVEWAIT,S_RESIZEBAND,S_MOVEDRAG,S_RESIZEDRAG };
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
static int fmtint(char *d,int v){
	if(v<0){d[0]='-';return 1+fmtint(d+1,-v);}
	char t[12];int n=0;
	do{t[n++]='0'+v%10;v/=10;}while(v);
	for(int i=0;i<n;i++)d[i]=t[n-1-i];
	return n;
}
static char *line(struct window*q,int row){return q->lines+(row%HISTORY)*COLS;}
static uchar *aline(struct window*q,int row){return q->attrs?q->attrs+(row%HISTORY)*COLS:0;}
static int oldest(struct window*q){return q->firstrow;}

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
static int term_cells_of(const char *s,int n){
	int cells=0,i=0;
	while(i<n){
		if((uchar)s[i]<128){cells++;i++;continue;}
		unsigned cp;int w=term_decode(s,n,i,&cp);int used=term_used(s,n,i);
		cells+=w;i+=used>0?used:1;
	}
	return cells;
}
static int row_cellend(const char *b,int n,int cells){
	int i=0,acc=0;
	while(acc<cells&&i<n){
		unsigned cp;int w=term_decode(b,n,i,&cp);int used=term_used(b,n,i);
		if(used<1)break;
		acc+=w>0?w:1;i+=used;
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
static void termrender(int x,int y,const char *row,int bstart,int bend,int c,int color,const uchar *attrs){
	int cell=0;
	for(int i=bstart;i<bend;){
		uchar uc=(uchar)row[i];
		int inv=attrs&&(attrs[cell]&1);
		int fg=inv?WHITE:color;
		if(uc<128){
			if(cell<c){
				if(inv)fill(x+cell*CW,y,CW,CH,BLACK);
				termglyph(x+cell*CW,y,uc,fg);
			}
			i++;cell++;continue;
		}
		unsigned cp;int w=term_decode(row,bend,i,&cp);int used=term_used(row,bend,i);
		if(used<1)used=1;
		int show=w;if(cell+show>c)show=c-cell;
		if(show>0){
			if(inv)fill(x+cell*CW,y,show*CW,CH,BLACK);
			termglyph_cp(x+cell*CW,y,cp,show,fg);
		}
		i+=used;cell+=w;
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
static int rows(struct window*q){return clamp((q->h-TBAR-FRAME-U(2))/CH,0,H/CH);}
static int minw(void){return 2*FRAME+U(8)+CW;}
static int minh(void){return TBAR+FRAME+CH+U(2);}
static void title(char*s,int i){
	const char*p="xsh ";while(*p)*s++=*p++;*s++='1'+i;*s=0;
}

static int chunks(struct window*q,int row){
	int n=q->length[row%HISTORY];
	if(row==q->row&&q->col>=n)n=q->col+1;
	int total=term_cells_of(line(q,row),n);
	int c=cols(q);
	return total?(total+c-1)/c:1;
}
static int visualrows(struct window*q){
	int n=0;for(int r=oldest(q);r<=q->bottom;r++)n+=chunks(q,r);return n;
}
static int maxscroll(struct window*q){int n=visualrows(q)-rows(q);return n>0?n:0;}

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
	char label[16];title(label,i);
	text(x+FRAME+2,y+2,label,active?WHITE:BLACK);
	int c=cols(q),nr=rows(q),total=visualrows(q);
	if(!nr)return;
	q->scroll=clamp(q->scroll,0,total>nr?total-nr:0);
	int first=total-q->scroll-nr;if(first<0)first=0;
	int end=total-q->scroll,k=0;
	q->paintrow=q->row;q->paintfirst=first;q->painttotal=total;
	for(int row=oldest(q);row<=q->bottom;row++){
		int n=chunks(q,row),len=q->length[row%HISTORY];
		if(k+n<=first){k+=n;continue;}
		if(k>=end)break;
		for(int part=0;part<n;part++,k++){
			if(k<first||k>=end)continue;
			int py=y+TBAR+U(1)+(k-first)*CH;
			char *lr=line(q,row);
			int bs=row_cellend(lr,len,part*c);
			int be=row_cellend(lr,len,(part+1)*c);
			uchar *ar=aline(q,row);
			termrender(x+FRAME+U(2),py,lr,bs,be,c,BLACK,ar);
			if(active&&!q->scroll&&row==q->row){
				int ccell=term_cells_of(lr,(q->col<len?q->col:len));
				if(ccell/c==part){
					int cc=ccell-part*c;
					if(cc>c)cc=c;
					int inv=ar&&(ar[part*c+cc]&1);
					fill(x+FRAME+U(2)+cc*CW,py+TS(termh-2),TS(inkw),TS(1),inv?WHITE:BLACK);
				}
			}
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
	for(int z=0;z<count;z++){int i=order[z];if(windows[i].pid>0&&!windows[i].hidden)ids[n++]=i;}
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
	if(i<0||i>=WINDOWS||windows[i].pid<=0)return;
	windows[i].hidden=0;
	raisewin(i);
	focus=i;
	dirty=1;
}
static void nextfocus(void){
	focus=-1;
	for(int z=count-1;z>=0;z--){int i=order[z];if(windows[i].pid>0&&!windows[i].hidden){focus=i;break;}}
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

static const char *wallnames[]={"black","graphite","slate","navy","teal","forest","wine","sand"};
static int wallpaper;
static int wallcolor(void){return wallpaper?8+wallpaper:BLACK;}
static char wallpath[192];
static uchar *wallimage;
static int wallw,wallh,wallmode;
static int wallleft,walltop,walldw,walldh;
static ushort wallx[1920],wally[1080];
static struct fbpalette palette={FB_PALETTE_MAGIC,{
	{0,0,0},{208,208,208},{136,136,136},{80,80,80},
	{168,168,168},{48,48,48},{0,0,0},{255,255,255},
	{0,0,0},{36,36,36},{48,60,72},{16,28,56},
	{16,56,56},{24,48,32},{64,24,36},{100,88,68}
}};
static int palettechanged;
static int hex(int c){
	if(c>='0'&&c<='9')return c-'0';
	if(c>='a'&&c<='f')return c-'a'+10;
	if(c>='A'&&c<='F')return c-'A'+10;
	return -1;
}
static int rgb(const char *s,uchar *out){
	if(*s=='#')s++;
	if(len(s)!=6)return -1;
	uchar v[3];
	for(int j=0;j<3;j++){int a=hex(s[2*j]),b=hex(s[2*j+1]);if(a<0||b<0)return -1;v[j]=a*16+b;}
	for(int j=0;j<3;j++)out[j]=v[j];
	palettechanged=1;return 0;
}
static int setwall(const char *s){
	if(eq(s,"none")||eq(s,"white")){wallpaper=0;wallpath[0]=0;palettechanged=1;return 0;}
	if(*s=='/'){
		if(len(s)>=(int)sizeof(wallpath))return -1;
		for(int i=0;(wallpath[i]=s[i]);i++);
		return 0;
	}
	if(*s=='#'||len(s)==6){
		if(rgb(s,palette.rgb[16])==0){wallpaper=8;wallpath[0]=0;return 0;}
	}
	for(int i=0;i<8;i++)if(eq(s,wallnames[i])){wallpaper=i;wallpath[0]=0;palettechanged=1;return 0;}
	return -1;
}
static int pnmspace(int c){return c==' '||c=='\t'||c=='\n'||c=='\r';}
static int ppmword(int fd,char *s,int cap){
	char c;int n=0;
	for(;;){
		if(read(fd,&c,1)!=1)return -1;
		if(c=='#'){do{if(read(fd,&c,1)!=1)return -1;}while(c!='\n');continue;}
		if(!pnmspace(c))break;
	}
	do{if(n==cap-1)return -1;s[n++]=c;if(read(fd,&c,1)!=1)return -1;}while(!pnmspace(c));
	s[n]=0;return (uchar)c;
}
static void wallgeometry(void){
	int dh=H;
	wallleft=walltop=0;walldw=W;walldh=dh;
	if(wallmode==1||wallmode==2){
		int wide=W*wallh>dh*wallw;
		if((wallmode==1&&wide)||(wallmode==2&&!wide))walldw=dh*wallw/wallh;
		else walldh=W*wallh/wallw;
	}else if(wallmode==3){walldw=wallw;walldh=wallh;}
	if(walldw<1)walldw=1;
	if(walldh<1)walldh=1;
	wallleft=(W-walldw)/2;
	walltop=(dh-walldh)/2;
	if(wallmode){
		for(int i=0;i<W;i++)wallx[i]=wallmode==4?i%wallw:(i<wallleft||i>=wallleft+walldw)?65535:(i-wallleft)*wallw/walldw;
		for(int i=0;i<dh;i++)wally[i]=wallmode==4?i%wallh:(i<walltop||i>=walltop+walldh)?65535:(i-walltop)*wallh/walldh;
	}
}
struct wallreader {int fd,pos,end;uchar buf[512];};
static int wallbyte(struct wallreader *r){
	if(r->pos==r->end){r->end=read(r->fd,r->buf,sizeof(r->buf));r->pos=0;if(r->end<=0){r->end=0;return -1;}}
	return r->buf[r->pos++];
}
static int walldecode(struct wallreader *r,uchar *dst,int size){
	int at=0;
	while(at<size){
		int t=wallbyte(r);if(t<0)return -1;
		if(t<128){
			int n=t+1;if(n>size-at)return -1;
			while(n--){int c=wallbyte(r);if(c<0||c>=224)return -1;dst[at++]=(uchar)(c+32);}
		}else{
			int lo=wallbyte(r),hi=wallbyte(r),n=(t&127)+3;
			if(lo<0||hi<0)return -1;
			int distance=lo+256*hi;
			if(!distance||distance>at||n>size-at)return -1;
			while(n--){dst[at]=dst[at-distance];at++;}
		}
	}
	if(r->pos!=r->end)return -1;
	uchar extra;
	return read(r->fd,&extra,1)==0?0:-1;
}
static int loadindexed(int f){
	struct wallreader r={.fd=f};
	int a=wallbyte(&r),b=wallbyte(&r),c=wallbyte(&r),d=wallbyte(&r);
	if(a<0||b<0||c<0||d<0)return -1;
	wallw=a+256*b;wallh=c+256*d;
	if(wallw<1||wallh<1||wallw>960||wallh>720||wallw*wallh>691200)return -1;
	for(int i=32;i<256;i++)for(int j=0;j<3;j++){int k=wallbyte(&r);if(k<0)return -1;palette.rgb[i][j]=k;}
	wallimage=sbrk(wallw*wallh);
	if(wallimage==(void*)-1){wallimage=0;return -1;}
	if(walldecode(&r,wallimage,wallw*wallh)<0){sbrk(-wallw*wallh);wallimage=0;return -1;}
	for(int i=0;i<W;i++)wallx[i]=i*wallw/W;
	wallgeometry();palettechanged=1;return 0;
}
static int wallfinish(int f){
	char extra;
	if(read(f,&extra,1)!=0)return -1;
	for(int i=0;i<W;i++)wallx[i]=i*wallw/W;
	wallgeometry();
	for(int a=0;a<6;a++)for(int b=0;b<6;b++)for(int c=0;c<6;c++){
		uchar *p=palette.rgb[32+a*36+b*6+c];
		p[0]=a*51;p[1]=b*51;p[2]=c*51;
	}
	palettechanged=1;
	return 0;
}
static int loadwall(void){
	if(!wallpath[0])return 0;
	struct stat st;
	if(stat(wallpath,&st)<0||st.type!=REG||st.size>131072)return -1;
	int f=open(wallpath,RD);
	if(f<0)return -1;
	char s[16];int sep;uchar row[960];
	if(ppmword(f,s,sizeof(s))<0)goto bad;
	if(eq(s,"MXW1")){int rc=loadindexed(f);close(f);return rc;}
	int plain=eq(s,"P3");
	if(!plain&&!eq(s,"P6"))goto bad;
	if(ppmword(f,s,sizeof(s))<0)goto bad;
	wallw=integer(s);
	if(ppmword(f,s,sizeof(s))<0)goto bad;
	wallh=integer(s);
	if(wallw<1||wallw>320||wallh<1||wallh>320||wallw*wallh>43200)goto bad;
	sep=ppmword(f,s,sizeof(s));
	if(sep<0||!eq(s,"255"))goto bad;
	if(sep=='\r')goto bad;
	wallimage=sbrk(wallw*wallh);
	if(wallimage==(void*)-1){wallimage=0;goto bad;}
	if(plain){
		for(int y=0;y<wallh;y++)for(int x=0;x<wallw;x++){
			int v[3];
			for(int j=0;j<3;j++){
				if(ppmword(f,s,sizeof(s))<0)goto bad;
				v[j]=integer(s);
				if(v[j]<0||v[j]>255)goto bad;
			}
			int a=(v[0]*5+127)/255,b=(v[1]*5+127)/255,c=(v[2]*5+127)/255;
			wallimage[y*wallw+x]=32+a*36+b*6+c;
		}
	}else for(int y=0;y<wallh;y++){
		int n=0,r;
		while(n<3*wallw&&(r=read(f,row+n,3*wallw-n))>0)n+=r;
		if(n!=3*wallw)goto bad;
		for(int x=0;x<wallw;x++){
			uchar *p=row+x*3;
			int a=(p[0]*5+127)/255,b=(p[1]*5+127)/255,c=(p[2]*5+127)/255;
			wallimage[y*wallw+x]=32+a*36+b*6+c;
		}
	}
	if(wallfinish(f)<0)goto bad;
	close(f);
	return 0;
	bad:
	close(f);
	if(wallimage){sbrk(-wallw*wallh);wallimage=0;}
	return -1;
}
static void background(int x,int y,int w,int h){
	if(!wallimage){fill(x,y,w,h,wallpaper?wallcolor():WHITE);return;}
	int left=clamp(x,0,W),right=clamp(x+w,0,W),top=clamp(y,0,H),bottom=clamp(y+h,0,H);
	for(int j=top;j<bottom;j++){
		uchar *d=pixels+j*W;
		if(!wallmode){
			const uchar *row=wallimage+(j*wallh/H)*wallw;
			for(int i=left;i<right;i++)d[i]=row[wallx[i]];
			continue;
		}
		if(wally[j]==65535){for(int i=left;i<right;i++)d[i]=wallcolor();continue;}
		const uchar *row=wallimage+wally[j]*wallw;
		for(int i=left;i<right;i++)d[i]=wallx[i]==65535?wallcolor():row[wallx[i]];
	}
}

static void menubuild(void){
	menucount=0;
	const char *ops[]={"New","Resize","Move","Delete","Hide"};
	for(int i=0;i<5;i++){const char *s=ops[i];int n=0;while(*s&&n<19)menutext[menucount][n++]=*s++;menutext[menucount][n]=0;menusel[menucount]=-1;menucount++;}
	for(int z=0;z<count&&menucount<MENU_MAX;z++){
		int i=order[z];if(!windows[i].hidden||windows[i].pid<=0)continue;
		char label[16];title(label,i);int n=0;while(label[n]&&n<19){menutext[menucount][n]=label[n];n++;}menutext[menucount][n]=0;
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
		background(0,0,W,H);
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
			background(cl,ct,cr-cl,cb-ct);
			int ids[WINDOWS],n=paintorder(ids);
			for(int z=0;z<n;z++){int i=ids[z];struct window*q=windows+i;
				if(q->x<cr&&q->x+q->w>cl&&q->y<cb&&q->y+q->h>ct)frame(i);
			}
			overlay();
			damage(cl,ct,cr-cl,cb-ct);
		}
		for(int z=0;z<count;z++){
			int i=order[z];struct window*q=windows+i;
			if(!q->pid||q->hidden)continue;
			if(!(changed&(1u<<i))&&!(fullwindow&(1u<<i)))continue;
			frame(i);
			damage(q->x,q->y,q->w,q->h);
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
	void *p=sbrk(FRAME_BYTES);if(p==(void*)-1)return -1;pixels=p;return 0;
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
static int newterm(struct rect r){
	if(count==WINDOWS)return failterm("xsh: window limit");
	int i=0;while(i<WINDOWS&&windows[i].pid>0)i++;if(i==WINDOWS)return failterm("xsh: window limit");
	if(pixels){if(sbrk(-FRAME_BYTES)==(void*)-1)return failterm("xsh: frame release failed");pixels=0;}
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
	struct window*q=windows+i;*q=(struct window){.pid=p,.input=a[1],.output=b[0],.x=r.x,.y=r.y,.w=r.w,.h=r.h,.lines=history+i*HISTORY*COLS,.attrs=historyattr+i*HISTORY*COLS};
	order[count++]=i;
	selectwin(i);
	done:
	if(allocframe()<0){running=0;failed=1;notice="wm: frame allocation failed";return -1;}
	if(p<0)return failterm("xsh: pipe or fork failed");
	notice=0;return 0;
}
static void cascaderect(struct rect*r){
	static int cascade;
	int w=W*3/5,h=H*3/5;
	if(w<minw())w=minw();if(h<minh())h=minh();
	int span=U(16);
	int maxx=W-w,maxy=H-h;
	int k=cascade++;
	r->x=maxx>0?(k*span)%(maxx+1):0;
	r->y=maxy>0?(k*span)%(maxy+1):0;
	r->w=w;r->h=h;
	*r=fitrect(*r);
}
static int newapp(const char *path){
	if(!path||path[0]!='/'||len(path)>=sizeof(launchbuf))return failterm("wm: invalid application path");
	for(int i=0;(launchbuf[i]=path[i]);i++);
	struct rect r;cascaderect(&r);
	int rc=newterm(r);launchbuf[0]=0;return rc;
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
	if(r>q->bottom){
		int nr=rows(q);
		int limit=nr>0?q->firstrow+nr-1:q->bottom;
		if(r>limit)r=limit;
		while(q->bottom<r){
			q->bottom++;
			if(q->bottom-q->firstrow>=HISTORY)q->firstrow=q->bottom-HISTORY+1;
			q->length[q->bottom%HISTORY]=0;
			if(q->attrs)for(int i=0;i<COLS;i++)q->attrs[(q->bottom%HISTORY)*COLS+i]=0;
		}
	}
	return r;
}
static int termcol(struct window*q,int cells){
	char *lr=line(q,q->row);int len=q->length[q->row%HISTORY];
	if(cells<0)cells=0;
	if(cells>cols(q))cells=cols(q);
	int at=row_cellend(lr,len,cells);
	if(at==len){
		while(len<cells){lr[len]=' ';if(q->attrs)q->attrs[(q->row%HISTORY)*COLS+len]=0;len++;}
		q->length[q->row%HISTORY]=len;
		at=cells;
	}
	return at;
}
static void send_size(struct window*q);
static void termcsi(struct window*q,uchar f){
	if(q->csiprivate){
		if(f=='h'||f=='l'){
			int on=f=='h';
			for(int i=0;i<q->csin;i++){
				int v=q->csiparam[i];
				if(v==1000)q->mousemode=on?(q->mousemode|1):(q->mousemode&~1);
				else if(v==1006)q->mousemode=on?(q->mousemode|2):(q->mousemode&~2);
				else if(v==9001)q->rawmode=on;
			}
		}
		return;
	}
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
	case 'm':
		if(q->csin==0){q->attr=0;break;}
		for(int i=0;i<q->csin;i++){
			int v=q->csiparam[i];
			if(v<=0)q->attr=0;
			else if(v==7)q->attr|=1;
			else if(v==27)q->attr&=~1;
		}
		break;
	case 't':if(csiarg(q,0,0)==18){q->sizereport=1;send_size(q);}break;
	default:break;
	}
}
static void output(struct window*q,uchar c){
	if(q->escstate==1){
		if(c=='['){q->escstate=2;q->csin=q->csihave=q->csival=q->csiprivate=0;return;}
		q->escstate=0;return;
	}
	if(q->escstate==2){
		if(c>='0'&&c<='9'){q->csival=q->csival*10+(c-'0');if(q->csival>9999)q->csival=9999;q->csihave=1;return;}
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
	if(c<32)return;if(q->col>=cols(q))newline(q);
	line(q,q->row)[q->col]=c;
	if(q->attrs)q->attrs[(q->row%HISTORY)*COLS+q->col]=q->attr;
	q->col++;
	if(q->col>q->length[q->row%HISTORY])q->length[q->row%HISTORY]=q->col;
}
static void enqueue(struct window*q,uchar c){
	int next=(q->ktail+1)%KEYQ;if(next==q->khead){notice="xsh: input queue full";dirty=1;return;}q->keys[q->ktail]=c;q->ktail=next;
}
static void send_size(struct window*q){
	if(q->input<0)return;
	char b[32];int n=0;
	b[n++]='\033';b[n++]='[';b[n++]='8';b[n++]=';';
	n+=fmtint(b+n,rows(q));b[n++]=';';
	n+=fmtint(b+n,cols(q));b[n++]='t';
	for(int k=0;k<n;k++)enqueue(q,(uchar)b[k]);
}
static void mousecell(struct window*q,int *x,int *y){
	int ox=mx-(q->x+FRAME+U(2)),oy=my-(q->y+TBAR+U(1));
	int px=ox<0?0:ox/CW,py=oy<0?0:oy/CH;
	int c=cols(q),r=rows(q);
	if(px>=c)px=c-1;if(py>=r)py=r-1;
	*x=px;*y=py;
}
static void sendmouse(struct window*q,int code,int release){
	int x,y;mousecell(q,&x,&y);
	char b[48];int n=0;
	b[n++]='\033';b[n++]='[';
	if(q->mousemode&2){
		b[n++]='<';n+=fmtint(b+n,code);b[n++]=';';n+=fmtint(b+n,x+1);b[n++]=';';n+=fmtint(b+n,y+1);
		b[n++]=release?'m':'M';
	}else{
		b[n++]='M';b[n++]=(char)(32+(release?3:code));b[n++]=(char)(32+x+1);b[n++]=(char)(32+y+1);
	}
	for(int k=0;k<n;k++)enqueue(q,(uchar)b[k]);
}
static void flush(struct window*q){
	while(q->khead!=q->ktail&&S(READY,q->input,WR,0)>0){
		int n=q->ktail>q->khead?q->ktail-q->khead:KEYQ-q->khead;
		int sent=write(q->input,q->keys+q->khead,n);
		if(sent<=0){q->khead=q->ktail;break;}q->khead=(q->khead+sent)%KEYQ;
	}
}
static int redrawline(int i){
	struct window*q=windows+i;
	int nr=rows(q),c=cols(q),total=visualrows(q);
	if(!nr)return 0;
	int first=total-nr;if(first<0)first=0;
	if(q->row!=q->bottom)return 0;
	if(q->scroll||q->paintrow!=q->row||q->paintfirst!=first)return 0;
	int chunks_now=chunks(q,q->row),start=total-chunks_now;
	int lo=start>first?start:first,hi=total>q->painttotal?total:q->painttotal;
	if(hi>first+nr)hi=first+nr;
	if(hi<=lo)return 0;
	int x=q->x+FRAME,y=q->y+TBAR+U(1)+(lo-first)*CH,w=q->w-2*FRAME;
	int h=(hi-lo)*CH;
	fill(x,y,w,h,WHITE);
	int len=q->length[q->row%HISTORY];char *row=line(q,q->row);
	for(int k=lo;k<total&&k<hi;k++){
		int part=k-start,py=q->y+TBAR+U(1)+(k-first)*CH;
		int bs=row_cellend(row,len,part*c);
		int be=row_cellend(row,len,(part+1)*c);
		uchar *ar=aline(q,q->row);
		termrender(q->x+FRAME+U(2),py,row,bs,be,c,BLACK,ar);
		if(i==focus){
			int ccell=term_cells_of(row,(q->col<len?q->col:len));
			if(ccell/c==part){
				int cc=ccell-part*c;
				if(cc>c)cc=c;
				int inv=ar&&(ar[part*c+cc]&1);
				fill(q->x+FRAME+U(2)+cc*CW,py+TS(termh-2),TS(inkw),TS(1),inv?WHITE:BLACK);
			}
		}
	}
	q->painttotal=total;damage(x,y,w,h);return 1;
}

static void retire(int i,int terminate){
	if(i<0||i>=WINDOWS)return;
	struct window*q=windows+i;
	int at=-1;for(int z=0;z<count;z++)if(order[z]==i)at=z;
	if(at<0)return;
	if(q->pid>0){int rc=0;if(terminate)S(JOBCTL,JOB_CLOSE,q->pid,0);if(wait(q->pid,&rc)>0&&(rc==126||rc==127))notice="xsh: shell startup failed";q->pid=0;}
	close(q->input);close(q->output);q->input=q->output=-1;q->khead=q->ktail=0;
	if(fwdwin==i){fwdwin=-1;fwdbuttons=0;}
	for(;at+1<count;at++)order[at]=order[at+1];count--;
	if(focus==i)nextfocus();
	dirty=1;
}
static void hidewin(int i){
	if(i<0||i>=WINDOWS||!windows[i].pid)return;
	windows[i].hidden=1;
	if(focus==i)nextfocus();
	dirty=1;
}
static void restorewin(int i){
	if(i<0||i>=WINDOWS||!windows[i].pid)return;
	windows[i].hidden=0;
	selectwin(i);
}
static void cycle(int delta){
	int n=0,ids[WINDOWS];
	for(int z=0;z<count;z++){int i=order[z];if(windows[i].pid>0&&!windows[i].hidden)ids[n++]=i;}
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
	if(q->sizereport)q->sizepending=1;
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
	if(fwdwin>=0){
		struct window*q=windows+fwdwin;
		if(q->pid<=0){fwdwin=-1;fwdbuttons=0;}
		else{
			if(e.wheel){
				int steps=e.wheel>0?e.wheel:-e.wheel;if(steps>4)steps=4;
				for(int k=0;k<steps;k++)sendmouse(q,e.wheel>0?64:65,0);
			}
			if(released){
				int r=released&fwdbuttons;
				if(r&1)sendmouse(q,0,1);
				if(r&4)sendmouse(q,1,1);
				if(r&2)sendmouse(q,2,1);
				fwdbuttons&=~released;
			}
			if((now&fwdbuttons)&&(e.dx||e.dy)){
				int btn=(fwdbuttons&1)?0:(fwdbuttons&4)?1:2;
				sendmouse(q,32+btn,0);
			}
			if(!(fwdbuttons&now)){fwdbuttons=0;fwdwin=-1;}
			buttons=now;
			if(mx!=ox||my!=oy)pointerdirty=1;
			return;
		}
	}
	if(e.wheel&&state==S_IDLE){
		int i=hitwindow();
		if(i>=0&&windows[i].pid>0&&(windows[i].mousemode&1)&&my>=windows[i].y+TBAR){
			struct window*q=windows+i;
			int steps=e.wheel>0?e.wheel:-e.wheel;if(steps>4)steps=4;
			for(int k=0;k<steps;k++)sendmouse(q,e.wheel>0?64:65,0);
			buttons=now;return;
		}
		if(i>=0&&windows[i].pid>0){
			struct window*q=windows+i;
			int next=clamp(q->scroll+e.wheel*3,0,maxscroll(q));
			if(next!=q->scroll){q->scroll=next;changed|=1u<<i;fullwindow|=1u<<i;}
		}
	}
	if(pressed&&state==S_IDLE){
		int i=hitwindow();
		int x=i>=0?mx-windows[i].x:0,y=i>=0?my-windows[i].y:0;
		int edges=0;
		if(i>=0){
			if(x<EDGE)edges|=1;
			if(x>=windows[i].w-EDGE)edges|=2;
			if(y>=windows[i].h-EDGE)edges|=8;
		}
		if(i>=0&&windows[i].pid>0&&(windows[i].mousemode&1)&&my>=windows[i].y+TBAR&&!edges){
			selectwin(i);
			struct window*q=windows+i;
			fwdwin=i;fwdbuttons|=pressed;
			if(pressed&1)sendmouse(q,0,0);
			if(pressed&4)sendmouse(q,1,0);
			if(pressed&2)sendmouse(q,2,0);
			buttons=now;return;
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
			}
		}
		if(pressed&2){int i=hitwindow();if(i>=0)selectwin(i);openmenu();}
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
	put(fd,"usage: wm [--defaults] [-r 640x480|1024x768|1280x720|1920x1080] [-s auto|1|2|3] [-w NAME|#RRGGBB|/path.ppm]\n");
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
	else if(eq(k,"wallpaper")){if(setwall(v)<0)return -1;}
	else if(eq(k,"wallpaper.scale")){
		int n=eq(v,"stretch")?0:eq(v,"fit")?1:eq(v,"fill")?2:eq(v,"center")?3:eq(v,"tile")?4:-1;
		if(n<0)return -1;wallmode=n;
	}
	else if(eq(k,"color.background")){if(rgb(v,palette.rgb[0])<0)return -1;}
	else if(eq(k,"color.text")){if(rgb(v,palette.rgb[1])<0)return -1;}
	else if(eq(k,"color.active")){if(rgb(v,palette.rgb[2])<0)return -1;}
	else if(eq(k,"color.border")){if(rgb(v,palette.rgb[3])<0)return -1;}
	else if(eq(k,"gap")||eq(k,"master")||eq(k,"layout")||eq(k,"float.application"))return 0;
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
		}else if(eq(av[i],"-w")&&i+1<ac){
			if(setwall(av[++i])<0)return -1;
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
	if(loadwall()<0){put(2,"wm: invalid or unreadable wallpaper (P6/MXW1)\n");return 2;}
	history=sbrk(WINDOWS*HISTORY*COLS);
	if(history==(void*)-1){put(2,"wm: insufficient memory for history\n");return 1;}
	historyattr=sbrk(WINDOWS*HISTORY*COLS);
	if(historyattr==(void*)-1){put(2,"wm: insufficient memory for history\n");return 1;}
	if(allocframe()<0){put(2,"wm: insufficient memory for selected resolution\n");return 1;}
	int kb=open("/dev/kbd",RD),ms=open("/dev/mouse",RD),fb=open("/dev/fb",WR);
	if(kb<0||ms<0||fb<0){if(fb>=0)close(fb);put(2,"wm: display or input unavailable\n");return 1;}
	struct fbconfig mode={(uint)W,(uint)H,0};
	if(write(fb,&mode,sizeof(mode))!=sizeof(mode)){close(fb);put(2,"wm: display rejected selected resolution\n");return 1;}
	if(palettechanged&&write(fb,&palette,sizeof(palette))!=sizeof(palette)){close(fb);put(2,"wm: palette rejected\n");return 1;}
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
			if(focus>=0){struct window*q=windows+focus;if(q->pid<=0)continue;
				if(k==3&&!q->rawmode&&S(JOBCTL,JOB_INTERRUPT,q->pid,0)>0){q->khead=q->ktail;continue;}
				if((k==KEY_PGUP||k==KEY_PGDN)&&!q->rawmode){
					int page=rows(q)-1;if(page<1)page=1;
					int next=clamp(q->scroll+(k==KEY_PGUP?page:-page),0,maxscroll(q));
					if(next!=q->scroll){q->scroll=next;changed|=1u<<focus;fullwindow|=1u<<focus;}
					continue;
				}
				if(q->scroll){q->scroll=0;changed|=1u<<focus;fullwindow|=1u<<focus;}enqueue(q,k);
			}
		}
		for(int i=0;i<WINDOWS;i++)if(windows[i].pid>0)flush(windows+i);
		for(int i=0;i<WINDOWS;i++){struct window*q=windows+i;if(q->pid<=0)continue;
			if(S(READY,q->output,RD,0)>0){char buf[512];int n=read(q->output,buf,sizeof(buf));if(n<=0)retire(i,1);else{for(int j=0;j<n;j++){
				int row=q->row;output(q,buf[j]);if(row!=q->row||buf[j]==12)fullwindow|=1u<<i;
			}
			if(!q->hidden)changed|=1u<<i;}}}
		if(running&&reloadpending)reloadconfig();
		for(int i=0;i<WINDOWS;i++)if(windows[i].pid>0&&windows[i].sizepending){send_size(windows+i);windows[i].sizepending=0;}
		if(running&&(dirty||changed||pointerdirty||region))draw(fb);
		if(running)S(SLEEP,1,0,0);
	}
	while(count)retire(order[count-1],1);
	close(fb);if(failed){put(2,"wm: framebuffer failed\n");return 1;}return 0;
}
