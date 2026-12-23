#include "u.h"
#include "../font/unicode.h"
static int W,H,scale,COLS;
static struct fbinfo screen;
static int termfont=1,termw=8,termh=18,inkw=8,inkh=16;
static uchar imported[95*24*2];
static int uifont=3,uiw=8,uih=16,termexplicit,uiexplicit;
static uchar uiimported[95*24*2];
static const uchar *termbits=imported,*uibits=uiimported;
extern uchar _binary_build_consolefont_start[];
extern uchar _binary_build_unicodefont_start[];
extern uchar _binary_build_font_start[];
extern uchar _binary_build_gallant_start[];
#define U(n) ((n)*scale)
#define TS(n) ((n)*(termscale?termscale:scale))
#define CW TS(termw)
#define CH TS(termh)
#define TBAR U(uih+4)
#define FRAME 2
#define EDGE U(3)
#define WINDOWS 8
#define HISTORY 128
#define KEYQ 128
#define BLACK 0
#define WHITE 7
#define ACTIVE 2
#define BORDER 3
#define SBAR U(8)
#define TEXTX (FRAME+SBAR+U(2))
#define FRAME_BYTES (W*H)
#define BLANK ' '
#define UNDERLINE (1u<<26)
#define BOLD (1u<<27)
#define INVERSE (1u<<28)
#define WIDE (1u<<29)
#define RIGHT (1u<<30)
#define SNARF 8192
#define IMAGES 16
#define IMAGE_MAGIC 0x31474d49u
#define CUBE 32
#define MENU_MAX (WINDOWS+5)
static int termscale;
static uchar *pixels;
static struct {int l,t,r,b;} clip;
static uchar cube[216];
static uint *history[WINDOWS];
static const char *notice;
struct rect {int x,y,w,h;};
struct image {char path[48];int row,col,skip,rows;};
struct window {
	int x,y,w,h,pid,input,output,hidden;
	int col,row,scroll,firstrow,bottom;
	int khead,ktail;
	int first,total,selected,autoscroll,paste;
	struct pos {int row,col;} anchor,extent;
	mxutf8 utf8;
	int escstate,csin,csihave,csival,csiparam[2],csiprivate;
	int mousemode,rawmode,sizereport,sizepending;
	char keys[KEYQ];
	ushort length[HISTORY];
	uchar soft[HISTORY];
	uint *lines,attr;
	char name[16];
	int imagecount,osclen;
	char osc[80];
	struct image images[IMAGES];
};
static struct window windows[WINDOWS];
static int order[WINDOWS],count,focus=-1,mx,my,buttons;
static int fwdwin=-1,fwdbuttons;
static int dirty=1,running=1,failed;
static int state;
enum { S_IDLE,S_MENU,S_TEXTMENU,S_NEW,S_PICK,S_RESIZEBAND,S_MOVEDRAG,S_RESIZEDRAG,S_SELECT,S_SCROLL };
enum { OP_NEW,OP_RESIZE,OP_MOVE,OP_DELETE,OP_HIDE };
static int menux,menuy,menuw,menuh,menurow,menucount,menuhover,menusel[MENU_MAX];
static char menutext[MENU_MAX][20];
static struct rect opstart,rubber;
static int opwin,opx,opy,opedges,rubberon,rubberstarted,pickop,dragbutton;
static char snarf[SNARF];
static int snarflen;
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
static uint *line(struct window*q,int row){return q->lines+(row%HISTORY)*COLS;}
static int oldest(struct window*q){return q->firstrow;}

static void fill(int x,int y,int w,int h,int color){
	int right=clamp(x+w,clip.l,clip.r),bottom=clamp(y+h,clip.t,clip.b);
	int left=clamp(x,clip.l,clip.r);if(right<=left)return;
	y=clamp(y,clip.t,clip.b);if(y>=bottom)return;
	for(;y<bottom;y++){
		uchar *dst=pixels+y*W+left;uint n=right-left;
		for(uint i=0;i<n;i++)dst[i]=color;
	}
}
static void outline(int x,int y,int w,int h,int color){
	fill(x,y,w,1,color);fill(x,y+h-1,w,1,color);
	fill(x,y,1,h,color);fill(x+w-1,y,1,h,color);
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
		if(!uifont&&c>=32&&c<=126){
			for(int j=0;j<7;j++){uchar bits=_binary_build_font_start[(c-32)*16+1+2*j]<<1;bitmaprow(x,y+j*scale,&bits,5,color,scale);}
		}
		else if(uifont==3&&c>=32&&c<=126){
			for(int j=0;j<16;j++)bitmaprow(x,y+j*scale,_binary_build_consolefont_start+(c-32)*16+j,8,color,scale);
		}
		else if(c>=32&&c<=126){
			for(int j=0;j<uih;j++){
				const uchar *p=uibits+((c-32)*uih+j)*2;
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
		const uchar *p=termfont==1?_binary_build_consolefont_start+(c-32)*16+j:termbits+((c-32)*inkh+j)*2;
		bitmaprow(x,y+j*mag,p,inkw,color,mag);
	}
}
static void termcell(int x,int y,uint cell,int inverse){
	uint cp=cell&0x1fffff;
	int mag=termscale?termscale:scale,color=inverse?WHITE:BLACK;
	if(inverse)fill(x,y,CW,CH,BLACK);
	if(cell&UNDERLINE)fill(x,y+(termh-2)*mag,CW,mag,color);
	if(cp<128){
		termglyph(x,y,cp,color);
		if(cell&BOLD)termglyph(x+mag,y,cp,color);
		return;
	}
	const struct mxuglyph *g=mx_unicode_find(_binary_build_unicodefont_start,cp);
	int half=!!(cell&RIGHT);
	if(g&&termfont==4){
		const uchar *p=termbits+(95+(g-mxu_entry(_binary_build_unicodefont_start,0))*2+half)*inkh*2;
		for(int j=0;j<inkh;j++)bitmaprow(x,y+j*mag,p+j*2,inkw,color,mag);
		return;
	}
	for(int j=0;j<16;j++){
		uchar bits;
		if(g)bits=g->bits[j*2+half];
		else if(!j||j==15)bits=0xff;
		else bits=(half?0:0x80)|((cell&WIDE)&&!half?0:1);
		bitmaprow(x,y+j*mag,&bits,8,color,mag);
	}
}
static int fontselect(const char *s){
	int n=eq(s,"bunix")?0:eq(s,"console")?1:eq(s,"terminal")||eq(s,"dos")?2:eq(s,"fixedsys")||eq(s,"notepad")?3:eq(s,"gallant")?4:-1;
	if(n<0)return -1;
	termfont=n;termbits=n==4?_binary_build_gallant_start:imported;
	if(n==0){termw=8;termh=16;inkw=5;inkh=7;}
	else if(n==4){termw=inkw=12;termh=inkh=22;}
	else {termw=8;termh=18;inkw=8;inkh=16;}
	return 0;
}
static int readexact(int f,void *buf,int n){
	int used=0,r;while(used<n&&(r=read(f,(char*)buf+used,n-used))>0)used+=r;
	return used==n?0:-1;
}
static int loadui(void){
	if(!uifont||uifont>2)return 0;
	const char *path=uifont==1?"/usr/share/fonts/terminal.mxf":"/usr/share/fonts/fixedsys.mxf";
	int f=open(path,RD);if(f<0)return -1;
	uchar h[6],extra;int rc=-1;
	if(readexact(f,h,6)==0&&h[0]=='M'&&h[1]=='X'&&h[2]=='F'&&h[3]=='1'&&h[4]>=1&&h[4]<=9&&h[5]>=1&&h[5]<=16&&
	   readexact(f,uiimported,95*h[5]*2)==0&&read(f,&extra,1)==0){uiw=h[4];uih=h[5];rc=0;}
	close(f);return rc;
}
static int loadfont(void){
	if(termfont<2||termfont==4)return 0;
	const char *path=termfont==2?"/usr/share/fonts/terminal.mxf":"/usr/share/fonts/fixedsys.mxf";
	int f=open(path,RD);if(f<0)return -1;
	uchar h[6],extra;int rc=-1;
	if(readexact(f,h,6)==0&&h[0]=='M'&&h[1]=='X'&&h[2]=='F'&&h[3]=='1'&&h[4]>=1&&h[4]<=16&&h[5]>=1&&h[5]<=24&&
	   readexact(f,imported,95*h[5]*2)==0&&read(f,&extra,1)==0){
		inkw=h[4];inkh=h[5];termw=inkw;termh=inkh+2;rc=0;
	}
	close(f);return rc;
}
static int cols(struct window*q){return clamp((q->w-TEXTX-FRAME-U(2))/CW,1,COLS);}
static int rows(struct window*q){return clamp((q->h-TBAR-FRAME-U(2))/CH,0,H/CH);}
static int minw(void){return TEXTX+FRAME+U(6)+CW;}
static int minh(void){return TBAR+FRAME+CH+U(2);}
static void title(char*s,int i){
	const char*p=windows[i].name;while(*p)*s++=*p++;*s++=' ';*s++='1'+i;*s=0;
}
static int rowcells(struct window*q,int row){
	int n=q->length[row%HISTORY];
	return row==q->row&&q->col>=n?q->col+1:n;
}
static int chunks(struct window*q,int row){
	int n=rowcells(q,row),c=cols(q);
	return n?(n+c-1)/c:1;
}
static int visualrows(struct window*q){
	int n=0;for(int r=oldest(q);r<=q->bottom;r++)n+=chunks(q,r);return n;
}
static int maxscroll(struct window*q){int n=visualrows(q)-rows(q);return n>0?n:0;}

static int before(struct pos a,struct pos b){return a.row<b.row||(a.row==b.row&&a.col<b.col);}
static void selection(struct window*q,struct pos*lo,struct pos*hi){
	int swap=before(q->extent,q->anchor);
	*lo=swap?q->extent:q->anchor;*hi=swap?q->anchor:q->extent;
}
static int selectedcell(struct window*q,int row,int col){
	struct pos lo,hi,at={row,col};
	if(!q->selected)return 0;
	selection(q,&lo,&hi);
	return !before(at,lo)&&before(at,hi);
}
static struct pos locate(struct window*q){
	int c=cols(q),nr=rows(q),k=0;
	int want=q->first+clamp((my-q->y-TBAR-U(1))/CH,0,nr?nr-1:0);
	int col=clamp((mx-q->x-TEXTX+CW/2)/CW,0,c);
	for(int row=oldest(q);row<=q->bottom;row++){
		int n=chunks(q,row);
		if(want<k+n){int at=(want-k)*c+col,len=q->length[row%HISTORY];return (struct pos){row,at<len?at:len};}
		k+=n;
	}
	return (struct pos){q->bottom,q->length[q->bottom%HISTORY]};
}
static void scrollbar(struct window*q){
	int x=q->x+FRAME,y=q->y+TBAR,h=q->h-TBAR-FRAME,nr=rows(q);
	fill(x,y,SBAR-1,h,BORDER);
	int top=q->total?q->first*h/q->total:0,size=q->total>nr?nr*h/q->total:h;
	if(size<U(3))size=U(3);
	if(top+size>h)top=h-size;
	fill(x,y+top,SBAR-1,size,WHITE);
	fill(x+SBAR-1,y,1,h,BORDER);
}
static void drawimage(struct window*q,struct image*m,int y){
	static uchar row[2048];
	struct {uint magic;ushort w,h;} head;
	int mag=termscale?termscale:scale,x=q->x+TEXTX+m->col*CW;
	int fd=open(m->path,RD);
	if(fd<0)return;
	if(read(fd,&head,sizeof(head))==sizeof(head)&&head.magic==IMAGE_MAGIC&&head.w<=sizeof(row)&&m->skip<head.h&&
	   S(LSEEK,fd,sizeof(head)+m->skip*head.w,0)>=0){
		int wide=clamp((q->x+q->w-FRAME-x)/mag,0,head.w),high=clamp(m->rows,0,head.h-m->skip);
		high=clamp(high,0,(q->y+q->h-FRAME-y)/mag);
		for(int j=0;j<high&&read(fd,row,head.w)==head.w;j++)
			for(int i=0;i<wide;i++)if(row[i]<sizeof(cube))fill(x+i*mag,y+j*mag,mag,mag,cube[row[i]]);
	}
	close(fd);
}
static void frame(int i){
	struct window*q=windows+i;int x=q->x,y=q->y,w=q->w,h=q->h;
	int active=i==focus;
	fill(x,y,w,h,WHITE);
	outline(x,y,w,h,BORDER);
	if(active){
		outline(x+1,y+1,w-2,h-2,BORDER);
		fill(x+2,y+2,w-4,TBAR-2,ACTIVE);
	}else fill(x+1,y+TBAR-1,w-2,1,BORDER);
	char label[24];title(label,i);
	label[clamp((w-2*FRAME-4)/U(uiw),0,(int)sizeof(label)-1)]=0;
	text(x+FRAME+2,y+2,label,active?WHITE:BLACK);
	int c=cols(q),nr=rows(q),total=visualrows(q),k=0;
	q->scroll=clamp(q->scroll,0,total>nr?total-nr:0);
	q->total=total;q->first=total-q->scroll>nr?total-q->scroll-nr:0;
	scrollbar(q);
	for(int row=oldest(q);row<=q->bottom&&k<q->first+nr;row++){
		int n=chunks(q,row),len=q->length[row%HISTORY];
		for(int part=0;part<n;part++,k++){
			if(k<q->first||k>=q->first+nr)continue;
			int py=y+TBAR+U(1)+(k-q->first)*CH;
			for(int j=0,at=part*c;j<c&&at<len;j++,at++){
				uint cell=line(q,row)[at];
				termcell(x+TEXTX+j*CW,py,cell,!!(cell&INVERSE)!=selectedcell(q,row,at));
			}
			if(active&&row==q->row&&q->col/c==part)
				fill(x+TEXTX+q->col%c*CW,py+TS(termh-2),TS(inkw),TS(1),BLACK);
			for(int j=0;!part&&j<q->imagecount;j++)if(q->images[j].row==row)drawimage(q,q->images+j,py);
		}
	}
}

static uint changed;
static int pointerdirty,region,rl,rt,rr,rb;
static struct fbupdate update;
static void damage(int x,int y,int w,int h){
	if(w<=0||h<=0)return;
	if(update.count==1&&update.rect[0].w==(uint)W&&update.rect[0].h==(uint)H)return;
	if((w==W&&h==H)||update.count==FB_DAMAGE_MAX){update.count=1;update.rect[0]=(struct fbrect){0,0,W,H};return;}
	update.rect[update.count++]=(struct fbrect){x,y,w,h};
}
static void expose(int x,int y,int w,int h){
	int r=clamp(x+w,0,W),b=clamp(y+h,0,H);
	x=clamp(x,0,W);y=clamp(y,0,H);
	if(x>=r||y>=b)return;
	if(!region){rl=x;rt=y;rr=r;rb=b;region=1;return;}
	if(x<rl)rl=x;
	if(y<rt)rt=y;
	if(r>rr)rr=r;
	if(b>rb)rb=b;
}
static void exposewin(struct window*q){expose(q->x,q->y,q->w,q->h);}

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
	case S_PICK:return 4;
	case S_MOVEDRAG:return 2;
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
static const char *target[CURSOR_H]={
	"....#####.......",
	"..##..#..##.....",
	".#....#....#....",
	".#....#....#....",
	"#.....#.....#...",
	"#...........#...",
	"####..#..####...",
	"#...........#...",
	"#.....#.....#...",
	".#....#....#....",
	".#....#....#....",
	"..##..#..##.....",
	"....#####.......",
	"................",
	"................",
	"................"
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
	if(st==1||st==4){artdraw(cx,cy,st==1?cross:target,CURSOR_H,CURSOR_W);return;}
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
static int wallpaper=-1;
static int wallcolor(void){return wallpaper<0?WHITE:8+wallpaper;}
static char wallpath[192];
static uchar *wallimage;
static int wallw,wallh,wallmode;
static int wallleft,walltop,walldw,walldh;
static ushort *wallx,*wally;
static struct fbpalette palette={FB_PALETTE_MAGIC,{
	[WHITE]={255,255,255},[8]={0,0,0},{36,36,36},{48,60,72},{16,28,56},
	{16,56,56},{24,48,32},{64,24,36},{100,88,68}
}};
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
	return 0;
}
static int setwall(const char *s){
	if(eq(s,"none")||eq(s,"white")){wallpaper=-1;wallpath[0]=0;return 0;}
	if(*s=='/'){
		if(len(s)>=(int)sizeof(wallpath))return -1;
		for(int i=0;(wallpath[i]=s[i]);i++);
		return 0;
	}
	if(*s=='#'||len(s)==6){
		if(rgb(s,palette.rgb[16])==0){wallpaper=8;wallpath[0]=0;return 0;}
	}
	for(int i=0;i<8;i++)if(eq(s,wallnames[i])){wallpaper=i;wallpath[0]=0;return 0;}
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
	if(!wallimage)return;
	for(int i=0;i<W;i++)wallx[i]=i*wallw/W;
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
	return 0;
}
static int wallfinish(int f){
	char extra;
	if(read(f,&extra,1)!=0)return -1;
	return 0;
}
static void colorcube(int custom){
	for(int i=0;i<216;i++){
		int want[3]={i/36*51,i/6%6*51,i%6*51},best=0x7fffffff;
		cube[i]=CUBE+i;
		for(int j=CUBE;custom&&j<256;j++){
			int d=0;
			for(int k=0;k<3;k++){int e=palette.rgb[j][k]-want[k];d+=e*e;}
			if(d<best){best=d;cube[i]=j;}
		}
		if(!custom)for(int k=0;k<3;k++)palette.rgb[CUBE+i][k]=want[k];
	}
}
static int loadwall(void){
	if(!wallpath[0])return 0;
	struct stat st;
	if(stat(wallpath,&st)<0||st.type!=REG||st.size>131072)return -1;
	int f=open(wallpath,RD);
	if(f<0)return -1;
	char s[16];int sep;uchar row[960];
	if(ppmword(f,s,sizeof(s))<0)goto bad;
	if(eq(s,"MXW1")){int rc=loadindexed(f);close(f);if(!rc)colorcube(1);return rc;}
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
	if(!wallimage){fill(x,y,w,h,wallcolor());return;}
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

static void menuadd(const char *s,int sel){
	int n=0;while(s[n]&&n<19){menutext[menucount][n]=s[n];n++;}
	menutext[menucount][n]=0;menusel[menucount++]=sel;
}
static void menuopen(int next){
	int maxw=0;
	for(int i=0;i<menucount;i++)if(textw(menutext[i])>maxw)maxw=textw(menutext[i]);
	menurow=U(uih+4);
	menuw=maxw+U(10);
	menuh=menucount*menurow+U(2);
	menux=clamp(mx,0,W>menuw?W-menuw:0);
	menuy=clamp(my,0,H>menuh?H-menuh:0);
	menuhover=-1;
	state=next;dirty=1;
}
static void openmenu(void){
	static const char *const ops[]={"New","Resize","Move","Delete","Hide"};
	menucount=0;
	for(int i=0;i<5;i++)menuadd(ops[i],-1);
	for(int z=0;z<count&&menucount<MENU_MAX;z++){
		int i=order[z];if(!windows[i].hidden||windows[i].pid<=0)continue;
		char label[24];title(label,i);menuadd(label,i);
	}
	menuopen(S_MENU);
}
static void opentextmenu(int i){
	menucount=0;
	menuadd("snarf",i);menuadd("paste",i);menuadd("send",i);
	menuadd(windows[i].autoscroll?"noscroll":"scroll",i);
	menuopen(S_TEXTMENU);
}
static void closemenu(void){state=S_IDLE;menuhover=-1;dirty=1;}
static void overlay(void){
	if(state==S_MENU||state==S_TEXTMENU){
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
static void draw(int fb){
	update.count=0;update.pixels=(uint)(unsigned long)pixels;
	if(dirty)expose(0,0,W,H);
	for(int i=0;i<WINDOWS;i++)if((changed&(1u<<i))&&windows[i].pid>0&&!windows[i].hidden)exposewin(windows+i);
	restorecursor();
	if(region){
		clip.l=rl;clip.t=rt;clip.r=rr;clip.b=rb;
		background(rl,rt,rr-rl,rb-rt);
		int ids[WINDOWS],n=paintorder(ids);
		for(int z=0;z<n;z++){
			struct window*q=windows+ids[z];
			if(q->x<rr&&q->x+q->w>rl&&q->y<rb&&q->y+q->h>rt)frame(ids[z]);
		}
		overlay();
		if(notice){int y=H-U(uih)-U(4);fill(0,y,W,U(uih)+U(4),WHITE);outline(0,y,W,U(uih)+U(4),BLACK);text(U(4),y+U(2),notice,BLACK);}
		damage(rl,rt,rr-rl,rb-rt);
	}
	savecursor();
	if(update.count&&write(fb,&update,sizeof(update))!=sizeof(update)){running=0;failed=1;notice="wm: frame write failed";}
	dirty=changed=pointerdirty=region=0;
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
	if(count==WINDOWS)return failterm("wm: window limit");
	int i=0;while(i<WINDOWS&&windows[i].pid>0)i++;if(i==WINDOWS)return failterm("wm: window limit");
	if(pixels){if(sbrk(-FRAME_BYTES)==(void*)-1)return failterm("wm: frame release failed");pixels=0;}
	int a[2],b[2],p=-1;
	if(!history[i]){uint*h=sbrk(HISTORY*COLS*sizeof(uint));if(h==(void*)-1)goto done;history[i]=h;}
	if(S(PIPE,a,0,0)<0)goto done;
	if(S(PIPE,b,0,0)<0){close(a[0]);close(a[1]);goto done;}
	p=fork();
	if(!p){
		if(dup(a[0],0)<0||dup(b[1],1)<0||dup(b[1],2)<0)exit(126);
		for(int j=3;j<32;j++)close(j);
		if(S(JOBCTL,JOB_REGISTER,0,0)<0)exit(126);
		if(launchbuf[0]){char*args[]={launchbuf,0};exec(launchbuf,args,env);}
		else {char*args[]={"sh","-i",0};exec("/bin/sh",args,env);}
		put(2,"wm: exec failed\n");exit(127);
	}
	close(a[0]);close(b[1]);
	if(p<0){close(a[1]);close(b[0]);goto done;}
	r=fitrect(r);
	struct window*q=windows+i;*q=(struct window){.pid=p,.input=a[1],.output=b[0],.x=r.x,.y=r.y,.w=r.w,.h=r.h,.lines=history[i],.paste=-1};
	const char *base=launchbuf[0]?launchbuf:"sh";
	for(const char *c=base;*c;c++)if(*c=='/')base=c+1;
	for(int j=0;j<(int)sizeof(q->name)-1&&(q->name[j]=base[j]);j++);
	order[count++]=i;
	selectwin(i);
	done:
	if(allocframe()<0){running=0;failed=1;notice="wm: frame allocation failed";return -1;}
	if(p<0)return failterm("wm: no memory, pipe or process for a window");
	notice=0;return 0;
}
static void cascaderect(struct rect*r){
	static int cascade;
	int w=W*3/5*termw/8,h=H*3/5*termh/18;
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
static void emptyrow(struct window*q,int row){q->length[row%HISTORY]=0;q->soft[row%HISTORY]=0;}
static void nextrow(struct window*q){
	emptyrow(q,++q->bottom);
	if(q->bottom-q->firstrow>=HISTORY)q->firstrow=q->bottom-HISTORY+1;
	if(q->anchor.row<q->firstrow)q->anchor=(struct pos){q->firstrow,0};
	if(q->extent.row<q->firstrow)q->extent=(struct pos){q->firstrow,0};
	if(!before(q->anchor,q->extent)&&!before(q->extent,q->anchor))q->selected=0;
	if(q->autoscroll)q->scroll=0;
	else if(q->scroll)q->scroll++;
}
static void newline(struct window*q){
	if(q->bottom>=0x40000000){
		int shift=q->bottom-(HISTORY+q->bottom%HISTORY);
		q->row-=shift;q->bottom-=shift;q->firstrow-=shift;q->selected=0;
	}
	if(q->row==q->bottom)nextrow(q);
	q->row++;q->col=0;
}
static void clearscreen(struct window*q){
	for(int i=0;i<HISTORY;i++)emptyrow(q,i);
	q->row=q->col=q->firstrow=q->bottom=q->scroll=q->selected=0;
	q->anchor=q->extent=(struct pos){0,0};
	q->imagecount=0;
}
static int csiarg(struct window*q,int i,int dflt){int v=i<q->csin?q->csiparam[i]:-1;return v>0?v:dflt;}
static int screentop(struct window*q){
	int top=q->bottom-rows(q)+1;
	return top>q->firstrow?top:q->firstrow;
}
static int termrow(struct window*q,int r){
	int top=screentop(q),nr=rows(q);
	r=top+clamp(r,0,nr?nr-1:0);
	while(q->bottom<r)nextrow(q);
	return r;
}
static void erase(struct window*q,int row,int from,int to){
	int slot=row%HISTORY;
	if(to>=q->length[slot]){if(from<q->length[slot])q->length[slot]=from;return;}
	for(int i=from;i<to;i++)line(q,row)[i]=BLANK;
}
static void putcell(struct window*q,uint cell){
	int slot=q->row%HISTORY;
	uint *cells=line(q,q->row);
	while(q->length[slot]<q->col)cells[q->length[slot]++]=BLANK;
	cells[q->col++]=cell|q->attr;
	if(q->col>q->length[slot])q->length[slot]=q->col;
}
static void send_size(struct window*q);
static void report(struct window*q,int kind,int a,int b);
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
	int mode=q->csin>0&&q->csiparam[0]>=0?q->csiparam[0]:0,last=cols(q)-1,at=q->row-screentop(q);
	switch(f){
	case 'H':case 'f':q->row=termrow(q,csiarg(q,0,1)-1);q->col=clamp(csiarg(q,1,1)-1,0,last);break;
	case 'J':
		if(mode==2){clearscreen(q);break;}
		if(mode==1)for(int r=screentop(q);r<q->row;r++)emptyrow(q,r);
		else for(int r=q->row+1;r<=q->bottom;r++)emptyrow(q,r);
		__attribute__((fallthrough));
	case 'K':erase(q,q->row,mode?0:q->col,mode==1?q->col+1:COLS);break;
	case 'A':q->row=termrow(q,at-csiarg(q,0,1));break;
	case 'B':q->row=termrow(q,at+csiarg(q,0,1));break;
	case 'C':q->col=clamp(q->col+csiarg(q,0,1),0,last);break;
	case 'D':q->col=clamp(q->col-csiarg(q,0,1),0,last);break;
	case 'G':q->col=clamp(csiarg(q,0,1)-1,0,last);break;
	case 'd':q->row=termrow(q,csiarg(q,0,1)-1);break;
	case 'm':
		if(q->csin==0){q->attr=0;break;}
		for(int i=0;i<q->csin;i++){
			int v=q->csiparam[i];
			if(v<=0)q->attr=0;
			else if(v==1)q->attr|=BOLD;
			else if(v==4)q->attr|=UNDERLINE;
			else if(v==7)q->attr|=INVERSE;
			else if(v==22)q->attr&=~BOLD;
			else if(v==24)q->attr&=~UNDERLINE;
			else if(v==27)q->attr&=~INVERSE;
		}
		break;
	case 't':
		if(csiarg(q,0,0)==18){q->sizereport=1;send_size(q);}
		else if(csiarg(q,0,0)==16)report(q,6,termh,termw);
		break;
	default:break;
	}
}
static int oscnumber(char **p){
	int n=0;
	while(**p>='0'&&**p<='9'&&n<100000)n=n*10+*(*p)++-'0';
	if(**p==';')(*p)++;
	return n;
}
static void osc(struct window*q){
	char *p=q->osc+6;
	q->osc[q->osclen]=0;
	if(eq(q->osc,"noimage")){q->imagecount=0;return;}
	if(!starts(q->osc,"image;")||q->imagecount==IMAGES)return;
	struct image *m=q->images+q->imagecount;
	m->row=q->row;m->col=q->col;m->skip=oscnumber(&p);m->rows=oscnumber(&p);
	if(*p!='/'||len(p)>=(int)sizeof(m->path))return;
	for(int i=0;(m->path[i]=p[i]);i++);
	q->imagecount++;
}
static void output(struct window*q,uchar c){
	if(q->escstate==3){
		if(c==7||c==27){if(c==7)osc(q);q->escstate=c==27;return;}
		if(q->osclen<(int)sizeof(q->osc)-1)q->osc[q->osclen++]=c;
		else q->escstate=0;
		return;
	}
	if(q->escstate==1){
		if(c==']'){q->escstate=3;q->osclen=0;return;}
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
	uint cp;
	int r=mxutf8_feed(&q->utf8,c,&cp);
	if(r==MXU_REPROCESS)r=mxutf8_feed(&q->utf8,c,&cp);
	if(r!=MXU_DONE)return;
	switch(cp){
	case 27:q->escstate=1;return;
	case '\n':newline(q);return;
	case '\r':q->col=0;return;
	case 8:
		if(q->col)q->col--;
		else if(q->row>oldest(q)){q->row--;q->col=q->length[q->row%HISTORY];}
		return;
	case '\t':{int n=8-q->col%8;while(n--&&q->col<cols(q))putcell(q,BLANK);return;}
	case 12:clearscreen(q);return;
	}
	if(cp<32||cp==127)return;
	int width=mx_cpwidth(cp);
	if(!width)return;
	if(q->col+width>cols(q)){q->soft[q->row%HISTORY]=1;newline(q);}
	putcell(q,width==2?cp|WIDE:cp);
	if(width==2&&cols(q)>1)putcell(q,cp|WIDE|RIGHT);
}
static void enqueue(struct window*q,uchar c){
	int next=(q->ktail+1)%KEYQ;if(next==q->khead){notice="wm: input queue full";dirty=1;return;}q->keys[q->ktail]=c;q->ktail=next;
}
static void snarfcp(uint cp){
	char b[4];int n=0;
	if(cp<0x80)b[n++]=cp;
	else{
		if(cp<0x800)b[n++]=0xc0|cp>>6;
		else{
			if(cp<0x10000)b[n++]=0xe0|cp>>12;
			else{b[n++]=0xf0|cp>>18;b[n++]=0x80|(cp>>12&63);}
			b[n++]=0x80|(cp>>6&63);
		}
		b[n++]=0x80|(cp&63);
	}
	if(snarflen+n>SNARF){notice="wm: snarf buffer full";return;}
	for(int i=0;i<n;i++)snarf[snarflen++]=b[i];
}
static void snarfselection(struct window*q){
	struct pos lo,hi;
	if(!q->selected)return;
	for(int i=0;i<WINDOWS;i++)windows[i].paste=-1;
	selection(q,&lo,&hi);snarflen=0;
	for(int row=lo.row;row<=hi.row;row++){
		int end=row==hi.row?hi.col:q->length[row%HISTORY];
		for(int col=row==lo.row?lo.col:0;col<end;col++){
			uint cell=line(q,row)[col];
			if(!(cell&RIGHT))snarfcp(cell&0x1fffff);
		}
		if(row<hi.row&&!q->soft[row%HISTORY])snarfcp('\n');
	}
}
static void textaction(int item,int i){
	struct window*q=windows+i;
	if(q->pid<=0)return;
	if(item==0)snarfselection(q);
	else if(item==3)q->autoscroll^=1;
	else{
		if(item==2){
			snarfselection(q);
			if(snarflen&&snarf[snarflen-1]!='\n')snarfcp('\n');
		}
		q->scroll=0;q->paste=snarflen?0:-1;
	}
	dirty=1;
}
static void report(struct window*q,int kind,int a,int b){
	char s[40]="\033[";int n=2;
	n+=fmtint(s+n,kind);s[n++]=';';
	n+=fmtint(s+n,a);s[n++]=';';
	n+=fmtint(s+n,b);s[n++]='t';
	for(int k=0;k<n;k++)enqueue(q,(uchar)s[k]);
}
static void send_size(struct window*q){report(q,8,rows(q),cols(q));}
static void mousecell(struct window*q,int *x,int *y){
	int ox=mx-(q->x+TEXTX),oy=my-(q->y+TBAR+U(1));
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
	while(q->paste>=0&&(q->ktail+1)%KEYQ!=q->khead){
		enqueue(q,snarf[q->paste++]);
		if(q->paste==snarflen)q->paste=-1;
	}
	while(q->khead!=q->ktail&&S(READY,q->input,WR,0)>0){
		int n=q->ktail>q->khead?q->ktail-q->khead:KEYQ-q->khead;
		int sent=write(q->input,q->keys+q->khead,n);
		if(sent<=0){q->khead=q->ktail;break;}q->khead=(q->khead+sent)%KEYQ;
	}
}
static void retire(int i,int terminate){
	if(i<0||i>=WINDOWS)return;
	struct window*q=windows+i;
	int at=-1;for(int z=0;z<count;z++)if(order[z]==i)at=z;
	if(at<0)return;
	if(q->pid>0){int rc=0;if(terminate)S(JOBCTL,JOB_CLOSE,q->pid,0);if(wait(q->pid,&rc)>0&&(rc==126||rc==127))notice="wm: shell startup failed";q->pid=0;}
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
	exposewin(q);
	q->x=x;q->y=y;
	exposewin(q);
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
	exposewin(q);
	q->x=x;q->y=y;q->w=w;q->h=h;
	exposewin(q);
	if(q->sizereport)q->sizepending=1;
}
static struct rect geometry(int i){return (struct rect){windows[i].x,windows[i].y,windows[i].w,windows[i].h};}
static void setgeometry(struct window*q,struct rect r){
	q->x=r.x;q->y=r.y;q->w=r.w;q->h=r.h;
	if(q->sizereport)q->sizepending=1;
	dirty=1;
}
static void cancelop(void){
	if(state==S_MOVEDRAG||state==S_RESIZEDRAG)setgeometry(windows+opwin,opstart);
	rubberon=0;state=S_IDLE;dirty=1;
}
static void menuaction(int item){
	if(item<=OP_NEW){state=S_NEW;rubberstarted=rubberon=0;}
	else if(item<=OP_HIDE){state=S_PICK;pickop=item;opwin=-1;}
	else restorewin(menusel[item]);
}
static void choose(void){
	int item=menuhover,text=state==S_TEXTMENU;
	closemenu();
	if(item<0)return;
	if(text)textaction(item,menusel[item]);
	else menuaction(item);
}
static void menupress(int button,int next,int i){
	if(next==S_TEXTMENU)opentextmenu(i);
	else openmenu();
	dragbutton=button;
}
static void startdrag(int i,int button,int next){
	opwin=i;opstart=geometry(i);opx=mx;opy=my;dragbutton=button;state=next;
}
static void scrollto(struct window*q,int next){
	next=clamp(next,0,maxscroll(q));
	if(next!=q->scroll){q->scroll=next;exposewin(q);}
}
static void scrolldrag(struct window*q){
	int h=q->h-TBAR-FRAME,at=clamp(my-q->y-TBAR,0,h);
	scrollto(q,q->total-rows(q)-at*q->total/h);
}
static void sweep(int pressed,int now,int moved){
	if(pressed&&(rubberstarted||!(pressed&3))){cancelop();return;}
	if(pressed){dragbutton=pressed&1?1:2;opx=mx;opy=my;rubberstarted=rubberon=1;moved=1;}
	if(!rubberstarted)return;
	if(moved){
		rubber=(struct rect){opx<mx?opx:mx,opy<my?opy:my,(opx<mx?mx-opx:opx-mx)+1,(opy<my?my-opy:opy-my)+1};
		dirty=1;
	}
	if(now&dragbutton)return;
	int next=state,valid=rubber.w>=minw()&&rubber.h>=minh();
	state=S_IDLE;rubberon=0;dirty=1;
	if(!valid)return;
	if(next==S_NEW)newterm(rubber);
	else{setgeometry(windows+opwin,rubber);selectwin(opwin);}
}
static void pick(int pressed,int released){
	if(pressed){
		opwin=pressed&3?hitwindow():-1;
		if(opwin<0)cancelop();
		else if(pickop==OP_MOVE){selectwin(opwin);startdrag(opwin,pressed&1?1:2,S_MOVEDRAG);}
		return;
	}
	if(!released||opwin<0)return;
	if(hitwindow()!=opwin){cancelop();return;}
	state=S_IDLE;dirty=1;
	if(pickop==OP_DELETE)retire(opwin,1);
	else if(pickop==OP_HIDE)hidewin(opwin);
	else{state=S_RESIZEBAND;rubberstarted=rubberon=0;}
}
static void presswindow(int i,int pressed){
	struct window*q=windows+i;
	int x=mx-q->x,y=my-q->y,edges=0,current=i==focus;
	if(x<EDGE)edges|=1;
	if(x>=q->w-EDGE)edges|=2;
	if(y<EDGE)edges|=4;
	if(y>=q->h-EDGE)edges|=8;
	if(edges&&(pressed&2)){selectwin(i);startdrag(i,2,S_MOVEDRAG);return;}
	if(edges){
		selectwin(i);opedges=edges;startdrag(i,pressed&1?1:4,S_RESIZEDRAG);return;
	}
	if(y<TBAR){
		if(pressed&1){selectwin(i);startdrag(i,1,S_MOVEDRAG);}
		else if(pressed&2)menupress(2,S_MENU,0);
		return;
	}
	if((q->mousemode&1)&&x>=TEXTX){
		selectwin(i);
		fwdwin=i;fwdbuttons|=pressed;
		if(pressed&1)sendmouse(q,0,0);
		if(pressed&4)sendmouse(q,1,0);
		if(pressed&2)sendmouse(q,2,0);
		return;
	}
	if(x<FRAME+SBAR){
		selectwin(i);
		int lines=clamp((y-TBAR)/CH,1,rows(q));
		if(pressed&4){opwin=i;dragbutton=4;state=S_SCROLL;scrolldrag(q);}
		else scrollto(q,q->scroll+(pressed&1?lines:-lines));
		return;
	}
	if(pressed&2){menupress(2,S_MENU,0);return;}
	if(pressed&4){selectwin(i);menupress(4,S_TEXTMENU,i);return;}
	selectwin(i);
	if(current){
		q->anchor=q->extent=locate(q);q->selected=0;
		opwin=i;dragbutton=1;state=S_SELECT;
	}
}
static void mouse(struct mouse_event e){
	int ox=mx,oy=my;
	mx=clamp(mx+e.dx,0,W-1);my=clamp(my+e.dy,0,H-1);
	int now=e.buttons&7,pressed=now&~buttons,released=buttons&~now,moved=mx!=ox||my!=oy;
	int steps=e.wheel>0?e.wheel:-e.wheel,wheel=e.wheel>0?64:65;
	if(steps>4)steps=4;
	buttons=now;
	if(moved)pointerdirty=1;
	if(fwdwin>=0){
		struct window*q=windows+fwdwin;
		for(int k=0;k<steps;k++)sendmouse(q,wheel,0);
		int r=released&fwdbuttons;
		if(r&1)sendmouse(q,0,1);
		if(r&4)sendmouse(q,1,1);
		if(r&2)sendmouse(q,2,1);
		fwdbuttons&=~released;
		if(fwdbuttons&&moved)sendmouse(q,32+(fwdbuttons&1?0:fwdbuttons&4?1:2),0);
		if(!fwdbuttons)fwdwin=-1;
		return;
	}
	struct window*q=windows+opwin;
	switch(state){
	case S_IDLE:{
		int i=hitwindow();
		if(steps&&i>=0){
			if((windows[i].mousemode&1)&&my>=windows[i].y+TBAR)for(int k=0;k<steps;k++)sendmouse(windows+i,wheel,0);
			else scrollto(windows+i,windows[i].scroll+e.wheel*3);
		}
		if(!pressed)break;
		if(i>=0)presswindow(i,pressed);
		else if(pressed&2)menupress(2,S_MENU,0);
		break;}
	case S_MENU:case S_TEXTMENU:
		if(pressed&&dragbutton){closemenu();break;}
		if(pressed)dragbutton=pressed;
		if((now|released)&dragbutton){
			int inside=mx>=menux&&mx<menux+menuw&&my>=menuy+U(1)&&my<menuy+menuh-U(1);
			int hover=inside?(my-menuy-U(1))/menurow:-1;
			if(hover!=menuhover){menuhover=hover;expose(menux,menuy,menuw,menuh);}
		}
		if(released&dragbutton)choose();
		break;
	case S_NEW:case S_RESIZEBAND:sweep(pressed,now,moved);break;
	case S_PICK:pick(pressed,released);break;
	case S_MOVEDRAG:case S_RESIZEDRAG:
		if(pressed&~dragbutton){cancelop();break;}
		if(state==S_MOVEDRAG){
			int x=clamp(opstart.x+mx-opx,0,W-q->w),y=clamp(opstart.y+my-opy,0,H-q->h);
			moverect(opwin,x-q->x,y-q->y);
		}else if(moved){resizewin(opwin,mx-opx,my-opy,opedges);opx=mx;opy=my;}
		if(!(now&dragbutton))state=S_IDLE;
		break;
	case S_SELECT:{
		struct pos at=locate(q);
		if(at.row!=q->extent.row||at.col!=q->extent.col){
			q->extent=at;q->selected=before(at,q->anchor)||before(q->anchor,at);exposewin(q);
		}
		if(pressed&4){snarfselection(q);menupress(4,S_TEXTMENU,opwin);break;}
		if(!(now&1))state=S_IDLE;
		break;}
	case S_SCROLL:
		scrolldrag(q);
		if(!(now&4))state=S_IDLE;
		break;
	}
}

static void keymenu(int k){
	if(state==S_MENU||state==S_TEXTMENU){
		if(k==KEY_UP||k==KEY_DOWN){
			menuhover=menuhover<0?(k==KEY_DOWN?0:menucount-1):(menuhover+(k==KEY_DOWN?1:menucount-1))%menucount;
			dirty=1;
		}else if(k=='\n')choose();
		else if(k==27)closemenu();
		return;
	}
	if(k==27)cancelop();
}
static void nudge(int dir,int resize){
	static const signed char dx[]={0,0,-1,1},dy[]={-1,1,0,0};
	if(focus<0)return;
	if(resize)resizewin(focus,U(12)*dx[dir],U(12)*dy[dir],2|8);
	else moverect(focus,U(12)*dx[dir],U(12)*dy[dir]);
}
static void bindingaction(struct binding *b){
	switch(b->action){
	case BA_TERM:{struct rect r;cascaderect(&r);newterm(r);break;}
	case BA_CLOSE:retire(focus,1);break;
	case BA_HIDE:hidewin(focus);break;
	case BA_NEXT:cycle(1);break;
	case BA_PREV:cycle(-1);break;
	case BA_MENU:menupress(0,S_MENU,0);break;
	case BA_UP:case BA_DOWN:case BA_LEFT:case BA_RIGHT:nudge(b->action-BA_UP,0);break;
	case BA_RUP:case BA_RDOWN:case BA_RLEFT:case BA_RRIGHT:nudge(b->action-BA_RUP,1);break;
	case BA_RELOAD:reloadpending=1;break;
	case BA_QUIT:running=0;break;
	case BA_LAUNCH:newapp(b->program);break;
	}
}
static int shortcut(uchar k){
	for(int i=0;i<BIND_COUNT;i++)if(bindings[i].key==k&&bindings[i].action){bindingaction(bindings+i);return 1;}
	if(k>=KEY_WM_BIND_BASE&&k<KEY_WM_BIND_BASE+74)return 1;
	if(k>=KEY_WM_UP&&k<=KEY_WM_RIGHT){nudge(k-KEY_WM_UP,0);return 1;}
	if(k>=KEY_WM_RESIZE_UP&&k<=KEY_WM_RESIZE_RIGHT){nudge(k-KEY_WM_RESIZE_UP,1);return 1;}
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
	put(fd,"usage: wm [--defaults] [-r auto|WIDTHxHEIGHT] [-s auto|1|2|3] [-w NAME|#RRGGBB|/path.ppm]\n");
}
static int parsemode(const char *s){
	int v[2]={0,0};
	if(eq(s,"auto")){W=H=0;return 0;}
	for(int i=0;i<2;i++){
		const char *p=s;
		while(*p>='0'&&*p<='9'&&v[i]<10000)v[i]=v[i]*10+*p++-'0';
		if(p==s||*p!=(i?0:'x'))return -1;
		s=p+1;
	}
	if(v[0]<320||v[1]<200||v[0]>9999||v[1]>9999)return -1;
	W=v[0];H=v[1];return 0;
}
static int parsescale(const char *s){
	int n=integer(s);
	if(eq(s,"auto")){scale=0;return 0;}
	if(n<1||n>3)return -1;
	scale=n;return 0;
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
		int n=eq(v,"bunix")?0:eq(v,"terminal")?1:eq(v,"fixedsys")?2:(eq(v,"sony")||eq(v,"console"))?3:eq(v,"gallant")?4:-1;
		if(n<0)return -1;uifont=n;uiw=n==4?12:n==3?8:6;uih=n==4?22:n==3?16:7;uiexplicit=1;
		uibits=n==4?_binary_build_gallant_start:uiimported;
	}
	else if(eq(k,"font.terminal.scale")){
		if(eq(v,"auto"))termscale=0;else{int n=integer(v);if(n<1||n>3)return -1;termscale=n;}
	}
	else if(eq(k,"resolution"))return parsemode(v);
	else if(eq(k,"scale"))return parsescale(v);
	else if(eq(k,"startup")){
		if(v[0]!='/'||len(v)>=sizeof(startupapp))return -1;
		for(int i=0;(startupapp[i]=v[i]);i++);
	}
	else if(eq(k,"wallpaper")){if(setwall(v)<0)return -1;}
	else if(eq(k,"wallpaper.scale")){
		int n=eq(v,"stretch")?0:eq(v,"fit")?1:eq(v,"fill")?2:eq(v,"center")?3:eq(v,"tile")?4:-1;
		if(n<0)return -1;wallmode=n;
	}
	else if(eq(k,"color.background"))return rgb(v,palette.rgb[WHITE]);
	else if(eq(k,"color.text"))return rgb(v,palette.rgb[BLACK]);
	else if(eq(k,"color.active"))return rgb(v,palette.rgb[ACTIVE]);
	else if(eq(k,"color.border"))return rgb(v,palette.rgb[BORDER]);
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
	for(int i=1;i<ac;i+=2){
		if(i+1==ac)return -1;
		const char *v=av[i+1];
		if((eq(av[i],"-r")?parsemode(v):eq(av[i],"-s")?parsescale(v):eq(av[i],"-w")?setwall(v):-1)<0)return -1;
	}
	return 0;
}
static int layout(void){
	if(!W){
		W=screen.width;H=screen.height;
		if(sbrk(2*W*H)==(void*)-1){W=640;H=480;}
		else sbrk(-2*W*H);
	}
	if(!scale)scale=W>=3840?3:W>=2560?2:1;
	if(W/scale<320||H/scale<200)return -1;
	COLS=W/CW;mx=W/2;my=H/2;return 0;
}
static int fail(int fb,const char *s){
	while(count)retire(order[count-1],1);
	if(fb>=0)close(fb);
	put(2,"wm: ");put(2,s);put(2,"\n");return 1;
}
static void await(int kb,int ms){
	struct mxpollfd fd[2+2*WINDOWS]={{kb,MPOLLIN,0},{ms,MPOLLIN,0}};
	int n=2;
	for(int i=0;i<WINDOWS;i++){
		struct window*q=windows+i;
		if(q->pid<=0)continue;
		fd[n++]=(struct mxpollfd){q->output,MPOLLIN,0};
		if(n<16&&(q->khead!=q->ktail||q->paste>=0))fd[n++]=(struct mxpollfd){q->input,MPOLLOUT,0};
	}
	S(POLL,fd,n,1000);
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
	int kb=open("/dev/kbd",RD),ms=open("/dev/mouse",RD),fb=open("/dev/fb",RW);
	if(kb<0||ms<0||fb<0)return fail(fb,"display or input unavailable");
	if(read(fb,&screen,sizeof(screen))!=sizeof(screen))return fail(fb,"display size unavailable");
	if(layout()<0)return fail(fb,"scale too large for this resolution");
	colorcube(0);
	if(loadwall()<0)return fail(fb,"invalid or unreadable wallpaper (P6/MXW1)");
	wallx=sbrk((W+H)*sizeof(ushort));
	if(wallx==(void*)-1)return fail(fb,"insufficient memory for wallpaper");
	wally=wallx+W;
	wallgeometry();
	if(allocframe()<0)return fail(fb,"insufficient memory for selected resolution");
	struct fbconfig mode={(uint)W,(uint)H,0};
	if(write(fb,&mode,sizeof(mode))!=sizeof(mode))return fail(fb,"display rejected selected resolution");
	if(write(fb,&palette,sizeof(palette))!=sizeof(palette))return fail(fb,"palette rejected");
	struct rect first;cascaderect(&first);
	if((startupapp[0]?newapp(startupapp):newterm(first))<0)return fail(fb,"terminal unavailable");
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
			if(focus>=0){struct window*q=windows+focus;
				if(k==3&&!q->rawmode&&S(JOBCTL,JOB_INTERRUPT,q->pid,0)>0){q->khead=q->ktail;q->paste=-1;continue;}
				if((k==KEY_PGUP||k==KEY_PGDN)&&!q->rawmode){
					int page=rows(q)-1;if(page<1)page=1;
					scrollto(q,q->scroll+(k==KEY_PGUP?page:-page));
					continue;
				}
				scrollto(q,0);enqueue(q,k);
			}
		}
		for(int i=0;i<WINDOWS;i++)if(windows[i].pid>0)flush(windows+i);
		for(int i=0;i<WINDOWS;i++){struct window*q=windows+i;
			if(q->pid<=0||S(READY,q->output,RD,0)<=0)continue;
			char buf[4096];int n=read(q->output,buf,sizeof(buf));
			if(n<=0){retire(i,1);continue;}
			for(int j=0;j<n;j++)output(q,buf[j]);
			changed|=1u<<i;
		}
		if(running&&reloadpending)reloadconfig();
		for(int i=0;i<WINDOWS;i++)if(windows[i].pid>0&&windows[i].sizepending){send_size(windows+i);windows[i].sizepending=0;}
		if(running&&(dirty||changed||pointerdirty||region))draw(fb);
		if(running)await(kb,ms);
	}
	if(failed)return fail(fb,"framebuffer failed");
	while(count)retire(order[count-1],1);
	close(fb);return 0;
}
