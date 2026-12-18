#include "u.h"
#include "../font/unicode.h"
static int W=640,H=480,scale=0,COLS=106;
/* UI remains Bunix; terminal metrics are independent of the UI. */
static int termfont=1,termw=8,termh=18,inkw=8,inkh=16;
static uchar imported[95*24*2];
static int uifont,uiw=6,uih=7,termexplicit,uiexplicit;
static uchar uiimported[95*24*2];
extern uchar _binary_build_consolefont_start[];
extern uchar _binary_build_unicodefont_start[];
#define U(n) ((n)*scale)
#define BAR U(uih+9)
#define TBAR U(uih+5)
#define MENU_ROW U(uih+9)
#define GAP U(gap)
static int termscale; /* 0 inherits UI scale until startup resolves it. */
#define TS(n) ((n)*(termscale?termscale:scale))
#define CW TS(termw)
#define CH TS(termh)
#define MENU_W U(uiw*12+10)
#define MENU_H (4*MENU_ROW-U(1))
#define WINDOWS 4
#define HISTORY 64
#define KEYQ 128
#define BLACK 0
#define TEXT 1
#define TITLE_ACTIVE 2
#define BORDER 3
#define FOCUS_BORDER 4
#define TITLE_INACTIVE 5
#define WHITE 7
#define FRAME_BYTES (W*H)
static uchar *pixels;
static char *history;
static const char *notice;
extern uchar _binary_build_font_start[];
struct rect {int x,y,w,h;};
struct window {
	int x,y,w,h,pid,input,output,hidden,col,row,scroll,firstrow,bottom;
	int khead,ktail;
 int fx,fy,fw,fh,floating,zrank,kind;
 struct rect slot;
	int paintrow,paintfirst,painttotal;
	int escstate,csin,csihave,csival,csiparam[2],csiprivate;
	char keys[KEYQ];
	ushort length[HISTORY];
	char *lines;
};
static struct window windows[WINDOWS];
static int order[WINDOWS],count,focus=-1,mx,my,buttons,zoom=-1;
static int menu,menux,menuy,dirty=1,running=1,failed;
static int wallpaper,gap=2,ratio=55,gridlayout;
static int weights[3]={1000,1000,1000};
static int layoutlocked,phase;
static uint lasttick;
static int drag=-1,dragmode,dragx,dragy,dragdx,dragdy;
#define BIND_COUNT 96
struct binding {uchar key,action,explicit;char program[128];};
enum {BA_NONE,BA_TERM,BA_CLOSE,BA_MIN,BA_MAX,BA_NEXT,BA_PREV,BA_FLOAT,BA_UP,BA_DOWN,BA_LEFT,BA_RIGHT,BA_RUP,BA_RDOWN,BA_RLEFT,BA_RRIGHT,BA_LAUNCH,BA_RETILE,BA_RELOAD};
static struct binding bindings[BIND_COUNT];
static char launchpath[128],startupapp[128],floatapp[128];
static int reloadpending,reloading;
static int starts(const char *s,const char *p){while(*p)if(*s++!=*p++)return 0;return 1;}
static int minw(void){return U(uifont?uiw*6+42:68);}
static int minh(void){int h=CH+U(4);return TBAR+(h>U(24)?h:U(24));}
static void canceldrag(void){drag=-1;dragdx=dragdy=0;}

static const char *wallnames[]={"black","graphite","slate","navy","teal","forest","wine","sand"};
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
/* Bounded P6 reader: comments and whitespace before tokens, one LF/space separator after
 * maxval, and no trailing raster bytes. */
static int ppmword(int fd,char *s,int cap){
 char c;int n=0;
 for(;;){if(read(fd,&c,1)!=1)return -1;
  if(c=='#'){do{if(read(fd,&c,1)!=1)return -1;}while(c!='\n');continue;}
  if(!pnmspace(c))break;
 }
 do{if(n==cap-1)return -1;s[n++]=c;if(read(fd,&c,1)!=1)return -1;}while(!pnmspace(c));
 s[n]=0;return (uchar)c;
}
static void wallgeometry(void){
 int dh=H-BAR;wallleft=walltop=0;walldw=W;walldh=dh;
 if(wallmode==1||wallmode==2){
  int wide=W*wallh>dh*wallw;
  if((wallmode==1&&wide)||(wallmode==2&&!wide))walldw=dh*wallw/wallh;
  else walldh=W*wallh/wallw;
 }else if(wallmode==3){walldw=wallw;walldh=wallh;}
 if(walldw<1)walldw=1;if(walldh<1)walldh=1;
 wallleft=(W-walldw)/2;walltop=(dh-walldh)/2;
 if(wallmode){
  for(int i=0;i<W;i++)wallx[i]=wallmode==4?i%wallw:
   (i<wallleft||i>=wallleft+walldw)?65535:(i-wallleft)*wallw/walldw;
  for(int i=0;i<dh;i++)wally[i]=wallmode==4?i%wallh:
   (i<walltop||i>=walltop+walldh)?65535:(i-walltop)*wallh/walldh;
 }
}
/* MXW1: little-endian width/height, 224 RGB palette entries, LZ packets.
 * Literal: 0..127 => 1..128 indices. Match: 128..255 => 3..130
 * indices, followed by a little-endian nonzero backward distance. */
struct wallreader {int fd,pos,end;uchar buf[512];};
static int wallbyte(struct wallreader *r){
 if(r->pos==r->end){r->end=read(r->fd,r->buf,sizeof(r->buf));r->pos=0;if(r->end<=0){r->end=0;return -1;}}
 return r->buf[r->pos++];
}
static int walldecode(struct wallreader *r,uchar *dst,int size){
 int at=0;
 while(at<size){int t=wallbyte(r);if(t<0)return -1;
  if(t<128){int n=t+1;if(n>size-at)return -1;
   while(n--){int c=wallbyte(r);if(c<0||c>=224)return -1;dst[at++]=(uchar)(c+32);}
  }else{int lo=wallbyte(r),hi=wallbyte(r),n=(t&127)+3;
   if(lo<0||hi<0)return -1;int distance=lo+256*hi;
   if(!distance||distance>at||n>size-at)return -1;
   while(n--){dst[at]=dst[at-distance];at++;}
  }
 }
 /* A trailing byte is invalid. Distinguish read error from EOF. */
 if(r->pos!=r->end)return -1;
 uchar extra;return read(r->fd,&extra,1)==0?0:-1;
}
static int loadindexed(int f){
 struct wallreader r={.fd=f};int a=wallbyte(&r),b=wallbyte(&r),c=wallbyte(&r),d=wallbyte(&r);
 if(a<0||b<0||c<0||d<0)return -1;
 wallw=a+256*b;wallh=c+256*d;
 if(wallw<1||wallh<1||wallw>960||wallh>720||wallw*wallh>691200)return -1;
 for(int i=32;i<256;i++)for(int j=0;j<3;j++){int k=wallbyte(&r);if(k<0)return -1;palette.rgb[i][j]=k;}
 wallimage=sbrk(wallw*wallh);if(wallimage==(void*)-1){wallimage=0;return -1;}
 if(walldecode(&r,wallimage,wallw*wallh)<0){sbrk(-wallw*wallh);wallimage=0;return -1;}
 for(int i=0;i<W;i++)wallx[i]=i*wallw/W;
 wallgeometry();palettechanged=1;return 0;
}
static int loadwall(void){
 if(!wallpath[0])return 0;
 struct stat st;if(stat(wallpath,&st)<0||st.type!=REG||st.size>131072)return -1;
 int f=open(wallpath,RD);if(f<0)return -1;
 char s[16];int sep;uchar row[960];
 if(ppmword(f,s,sizeof(s))<0)goto bad;
 if(eq(s,"MXW1")){int rc=loadindexed(f);close(f);return rc;}
 if(!eq(s,"P6"))goto bad;
 if(ppmword(f,s,sizeof(s))<0)goto bad;
 wallw=integer(s);
 if(ppmword(f,s,sizeof(s))<0)goto bad;
 wallh=integer(s);
 if(wallw<1||wallw>320||wallh<1||wallh>320||wallw*wallh>43200)goto bad;
 sep=ppmword(f,s,sizeof(s));if(sep<0||!eq(s,"255"))goto bad;
 /* Canonical P6 uses LF. Refuse CR rather than consuming a real pixel. */
 if(sep=='\r')goto bad;
 wallimage=sbrk(wallw*wallh);if(wallimage==(void*)-1){wallimage=0;goto bad;}
 for(int y=0;y<wallh;y++){
  int n=0,r;while(n<3*wallw&&(r=read(f,row+n,3*wallw-n))>0)n+=r;
  if(n!=3*wallw)goto bad;
  for(int x=0;x<wallw;x++){
   uchar *p=row+x*3;int a=(p[0]*5+127)/255,b=(p[1]*5+127)/255,c=(p[2]*5+127)/255;
   wallimage[y*wallw+x]=32+a*36+b*6+c;
  }
 }
 if(read(f,row,1)!=0)goto bad;
 close(f);
 for(int i=0;i<W;i++)wallx[i]=i*wallw/W;
 wallgeometry();
 for(int a=0;a<6;a++)for(int b=0;b<6;b++)for(int c=0;c<6;c++){
  uchar *p=palette.rgb[32+a*36+b*6+c];p[0]=a*51;p[1]=b*51;p[2]=c*51;
 }
 palettechanged=1;return 0;
 bad:close(f);if(wallimage){sbrk(-wallw*wallh);wallimage=0;}return -1;
}
static uint changed,fullwindow;static int pointerdirty,banked;
static int savedx,savedy,savedw,savedh,savedcursor;
static uchar under[16*24];
static int cursorscale=1,cursorexplicit;
static int clipon,cl,ct,cr,cb;
static int region,rl,rt,rr,rb;
static void invalidate(int x,int y,int w,int h){
 if(!region){rl=x;rt=y;rr=x+w;rb=y+h;region=1;}
 else{if(x<rl)rl=x;if(y<rt)rt=y;if(x+w>rr)rr=x+w;if(y+h>rb)rb=y+h;}
}
static void invalidatewin(struct window*q){invalidate(q->x,q->y,q->w,q->h);}
static void floatgeometry(struct window*q){if(q->x==q->fx&&q->y==q->fy&&q->w==q->fw&&q->h==q->fh)return;invalidatewin(q);q->x=q->fx;q->y=q->fy;q->w=q->fw;q->h=q->fh;invalidatewin(q);}

static struct fbupdate update;
static int clamp(int v,int lo,int hi){return v<lo?lo:v>hi?hi:v;}
static char *line(struct window*q,int row){return q->lines+(row%HISTORY)*COLS;}
static int tabwidth(void){return U(100)<W/6?U(100):W/6;}
static void fill(int x,int y,int w,int h,int color){
 int right=clamp(x+w,0,W),bottom=clamp(y+h,0,H);
  int left=clamp(x,0,W);if(right<=left)return;
 y=clamp(y,0,H);if(clipon){if(left<cl)left=cl;if(right>cr)right=cr;if(y<ct)y=ct;if(bottom>cb)bottom=cb;}if(y>=bottom||right<=left)return;
 if(left==0&&right==W){
  uchar *dst=pixels+y*W;uint n=(bottom-y)*W;
  for(uint i=0;i<n;i++)dst[i]=color;
  return;
 }
 for(;y<bottom;y++){
  uchar *dst=pixels+y*W+left;uint n=right-left;
  for(uint i=0;i<n;i++)dst[i]=color;
 }
}
static void background(int x,int y,int w,int h){
 if(!wallimage){fill(x,y,w,h,!wallpaper&&palettechanged?8:wallcolor());return;}
 int left=clamp(x,0,W),right=clamp(x+w,0,W),top=clamp(y,0,H-BAR),bottom=clamp(y+h,0,H-BAR);
 if(clipon){if(left<cl)left=cl;if(right>cr)right=cr;if(top<ct)top=ct;if(bottom>cb)bottom=cb;}
 for(int j=top;j<bottom;j++){
  uchar *d=pixels+j*W;
  if(!wallmode){const uchar *row=wallimage+(j*wallh/(H-BAR))*wallw;
   for(int i=left;i<right;i++)d[i]=row[wallx[i]];continue;}
  if(wally[j]==65535){for(int i=left;i<right;i++)d[i]=wallcolor();continue;}
  const uchar *row=wallimage+wally[j]*wallw;
  for(int i=left;i<right;i++)d[i]=wallx[i]==65535?wallcolor():row[wallx[i]];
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
   int py=y+j*scale+dy;if((uint)py>=(uint)H||(clipon&&(py<ct||py>=cb)))continue;
   uchar*d=pixels+py*W;
   for(int i=0;i<5;i++)if(bits&(64>>i)){
    int px=x+i*scale;for(int dx=0;dx<scale;dx++)if((uint)(px+dx)<(uint)W&&(!clipon||(px+dx>=cl&&px+dx<cr)))d[px+dx]=color;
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
  else if(c>=32&&c<=126){
   for(int j=0;j<uih;j++){
    const uchar *p=uiimported+((c-32)*uih+j)*2;
    bitmaprow(x,y+j*scale,p,uiw,color,scale);
   }
  }
  x+=U(uiw);
 }
}
static void termglyph(int x,int y,int c,int color){
 if(c<32||c>126)return;
 int mag=termscale?termscale:scale;
 for(int j=0;j<inkh;j++){
  const uchar *p=termfont==1?_binary_build_consolefont_start+(c-32)*16+j:imported+((c-32)*inkh+j)*2;
   bitmaprow(x,y+j*mag,p,inkw,color,mag);
 }
}
/* UTF-8 aware terminal rendering (console font mode): decode the byte
 * stream into code points and advance by display cells, drawing wide
 * glyphs from the shared atlas. Other terminal fonts advance cells
 * without drawing the glyph. Line storage stays byte-indexed, so
 * chunk wrapping remains byte-based (see chunks()). */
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
/* Byte offset covering the first `cells` display cells of b[0..n). */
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
 if(g){
  for(int j=0;j<16;j++)bitmaprow(x,y+j*mag,g->bits+j*2,g->cells*8,color,mag);
  return;
 }
 for(int j=0;j<16;j++){
  unsigned char rowb[2];
  if(cells==2){rowb[0]=(j==0||j==15)?0xff:0x80;rowb[1]=(j==0||j==15)?0xff:0x01;}
  else{rowb[0]=(j==0||j==15)?0xff:0x81;rowb[1]=0;}
  bitmaprow(x,y+j*mag,rowb,cells*8,color,mag);
 }
}
static void termrender(int x,int y,const char *row,int bstart,int bend,int c,int color){
 int cell=0;
 for(int i=bstart;i<bend;){
  uchar uc=(uchar)row[i];
  if(uc<128){if(cell<c)termglyph(x+cell*CW,y,uc,color);i++;cell++;continue;}
  unsigned cp;int w=term_decode(row,bend,i,&cp);int used=term_used(row,bend,i);
  if(used<1)used=1;
  if(w>0&&cell<c)termglyph_cp(x+cell*CW,y,cp,w,color);
  i+=used;cell+=w;
 }
}
static int fontselect(const char *s){
 /* bunix is a legacy terminal alias: the terminal no longer has its own
  * 5x7 font, so it selects the built-in console font like console does. */
 int n=eq(s,"console")||eq(s,"bunix")?1:eq(s,"terminal")||eq(s,"dos")?2:eq(s,"fixedsys")||eq(s,"notepad")?3:-1;
 if(n<0)return -1;
 termfont=n;termw=8;termh=18;inkw=8;inkh=16;return 0;
}
static int readexact(int f,void *buf,int n){
 int used=0,r;while(used<n&&(r=read(f,(char*)buf+used,n-used))>0)used+=r;
 return used==n?0:-1;
}
static int loadui(void){
 if(!uifont)return 0;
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
static int cols(struct window*q){return clamp((q->w-U(8))/CW,1,COLS);}
static int rows(struct window*q){return clamp((q->h-TBAR-U(4))/CH,0,H/CH);}
static void title(char*s,int i){
 const char*p=windows[i].kind==1?"orbit":windows[i].kind==2?"beacon":"msh ";
 while(*p)*s++=*p++;if(!windows[i].kind)*s++='1'+i;*s=0;
}
static void control(int x,int y,int kind,int fg){
 outline(x,y,U(10),U(9),fg);
 if(kind==0){fill(x+U(2),y+U(6),U(6),scale,fg);return;}
 if(kind==1){outline(x+U(2),y+U(2),U(6),U(5),fg);return;}
 for(int j=0;j<5;j++){fill(x+U(2+j),y+U(2+j),scale,scale,fg);fill(x+U(6-j),y+U(2+j),scale,scale,fg);}
}
static int oldest(struct window*q){return q->firstrow;}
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
static void segment(int x,int y,int x2,int y2,int ink){
 int dx=x2-x,dy=y2-y,sx=dx<0?-1:1,sy=dy<0?-1:1;
 if(dx<0)dx=-dx;if(dy<0)dy=-dy;int err=dx-dy;
 for(;;){fill(x,y,1,1,ink);if(x==x2&&y==y2)break;int e=2*err;
  if(e>-dy){err-=dy;x+=sx;}if(e<dx){err+=dx;y+=sy;}}
}
static const short sintab[32]={0,50,98,142,181,213,237,251,256,251,237,213,181,142,98,50,0,-50,-98,-142,-181,-213,-237,-251,-256,-251,-237,-213,-181,-142,-98,-50};
static struct rect toolrect(struct window*q){
 int h=q->h-TBAR-2*U(4),w=q->w-2*U(4),d=w<h?w:h;
 if(d>U(112))d=U(112);if(d<1)d=1;
 return (struct rect){q->x+(q->w-d)/2,q->y+TBAR+(q->h-TBAR-d)/2,d,d};
}
static void toolpaint(struct window*q){
 struct rect r=toolrect(q);int cx=r.x+r.w/2,cy=r.y+r.h/2,d=r.w/2-2;
 fill(r.x,r.y,r.w,r.h,BLACK);if(d<3)return;
 if(q->kind==1){
  int px[8],py[8],co=sintab[(phase+8)&31],si=sintab[phase&31];
  int ct=sintab[((phase/2)+8)&31],st=sintab[(phase/2)&31];
  for(int i=0;i<8;i++){
   int x=(i&1)?64:-64,y=(i&2)?64:-64,z=(i&4)?64:-64;
   int a=(x*co+z*si)/256,b=(z*co-x*si)/256;
   int v=(y*ct-b*st)/256,k=(b*ct+y*st)/256;
   px[i]=cx+a*d/(230+k);py[i]=cy+v*d/(230+k);
  }
  for(int i=0;i<8;i++)for(int j=1;j<=4;j*=2)if(!(i&j))segment(px[i],py[i],px[i|j],py[i|j],TEXT);
 }else{
  int n=d-1,dx=(mx-cx),dy=(my-cy);int ax=dx<0?-dx:dx,ay=dy<0?-dy:dy;
  int m=ax>ay?ax:ay;if(m<1)m=1;
  int ex=cx+dx*n/m,ey=cy+dy*n/m;
  outline(cx-d,cy-d,d*2+1,d*2+1,BORDER);
  segment(cx-d,cy,cx+d,cy,BORDER);segment(cx,cy-d,cx,cy+d,BORDER);
  segment(cx,cy,ex,ey,TEXT);outline(ex-1,ey-1,3,3,WHITE);
 }
}
static void frame(int i){
 struct window*q=windows+i;int x=q->x,y=q->y,w=q->w,h=q->h;
 int active=i==focus,titlebg=active?TITLE_ACTIVE:TITLE_INACTIVE,fg=active?BLACK:TEXT;
 if(palettechanged){const uchar *rgb=palette.rgb[titlebg];
  int lum=299*rgb[0]+587*rgb[1]+114*rgb[2];fg=lum>=128000?6:WHITE;
 }
 int border=active?FOCUS_BORDER:BORDER;
 fill(x,y,w,h,BLACK);outline(x,y,w,h,border);
 fill(x+1,y+1,w-2,TBAR-1,titlebg);
 char label[16];title(label,i);text(x+U(4),y+U(3),label,fg);
 control(x+w-U(38),y+U(2),1,fg);control(x+w-U(26),y+U(2),0,fg);control(x+w-U(14),y+U(2),2,fg);
 fill(x+1,y+TBAR,w-2,1,border);
 if(q->kind){toolpaint(q);return;}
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
   int py=y+TBAR+U(3)+(k-first)*CH;
   {char *lr=line(q,row);
    int bs=row_cellend(lr,len,part*c);
    int be=row_cellend(lr,len,(part+1)*c);
    termrender(x+U(4),py,lr,bs,be,c,TEXT);
    if(active&&!q->scroll&&row==q->row){
     int ccell=term_cells_of(lr,(q->col<len?q->col:len));
     if(ccell/c==part){
      int cc=ccell-part*c;
      if(cc>c)cc=c;
      fill(x+U(4)+cc*CW,py+TS(termh-2),TS(inkw),TS(1),TEXT);
     }
    }
   }
  }
 }
}
static int visible(int *ids){
 int n=0;for(int z=0;z<count;z++){int i=order[z];if(windows[i].pid&&!windows[i].hidden&&!windows[i].floating)ids[n++]=i;}return n;
}
static void fitfloat(struct window*q){
 int maxw=W-2*GAP,maxh=H-BAR-2*GAP;
 if(maxw<minw())maxw=minw();
 if(maxh<minh())maxh=minh();
 q->fw=clamp(q->fw,minw(),maxw);
 q->fh=clamp(q->fh,minh(),maxh);
 int maxx=W-GAP-q->fw,maxy=H-BAR-GAP-q->fh;
 if(maxx<GAP)maxx=GAP;
 if(maxy<GAP)maxy=GAP;
 q->fx=clamp(q->fx,GAP,maxx);q->fy=clamp(q->fy,GAP,maxy);
}
/* Tile order is independent of floating stacking order. */
static int paintorder(int *ids){
 int n=visible(ids),base=n;
 for(int z=0;z<count;z++){int i=order[z];struct window*q=windows+i;
  if(!q->pid||q->hidden||!q->floating)continue;
  int j=n;while(j>base&&windows[ids[j-1]].zrank>q->zrank){ids[j]=ids[j-1];j--;}
  ids[j]=i;n++;
 }return n;
}
/* Each window owns a reserved tile rectangle, even while floating. */
static int overlap(struct rect a,struct rect b){return a.w>0&&b.w>0&&a.h>0&&b.h>0&&a.x<b.x+b.w&&b.x<a.x+a.w&&a.y<b.y+b.h&&b.y<a.y+a.h;}
static int fits(struct rect a){return a.w>=minw()&&a.h>=minh()&&a.x>=GAP&&a.y>=GAP&&a.x+a.w<=W-GAP&&a.y+a.h<=H-BAR-GAP;}
static int clear_slot(int i,struct rect a){
 if(!fits(a))return 0;
 for(int j=0;j<WINDOWS;j++)if(j!=i&&windows[j].pid&&overlap(a,windows[j].slot))return 0;
 return 1;
}
static void tile(void){
 if(zoom>=0&&(!windows[zoom].pid||windows[zoom].hidden))zoom=-1;
 for(int j=0;j<count;j++){
  struct window*q=windows+order[j];if(!q->pid||q->hidden)continue;
  if(q->floating){fitfloat(q);q->x=q->fx;q->y=q->fy;q->w=q->fw;q->h=q->fh;}
  else {q->x=q->slot.x;q->y=q->slot.y;q->w=q->slot.w;q->h=q->slot.h;}
 }
 if(zoom>=0){struct window*q=windows+zoom;q->x=GAP;q->y=GAP;q->w=W-2*GAP;q->h=H-BAR-2*GAP;}
}
static void resettiles(void){
 int ids[WINDOWS],n=0;
 for(int z=0;z<count;z++){int i=order[z];if(windows[i].pid&&(layoutlocked||!windows[i].hidden))ids[n++]=i;else windows[i].slot=(struct rect){0};}
 int height=H-BAR-2*GAP,width=W-2*GAP;
 if(!n){tile();return;}
 if(n==1){windows[ids[0]].slot=(struct rect){GAP,GAP,width,height};tile();return;}
 if(gridlayout){
  int bands=(n+1)/2;
  for(int j=0;j<n;j++){
   int band=j/2,ncols=n-band*2>1?2:1;
   int cellw=width-(ncols-1)*GAP,cellh=height-(bands-1)*GAP,col=j%2;
   int x=col*cellw/ncols,y=band*cellh/bands;
   windows[ids[j]].slot=(struct rect){GAP+x+col*GAP,GAP+y+band*GAP,
    (col+1)*cellw/ncols-x,(band+1)*cellh/bands-y};
  }
  tile();return;
 }
 int master=clamp(width*ratio/100,minw(),width-GAP-minw()),stack=width-master-GAP;
 windows[ids[0]].slot=(struct rect){GAP,GAP,master,height};
 int usable=height-(n-2)*GAP,extra=usable-(n-1)*minh();if(extra<0)extra=0;
 int sum=0;for(int j=0;j<n-1;j++)sum+=weights[j];
 int acc=0,y=GAP;
 for(int j=1;j<n;j++){
  int a=extra*acc/sum;acc+=weights[j-1];int b=extra*acc/sum;
  int h=minh()+b-a;windows[ids[j]].slot=(struct rect){GAP+master+GAP,y,stack,h};y+=h+GAP;
 }
 tile();
}
/* Prefer empty space when a customized layout is in use; otherwise split
 * the largest reserved slot. Never silently reset a customized layout. */
static void place(int i){
 if(!layoutlocked){resettiles();return;}
 int xs[2*WINDOWS+2]={GAP,W-GAP},ys[2*WINDOWS+2]={GAP,H-BAR-GAP},nx=2,ny=2;
 for(int j=0;j<WINDOWS;j++)if(j!=i&&windows[j].pid&&windows[j].slot.w){
  struct rect a=windows[j].slot;xs[nx++]=a.x;xs[nx++]=a.x+a.w+GAP;ys[ny++]=a.y;ys[ny++]=a.y+a.h+GAP;
 }
 struct rect best={0};
 for(int a=0;a<nx;a++)for(int b=0;b<ny;b++)for(int c=0;c<nx;c++)for(int d=0;d<ny;d++){
  struct rect r={xs[a],ys[b],xs[c]-xs[a],ys[d]-ys[b]};
  if(xs[c]!=W-GAP)r.w-=GAP;if(ys[d]!=H-BAR-GAP)r.h-=GAP;
  if(r.w>0&&r.h>0&&r.w*r.h>best.w*best.h&&clear_slot(i,r))best=r;
 }
 if(!best.w){
  int jbest=-1,axis=0,area=0;
  for(int j=0;j<WINDOWS;j++)if(j!=i&&windows[j].pid){struct rect r=windows[j].slot;
   int a=r.w>=2*minw()+GAP,b=r.h>=2*minh()+GAP;
   if((a||b)&&r.w*r.h>area){jbest=j;area=r.w*r.h;axis=a&&(!b||r.w>=r.h);}}
  if(jbest>=0){struct rect*r=&windows[jbest].slot;best=*r;
   if(axis){r->w=(r->w-GAP)/2;best.x=r->x+r->w+GAP;best.w-=r->w+GAP;}
   else {r->h=(r->h-GAP)/2;best.y=r->y+r->h+GAP;best.h-=r->h+GAP;}
  }
 }
 windows[i].slot=best;
 if(!best.w){struct window*q=windows+i;q->floating=1;q->fx=GAP;q->fy=GAP;q->fw=W/2;q->fh=(H-BAR)/2;q->zrank=0;}
 tile();
}
static void slotgeometry(int i,struct rect r){
 struct window*q=windows+i;invalidatewin(q);q->slot=r;
 q->x=r.x;q->y=r.y;q->w=r.w;q->h=r.h;invalidatewin(q);
}
static int move_tile(int i,int dx,int dy){
 struct rect r=windows[i].slot;r.x+=dx;r.y+=dy;
 r.x=clamp(r.x,GAP,W-GAP-r.w);r.y=clamp(r.y,GAP,H-BAR-GAP-r.h);
 if(!clear_slot(i,r))return 0;
 if(r.x==windows[i].slot.x&&r.y==windows[i].slot.y)return 0;
 layoutlocked=1;slotgeometry(i,r);return 1;
}
/* Resize at the right/bottom shared edge; only directly adjacent tiles
 * are resized, no unrelated tile is repositioned. Reject collisions. */
static int resize_edge(int i,int delta,int vertical,int low){
 if(!delta)return 0;
 struct rect next[WINDOWS];for(int j=0;j<WINDOWS;j++)next[j]=windows[j].slot;
 struct rect a=next[i];int mask=1<<i;
 int edge=vertical?(low?a.y:a.y+a.h):(low?a.x:a.x+a.w);
 if(vertical){next[i].h+=delta;if(low)next[i].y-=delta;}
 else {next[i].w+=delta;if(low)next[i].x-=delta;}
 for(int j=0;j<WINDOWS;j++)if(j!=i&&windows[j].pid&&next[j].w){struct rect b=next[j];
  int near=vertical?(low?b.y+b.h:b.y):(low?b.x+b.w:b.x);
  int cross=vertical?(a.x<b.x+b.w&&b.x<a.x+a.w):(a.y<b.y+b.h&&b.y<a.y+a.h);
  if(near!=edge+(low?-GAP:GAP)||!cross)continue;
  /* Reserved floating/hidden slots are never moved by resizing a neighbor. */
  if(delta>0&&!windows[j].floating&&!windows[j].hidden){
   if(vertical){if(!low)next[j].y+=delta;next[j].h-=delta;}
   else{if(!low)next[j].x+=delta;next[j].w-=delta;}mask|=1<<j;
  }
 }
 for(int j=0;j<WINDOWS;j++)if(windows[j].pid&&next[j].w){
  if(!fits(next[j]))return 0;
  for(int k=0;k<j;k++)if(windows[k].pid&&overlap(next[j],next[k]))return 0;
 }
 layoutlocked=1;for(int j=0;j<WINDOWS;j++)if(mask&(1<<j))slotgeometry(j,next[j]);
 return 1;
}
static int resize_axis(int i,int delta,int vertical){
 return resize_edge(i,delta,vertical,0)||(delta>0&&resize_edge(i,delta,vertical,1));
}
static void raisewin(int i){
 int old=windows[i].zrank;
 for(int j=0;j<WINDOWS;j++)if(j!=i&&windows[j].floating&&windows[j].zrank>old)windows[j].zrank--;
 windows[i].zrank=WINDOWS;
}
static void togglefloat(void){
 if(focus<0)return;
 canceldrag();if(zoom>=0){zoom=-1;tile();}
 layoutlocked=1;struct window*q=windows+focus;
 if(!q->floating){
  if(!q->fw){q->fw=q->w<W*2/3?q->w:W*2/3;q->fh=q->h<(H-BAR)*2/3?q->h:(H-BAR)*2/3;
   q->fx=q->x+(q->w-q->fw)/2;q->fy=q->y+(q->h-q->fh)/2;}
  q->floating=1;q->zrank=0;raisewin(focus);
 }else {if(!q->slot.w){place(focus);if(!q->slot.w)return;}q->floating=0;q->zrank=0;}
 tile();dirty=1;
}
static void resizewin(int direction,int dx,int dy){
 (void)direction;if(focus<0||zoom>=0)return;
 struct window*q=windows+focus;
 if(q->floating){
  fitfloat(q);
  int maxw=W-GAP-q->fx,maxh=H-BAR-GAP-q->fy;
  if(maxw<minw())maxw=minw();
  if(maxh<minh())maxh=minh();
  q->fw=clamp(q->fw+dx,minw(),maxw);q->fh=clamp(q->fh+dy,minh(),maxh);
  fitfloat(q);floatgeometry(q);return;
 }
 /* Clamp each axis by backing down to the largest legal change. */
 while(dx&&!resize_axis(focus,dx,0))dx/=2;
 while(dy&&!resize_axis(focus,dy,1))dy/=2;
}
/* Pointer size is independent of the terminal glyph scale. */
#define CURSOR_W 8
#define CURSOR_H 12
static void cursor(void){
 static const char*shape[]={
  "W",
  "WK",
  "WKK",
  "WKKK",
  "WKKKK",
  "WKKKKK",
  "WKKKKKK",
  "WKKKWWWW",
  "WKWKKW",
  "WW WKKW",
  "W  WKKW",
  "    WW",0};
 for(int j=0;shape[j];j++)for(int i=0;shape[j][i];i++){
  if(shape[j][i]=='W'||shape[j][i]=='K'){
   int color=shape[j][i]=='W'?WHITE:(palettechanged?6:BLACK);
   fill(mx+i*cursorscale,my+j*cursorscale,cursorscale,cursorscale,color);
  }
 }
}
static void damage(int x,int y,int w,int h){
 if(w<=0||h<=0)return;
 if(update.count==1&&update.rect[0].w==(uint)W&&update.rect[0].h==(uint)H)return;
 if(update.count==FB_DAMAGE_MAX){update.count=1;update.rect[0]=(struct fbrect){0,0,W,H};return;}
 update.rect[update.count++]=(struct fbrect){x,y,w,h};
}
/* A typed character normally changes one logical line, not the entire tile.
 * Repaint just its visible wrapped rows if the viewport has not moved. */
static int redrawline(int i){
 struct window*q=windows+i;if(q->kind){struct rect r=toolrect(q);toolpaint(q);damage(r.x,r.y,r.w,r.h);return 1;}
 int nr=rows(q),c=cols(q),total=visualrows(q);
 if(!nr)return 0;
 int first=total-nr;if(first<0)first=0;
 if(q->row!=q->bottom)return 0;
 if(q->scroll||q->paintrow!=q->row||q->paintfirst!=first)return 0;
 int chunks_now=chunks(q,q->row),start=total-chunks_now;
 int lo=start>first?start:first,hi=total>q->painttotal?total:q->painttotal;
 if(hi>first+nr)hi=first+nr;
 if(hi<=lo)return 0;
 int x=q->x+1,y=q->y+TBAR+U(3)+(lo-first)*CH,w=q->w-2;
 int h=(hi-lo)*CH;
 fill(x,y,w,h,BLACK);
 int len=q->length[q->row%HISTORY];char *row=line(q,q->row);
 for(int k=lo;k<total&&k<hi;k++){
  int part=k-start,py=q->y+TBAR+U(3)+(k-first)*CH;
  int bs=row_cellend(row,len,part*c);
  int be=row_cellend(row,len,(part+1)*c);
  termrender(q->x+U(4),py,row,bs,be,c,TEXT);
  if(i==focus){
   int ccell=term_cells_of(row,(q->col<len?q->col:len));
   if(ccell/c==part){
    int cc=ccell-part*c;
    if(cc>c)cc=c;
    fill(q->x+U(4)+cc*CW,py+TS(termh-2),TS(inkw),TS(1),TEXT);
   }
  }
 }
 q->painttotal=total;damage(x,y,w,h);return 1;
}
static void restorecursor(void){
 if(!savedcursor)return;
 for(int j=0;j<savedh;j++)for(int i=0;i<savedw;i++)pixels[(savedy+j)*W+savedx+i]=under[j*savedw+i];
 damage(savedx,savedy,savedw,savedh);savedcursor=0;
}
static void savecursor(void){
 savedx=mx;savedy=my;savedw=clamp(CURSOR_W*cursorscale,0,W-mx);savedh=clamp(CURSOR_H*cursorscale,0,H-my);
 for(int j=0;j<savedh;j++)for(int i=0;i<savedw;i++)under[j*savedw+i]=pixels[(my+j)*W+mx+i];
 savedcursor=1;cursor();damage(savedx,savedy,savedw,savedh);
}
static void overlay(void){
 if(menu){fill(menux,menuy,MENU_W,MENU_H,BLACK);outline(menux,menuy,MENU_W,MENU_H,BORDER);
  text(menux+U(5),menuy+U(4),"terminal",TEXT);fill(menux+1,menuy+MENU_ROW-U(1),MENU_W-2,1,BORDER);
  text(menux+U(5),menuy+MENU_ROW+U(4),"console",TEXT);fill(menux+1,menuy+2*MENU_ROW-U(1),MENU_W-2,1,BORDER);
  text(menux+U(5),menuy+2*MENU_ROW+U(4),"retile",TEXT);fill(menux+1,menuy+3*MENU_ROW-U(1),MENU_W-2,1,BORDER);
  text(menux+U(5),menuy+3*MENU_ROW+U(4),"tile / float",TEXT);}
}
static void draw(int fb){
 update.count=0;update.pixels=(uint)pixels;
 if(dirty){
  savedcursor=0;
 background(0,0,W,H-BAR);fill(0,H-BAR,W,BAR,BLACK);
 tile();
 int ids[WINDOWS],n=paintorder(ids);for(int z=0;z<n;z++){int i=ids[z];if(zoom<0||zoom==i)frame(i);}
 for(int i=0;i<WINDOWS;i++)if(windows[i].pid&&windows[i].hidden){
  char label[16];title(label,i);int x=U(4)+tabwidth()*i,w=tabwidth()-U(4);
  fill(x,H-BAR+1,w,BAR-2,BLACK);
  outline(x,H-BAR,w,BAR,BORDER);text(x+U(6),H-BAR+U(4),label,TEXT);
 }
 overlay();
 if(notice){int x=4*tabwidth()+U(8);
  fill(x,H-BAR,W-x,BAR,BLACK);text(x+U(2),H-BAR+U(4),notice,TEXT);}
  savecursor();update.count=1;update.rect[0]=(struct fbrect){0,0,W,H};
 }else{
  restorecursor();
  if(region){
   fullwindow|=changed;
   cl=clamp(rl,0,W);ct=clamp(rt,0,H-BAR);cr=clamp(rr,0,W);cb=clamp(rb,0,H-BAR);
   clipon=1;background(cl,ct,cr-cl,cb-ct);
   int ids[WINDOWS],n=paintorder(ids);
   for(int z=0;z<n;z++){int i=ids[z];struct window*q=windows+i;
    if((zoom<0||zoom==i)&&q->x<cr&&q->x+q->w>cl&&q->y<cb&&q->y+q->h>ct)frame(i);
   }
   overlay();clipon=0;damage(cl,ct,cr-cl,cb-ct);
  }
  uint firstdamage=update.count;int ids[WINDOWS],n=paintorder(ids);
  for(int z=0;z<n;z++){
   int i=ids[z];struct window*q=windows+i;
   if(!q->pid||q->hidden||(zoom>=0&&zoom!=i))continue;
   /* Earlier damage may include the restored cursor or a clipped scene
    * already in correct z-order. Repainting an intersecting upper float is
    * conservative; skip unrelated floats rather than redrawing all of them. */
   int above=0;if(q->floating)for(uint j=firstdamage<update.count?firstdamage:(update.count==1&&update.rect[0].w==(uint)W&&update.rect[0].h==(uint)H?0:update.count);j<update.count;j++){
    struct fbrect r=update.rect[j];struct rect a={(int)r.x,(int)r.y,(int)r.w,(int)r.h};
    if(overlap(a,(struct rect){q->x,q->y,q->w,q->h})){above=1;break;}
   }
   if(!(changed&(1u<<i))&&!above)continue;
   if(above||(fullwindow&(1u<<i))||!redrawline(i)){frame(i);damage(q->x,q->y,q->w,q->h);}
  }
  if(changed&&menu){overlay();damage(menux,menuy,MENU_W,MENU_H);}
  savecursor();
 }
 if(update.count&&write(fb,&update,sizeof(update))!=sizeof(update)){running=0;failed=1;notice="wm: frame write failed";}
 dirty=0;changed=0;fullwindow=0;pointerdirty=0;region=0;
}
static void selectwin(int i){
 if(i<0||i>=WINDOWS||!windows[i].pid)return;
 if(focus==i&&!windows[i].hidden&&(zoom<0||zoom==i))return;
 int old=focus,relayout=windows[i].hidden||zoom>=0;
 focus=i;windows[i].hidden=0;if(zoom>=0)zoom=i;
 if(windows[i].floating){raisewin(i);if(relayout){tile();dirty=1;}else{invalidatewin(windows+i);if(old>=0)invalidatewin(windows+old);}}
 else if(relayout){if(!layoutlocked)resettiles();else if(!windows[i].slot.w)place(i);else tile();dirty=1;}
 else{changed|=1u<<i;fullwindow|=1u<<i;if(old>=0){changed|=1u<<old;fullwindow|=1u<<old;}}
}
static void nextfocus(void){
 focus=-1;
 int ids[WINDOWS],n=paintorder(ids);if(n)focus=windows[ids[n-1]].floating?ids[n-1]:ids[0];
}
static void cycle(int delta){
 int start=focus<0?(delta>0?WINDOWS-1:0):focus;
 for(int n=1;n<=WINDOWS;n++){int i=(start+delta*n+WINDOWS)%WINDOWS;
  if(windows[i].pid&&!windows[i].hidden){selectwin(i);return;}}
}
static void minimize(int i){if(drag==i)canceldrag();windows[i].hidden=1;if(zoom==i)zoom=-1;nextfocus();if(!layoutlocked)resettiles();else tile();dirty=1;}
static void retire(int i,int terminate){
 if(drag==i)canceldrag();
 struct window*q=windows+i;int z=0;while(z<count&&order[z]!=i)z++;if(z==count)return;
 if(q->pid>0){int rc=0;if(terminate)S(JOBCTL,JOB_CLOSE,q->pid,0);if(wait(q->pid,&rc)>0&&(rc==126||rc==127))notice="msh: shell startup failed";q->pid=0;}
 if(!q->kind){close(q->input);close(q->output);}q->pid=0;q->slot=(struct rect){0};q->input=q->output=-1;q->khead=q->ktail=0;
 if(zoom==i)zoom=-1;
 for(;z+1<count;z++)order[z]=order[z+1];count--;if(!count)layoutlocked=0;if(focus==i)nextfocus();if(!layoutlocked)resettiles();else tile();dirty=1;
}
static int allocframe(void){
 if(pixels)return 0;
 void *p=sbrk(FRAME_BYTES);if(p==(void*)-1)return -1;pixels=p;return 0;
}
static int failterm(const char*s){notice=s;dirty=1;return -1;}
static int newterm(void){
 if(count==WINDOWS)return failterm("msh: window limit");
 int i=0;while(i<WINDOWS&&windows[i].pid)i++;if(i==WINDOWS)return failterm("msh: window limit");
 /* fork eagerly copies user pages. Release the transient frame first. */
 if(pixels){if(sbrk(-FRAME_BYTES)==(void*)-1)return failterm("msh: frame release failed");pixels=0;}
 int a[2],b[2],p=-1;
 if(S(PIPE,a,0,0)<0)goto done;
 if(S(PIPE,b,0,0)<0){close(a[0]);close(a[1]);goto done;}
 p=fork();
 if(!p){
  if(dup(a[0],0)<0||dup(b[1],1)<0||dup(b[1],2)<0)exit(126);
  for(int j=3;j<32;j++)close(j);
  if(S(JOBCTL,JOB_REGISTER,0,0)<0)exit(126);
  if(launchpath[0]){char*args[]={launchpath,0};exec(launchpath,args,env);}
  else {char*args[]={"sh","-i",0};exec("/bin/sh",args,env);}
  put(2,"msh: exec failed\n");exit(127);
 }
 close(a[0]);close(b[1]);
 if(p<0){close(a[1]);close(b[0]);goto done;}
 struct window*q=windows+i;*q=(struct window){.pid=p,.input=a[1],.output=b[0],.lines=history+i*HISTORY*COLS};
 order[count++]=i;zoom=-1;place(i);dirty=1;selectwin(i);
 done:
 if(allocframe()<0){running=0;failed=1;notice="wm: frame allocation failed";return -1;}
 if(p<0)return failterm("msh: pipe or fork failed");
 notice=0;return 0;
}
static int newapp(const char *path){
 if(!path||path[0]!='/'||len(path)>=sizeof(launchpath))return failterm("wm: invalid application path");
 for(int i=0;(launchpath[i]=path[i]);i++);
 int r=newterm();launchpath[0]=0;
 if(!r&&eq(path,floatapp)&&focus>=0&&!windows[focus].floating)togglefloat();
 return r;
}
static int newtool(int kind){
 if(count==WINDOWS)return failterm("wm: window limit");
 int i=0;while(i<WINDOWS&&windows[i].pid)i++;if(i==WINDOWS)return failterm("wm: window limit");
 windows[i]=(struct window){.pid=-1,.kind=kind,.input=-1,.output=-1,.lines=history+i*HISTORY*COLS};
 order[count++]=i;zoom=-1;place(i);dirty=1;selectwin(i);notice=0;return 0;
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
 if(cells>cols(q))cells=cols(q);
 int at=row_cellend(lr,len,cells);
 if(at==len){
  while(len<cells)lr[len++]=' ';
  q->length[q->row%HISTORY]=len;
  at=cells;
 }
 return at;
}
/* ANSI/CSI subset shared with the kernel console: cursor position, erase
 * display/line, and relative cursor movement. Unknown finals are consumed. */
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
 if(c<32)return;if(q->col>=cols(q))newline(q);line(q,q->row)[q->col++]=c;
 if(q->col>q->length[q->row%HISTORY])q->length[q->row%HISTORY]=q->col;
}
static void enqueue(struct window*q,uchar c){
 int next=(q->ktail+1)%KEYQ;if(next==q->khead){notice="msh: input queue full";dirty=1;return;}q->keys[q->ktail]=c;q->ktail=next;
}
static void flush(struct window*q){
 while(q->khead!=q->ktail&&S(READY,q->input,WR,0)>0){
  int n=q->ktail>q->khead?q->ktail-q->khead:KEYQ-q->khead;
  int sent=write(q->input,q->keys+q->khead,n);
  if(sent<=0){q->khead=q->ktail;break;}q->khead=(q->khead+sent)%KEYQ;
 }
}
static void togglemax(int i){canceldrag();zoom=zoom==i?-1:i;tile();dirty=1;}
static void click(void){
 if(menu){
  int inside=mx>=menux&&mx<menux+MENU_W&&my>=menuy&&my<menuy+MENU_H;
  menu=0;dirty=1;
  if(inside){if(my<menuy+MENU_ROW-U(1))newterm();else if(my<menuy+2*MENU_ROW-U(1))running=0;else if(my<menuy+3*MENU_ROW-U(1)){layoutlocked=0;resettiles();}else togglefloat();return;}
 }
 for(int i=0;i<WINDOWS;i++)if(windows[i].pid&&windows[i].hidden&&my>=H-BAR&&my<H&&mx>=U(4)+i*tabwidth()&&mx<U(4)+i*tabwidth()+tabwidth()-U(4)){selectwin(i);return;}
 int ids[WINDOWS],n=paintorder(ids);for(int z=n-1;z>=0;z--){int i=ids[z];
  struct window*q=windows+i;int x=mx-q->x,y=my-q->y;
  if(!q->pid||q->hidden||(zoom>=0&&zoom!=i)||x<0||y<0||x>=q->w||y>=q->h)continue;
  selectwin(i);
  if(y>=U(2)&&y<U(11)){
   if(x>=q->w-U(14)&&x<q->w-U(4)){retire(i,1);return;}
   if(x>=q->w-U(26)&&x<q->w-U(16)){minimize(i);return;}
   if(x>=q->w-U(38)&&x<q->w-U(28)){togglemax(i);return;}
  }
  return;
 }
}
static int hitwindow(void){
 int ids[WINDOWS],n=paintorder(ids);for(int z=n-1;z>=0;z--){int i=ids[z];struct window*q=windows+i;
  if(q->pid&&!q->hidden&&(zoom<0||zoom==i)&&mx>=q->x&&mx<q->x+q->w&&my>=q->y&&my<q->y+q->h)return i;}
 return -1;
}
static void swaptiles(int a,int b){
 if(a<0||b<0||a==b||windows[a].floating||windows[b].floating)return;
 int ai=-1,bi=-1;for(int j=0;j<count;j++){if(order[j]==a)ai=j;if(order[j]==b)bi=j;}
 if(ai>=0&&bi>=0&&ai!=bi){struct rect r=windows[a].slot;order[ai]=b;order[bi]=a;slotgeometry(a,windows[b].slot);slotgeometry(b,r);}
}
static void mouse(struct mouse_event e){
 int ox=mx,oy=my;mx=clamp(mx+e.dx,0,W-1);my=clamp(my+e.dy,0,H-1);
 int now=e.buttons&7,pressed=now&~buttons;
 if(e.wheel&&drag<0&&!menu){
  int i=hitwindow();
  if(i>=0&&windows[i].pid&&!windows[i].kind){
   struct window*q=windows+i;
   int next=clamp(q->scroll+e.wheel*3,0,maxscroll(q));
   if(next!=q->scroll){q->scroll=next;changed|=1u<<i;fullwindow|=1u<<i;}
  }
 }
 if(drag>=0){
  struct window*q=windows+drag;int held=dragmode==1?1:2;
  if(q->floating){
   int dx=mx-dragx,dy=my-dragy;
   if(dx||dy){if(dragmode==1){q->fx+=dx;q->fy+=dy;fitfloat(q);floatgeometry(q);}
    else resizewin(0,dx,dy);}
   dragx=mx;dragy=my;
  }else{
   int dx=mx-dragx,dy=my-dragy;dragx=mx;dragy=my;
   if(dragmode==1){
    if(dx||dy){if(!move_tile(drag,dx,dy)){move_tile(drag,dx,0);move_tile(drag,0,dy);}}
   }else if(dx||dy)resizewin(0,dx,dy);
  }
  if(!(now&held)){if(dragmode==1&&!q->floating)swaptiles(drag,hitwindow());canceldrag();}
 }else if((e.buttons&MOUSE_SUPER)&&pressed&&!menu&&zoom<0){
  int i=hitwindow();if(i>=0&&(pressed&3)){selectwin(i);drag=i;dragmode=pressed&1?1:2;dragx=mx;dragy=my;dragdx=dragdy=0;}
 }else{
  if(pressed&2){dirty=1;menu=!menu;menux=clamp(mx,0,W-MENU_W);menuy=clamp(my,0,H-MENU_H);}
  if(pressed&1)click();
 }
 buttons=now;if(mx!=ox||my!=oy){pointerdirty=1;
  for(int i=0;i<WINDOWS;i++)if(windows[i].pid&&windows[i].kind==2&&!windows[i].hidden&&(zoom<0||zoom==i))changed|=1u<<i;
 }
}
/* Swap with the closest visible tile in the requested direction.
  * Prefer overlapping perpendicular spans, then nearest center. */
static void movewin(int direction){
 if(focus<0||zoom>=0)return;
 struct window*a=windows+focus;int best=-1,bestscore=0;
 if(a->floating){int d=U(12);a->fx+=direction==KEY_WM_LEFT?-d:direction==KEY_WM_RIGHT?d:0;
  a->fy+=direction==KEY_WM_UP?-d:direction==KEY_WM_DOWN?d:0;fitfloat(a);floatgeometry(a);return;}
 int d=U(12),mxstep=direction==KEY_WM_LEFT?-d:direction==KEY_WM_RIGHT?d:0,mystep=direction==KEY_WM_UP?-d:direction==KEY_WM_DOWN?d:0;
 if(move_tile(focus,mxstep,mystep))return;
 int ax=2*a->x+a->w,ay=2*a->y+a->h;
 for(int i=0;i<WINDOWS;i++)if(i!=focus&&windows[i].pid&&!windows[i].hidden&&!windows[i].floating){
  struct window*b=windows+i;int dx=2*b->x+b->w-ax,dy=2*b->y+b->h-ay;
  int main=direction==KEY_WM_LEFT?-dx:direction==KEY_WM_RIGHT?dx:direction==KEY_WM_UP?-dy:dy;
  if(main<=0)continue;
  int horizontal=direction==KEY_WM_LEFT||direction==KEY_WM_RIGHT;
  /* Require a distinct tile on that axis, not just a shifted center. */
  if(horizontal){if(direction==KEY_WM_LEFT?b->x+b->w>a->x:b->x<a->x+a->w)continue;}
  else {if(direction==KEY_WM_UP?b->y+b->h>a->y:b->y<a->y+a->h)continue;}
  int side=horizontal?dy:dx;if(side<0)side=-side;
  int score=main+2*side;
  if(best<0||score<bestscore){best=i;bestscore=score;}
 }
 if(best<0)return;
 swaptiles(focus,best);
}
static int bindingaction(struct binding *b){
 switch(b->action){
 case BA_TERM:menu=0;newterm();return 1;
 case BA_CLOSE:if(focus>=0)retire(focus,1);return 1;
 case BA_MIN:if(focus>=0)minimize(focus);return 1;
 case BA_MAX:if(focus>=0)togglemax(focus);return 1;
 case BA_NEXT:cycle(1);return 1;case BA_PREV:cycle(-1);return 1;
 case BA_FLOAT:togglefloat();return 1;
 case BA_UP:case BA_DOWN:case BA_LEFT:case BA_RIGHT:movewin(KEY_WM_UP+b->action-BA_UP);return 1;
 case BA_RUP:case BA_RDOWN:case BA_RLEFT:case BA_RRIGHT:{int d=KEY_WM_UP+b->action-BA_RUP,step=U(12);resizewin(d,d==KEY_WM_LEFT?-step:d==KEY_WM_RIGHT?step:0,d==KEY_WM_UP?-step:d==KEY_WM_DOWN?step:0);return 1;}
 case BA_RETILE:canceldrag();layoutlocked=0;resettiles();dirty=1;return 1;
 case BA_RELOAD:reloadpending=1;return 1;
 case BA_LAUNCH:newapp(b->program);return 1;
 }
 return 0;
}
static int shortcut(uchar k){
 for(int i=0;i<BIND_COUNT;i++)if(bindings[i].key==k&&bindings[i].action)return bindingaction(bindings+i);
 if(k>=KEY_WM_BIND_BASE&&k<KEY_WM_BIND_BASE+74)return 1;
 if(k>=KEY_WM_NEW&&k<=KEY_WM_FLOAT)canceldrag();
 if(k==KEY_WM_FLOAT){togglefloat();return 1;}
 if(k>=KEY_WM_RESIZE_UP&&k<=KEY_WM_RESIZE_RIGHT){
  int d=KEY_WM_UP+k-KEY_WM_RESIZE_UP,step=U(12);
  resizewin(d,d==KEY_WM_LEFT?-step:d==KEY_WM_RIGHT?step:0,d==KEY_WM_UP?-step:d==KEY_WM_DOWN?step:0);return 1;
 }
 if(k==KEY_WM_SETTINGS)return 1; /* reserved old key code */
 if(k>=KEY_WM_UP&&k<=KEY_WM_RIGHT){if(menu){menu=0;dirty=1;}movewin(k);return 1;}
 if(k==KEY_WM_NEW){menu=0;newterm();return 1;}
 if(k==KEY_WM_NEXT){if(menu){menu=0;dirty=1;}cycle(1);return 1;}
 if(k==KEY_WM_PREV){if(menu){menu=0;dirty=1;}cycle(-1);return 1;}
 if(k==KEY_WM_CLOSE||k==KEY_WM_MIN||k==KEY_WM_MAX){
  menu=0;dirty=1;
  if(focus>=0){if(k==KEY_WM_CLOSE)retire(focus,1);else if(k==KEY_WM_MIN)minimize(focus);else togglemax(focus);}
  return 1;
 }
 return 0;
}
static int startup;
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
 if(eq(s,"retile"))return BA_RETILE;if(eq(s,"reload"))return BA_RELOAD;
 if(eq(s,"terminal"))return BA_TERM;if(eq(s,"close"))return BA_CLOSE;if(eq(s,"minimize"))return BA_MIN;
 if(eq(s,"maximize")||eq(s,"fullscreen"))return BA_MAX;if(eq(s,"focus-next"))return BA_NEXT;if(eq(s,"focus-prev"))return BA_PREV;
 if(eq(s,"float"))return BA_FLOAT;if(eq(s,"move-up"))return BA_UP;if(eq(s,"move-down"))return BA_DOWN;
 if(eq(s,"move-left"))return BA_LEFT;if(eq(s,"move-right"))return BA_RIGHT;if(eq(s,"resize-up"))return BA_RUP;
 if(eq(s,"resize-down"))return BA_RDOWN;if(eq(s,"resize-left"))return BA_RLEFT;if(eq(s,"resize-right"))return BA_RRIGHT;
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
 addbinding(KEY_WM_BIND_BASE+36,BA_TERM,0,0);addbinding(KEY_WM_BIND_BASE+16,BA_CLOSE,0,0);
 addbinding(KEY_WM_BIND_BASE+12,BA_MIN,0,0);addbinding(KEY_WM_BIND_BASE+5,BA_MAX,0,0);
 addbinding(KEY_WM_BIND_BASE+9,BA_NEXT,0,0);addbinding(KEY_WM_BIND_BASE+10,BA_PREV,0,0);
 addbinding(KEY_WM_BIND_BASE+19,BA_FLOAT,0,0);
 addbinding(KEY_WM_BIND_BASE+7,BA_LEFT,0,0);addbinding(KEY_WM_BIND_BASE+11,BA_RIGHT,0,0);
 addbinding(KEY_WM_BIND_BASE+20,BA_UP,0,0);addbinding(KEY_WM_BIND_BASE+18,BA_DOWN,0,0);
 addbinding(KEY_WM_BIND_BASE+44,BA_RLEFT,0,0);addbinding(KEY_WM_BIND_BASE+48,BA_RRIGHT,0,0);
 addbinding(KEY_WM_BIND_BASE+57,BA_RUP,0,0);addbinding(KEY_WM_BIND_BASE+55,BA_RDOWN,0,0);
}
static void usage(int fd){
 put(fd,"usage: wm [--defaults] [-r 640x480|1024x768|1280x720|1920x1080] [-s auto|1|2|3] [-b] [-a msh|orbit|beacon] [-w NAME|#RRGGBB|/path.ppm]\n");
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
 if(reloading&&!eq(k,"master")&&!eq(k,"gap")&&!eq(k,"layout"))return 0;
 if(eq(k,"layout")){if(eq(v,"grid"))gridlayout=1;else if(eq(v,"master"))gridlayout=0;else return -1;}
 else if(eq(k,"startup")||eq(k,"float.application")){
  char *dest=eq(k,"startup")?startupapp:floatapp;
  if(v[0]!='/'||len(v)>=sizeof(startupapp))return -1;
  for(int i=0;(dest[i]=v[i]);i++);
 }else if(eq(k,"font")||eq(k,"font.terminal")){if(fontselect(v)<0)return -1;termexplicit=1;}
 else if(eq(k,"font.ui")){
  int n=eq(v,"bunix")?0:eq(v,"terminal")?1:eq(v,"fixedsys")?2:-1;
  if(n<0)return -1;uifont=n;uiexplicit=1;
 }
 else if(eq(k,"font.terminal.scale")){
  if(eq(v,"auto"))termscale=0;else{int n=integer(v);if(n<1||n>3)return -1;termscale=n;}
 }
 else if(eq(k,"wallpaper.scale")){
  int n=eq(v,"stretch")?0:eq(v,"fit")?1:eq(v,"fill")?2:eq(v,"center")?3:eq(v,"tile")?4:-1;
  if(n<0)return -1;wallmode=n;
 }else if(eq(k,"wallpaper")){if(setwall(v)<0)return -1;}
 else if(eq(k,"cursor.scale")){if(eq(v,"1"))cursorscale=1;else if(eq(v,"2"))cursorscale=2;else return -1;cursorexplicit=1;}
 else if(eq(k,"color.background")){if(rgb(v,palette.rgb[0])<0)return -1;}
 else if(eq(k,"color.text")){if(rgb(v,palette.rgb[1])<0)return -1;}
 else if(eq(k,"color.active")){if(rgb(v,palette.rgb[2])<0)return -1;}
 else if(eq(k,"color.border")){if(rgb(v,palette.rgb[3])<0)return -1;}
 else if(eq(k,"color.focus")){if(rgb(v,palette.rgb[4])<0)return -1;}
 else if(eq(k,"color.inactive")){if(rgb(v,palette.rgb[5])<0)return -1;}
 else if(eq(k,"gap")){int n=integer(v);if(n<0||n>10)return -1;gap=n;}
 else if(eq(k,"master")){int n=integer(v);if(n<40||n>70)return -1;ratio=n;}
 else if(eq(k,"resolution")){
  if(eq(v,"640x480")){W=640;H=480;}else if(eq(v,"1024x768")){W=1024;H=768;}
  else if(eq(v,"1280x720")){W=1280;H=720;}else if(eq(v,"1920x1080")){W=1920;H=1080;}else return -1;
 }else if(eq(k,"scale")){if(eq(v,"auto"))scale=0;else {int n=integer(v);if(n<1||n>3)return -1;scale=n;}}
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
 while(*p){char *line=p;while(*p&&*p!='\n')p++;if(*p)*p++=0;lineno++;
  if(configline(line)<0){put(2,path);put(2,":");number(2,lineno);put(2,": invalid setting\n");return -1;}
 }
 return 0;
}

static void reloadconfig(void){
 struct binding saved[BIND_COUNT];
 int oldgap=gap,oldratio=ratio,oldgrid=gridlayout;
 for(int i=0;i<BIND_COUNT;i++){saved[i]=bindings[i];bindings[i]=(struct binding){0};}
 defaultbindings();gap=2;ratio=55;gridlayout=0;reloading=1;
 if(config("/etc/wm.conf",0)<0||config("/home/.wmrc",1)<0){
  for(int i=0;i<BIND_COUNT;i++)bindings[i]=saved[i];
  gap=oldgap;ratio=oldratio;gridlayout=oldgrid;notice="wm: reload failed";
 }else{
  if(gap!=oldgap||ratio!=oldratio||gridlayout!=oldgrid){canceldrag();layoutlocked=0;resettiles();}
  notice=0;
 }
 reloading=reloadpending=0;dirty=1;
}
static int options(int ac,char**av){
 int mode=0,sc=0,wp=0,app=0;
 for(int i=1;i<ac;i++){
  if(eq(av[i],"-r")&&!mode&&i+1<ac){
   const char *r=av[++i];mode=1;
   if(eq(r,"640x480")){W=640;H=480;}
   else if(eq(r,"1024x768")){W=1024;H=768;}
   else if(eq(r,"1280x720")){W=1280;H=720;}
   else if(eq(r,"1920x1080")){W=1920;H=1080;}
   else return -1;
  }else if(eq(av[i],"-w")&&!wp&&i+1<ac){
   wp=1;if(setwall(av[++i])<0)return -1;
  }else if(eq(av[i],"-a")&&!app&&i+1<ac){app=1;const char*r=av[++i];
   startupapp[0]=0;if(eq(r,"msh"))startup=0;else if(eq(r,"orbit"))startup=1;else if(eq(r,"beacon"))startup=2;else return -1;
  }else if(eq(av[i],"-b")&&!banked){banked=1;
  }else if(eq(av[i],"-s")&&!sc&&i+1<ac){
   const char *r=av[++i];sc=1;
   if(eq(r,"auto"))scale=0;
   else if(eq(r,"1"))scale=1;
   else if(eq(r,"2"))scale=2;
   else if(eq(r,"3"))scale=3;
   else return -1;
  }else return -1;
 }
 if(!scale)scale=W>=1280?2:1;
 /* Keep room for two columns, title controls, and the minimized strip. */
 if(W/scale<320||H/scale<200)return -1;
 COLS=W/CW;mx=W/2;my=H/2;return 0;
}
static uint clockticks(void){
 char b[64];int f=open("/kern/uptime",RD);if(f<0)return lasttick;
 int n=read(f,b,sizeof(b)-1);close(f);if(n<=0)return lasttick;b[n]=0;
 const char*p=b;while(*p&&*p!=' ')p++;while(*p==' ')p++;
 uint t=0;while(*p>='0'&&*p<='9')t=t*10+(*p++-'0');return t;
}
static void animate(void){
 uint mask=0;for(int i=0;i<WINDOWS;i++)if(windows[i].pid&&windows[i].kind==1&&!windows[i].hidden&&(zoom<0||zoom==i))mask|=1u<<i;
 if(!mask)return;uint t=clockticks();if((uint)(t-lasttick)<5)return;
 phase=(t/5)&63;lasttick=t;changed|=mask;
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
  if(stat("/usr/share/fonts/fixedsys.mxf",&st)==0){
   if(!uiexplicit)uifont=2;
  }
  if(!termexplicit)fontselect("console");
 }
 if(loadui()<0){put(2,"wm: invalid UI font; import original NT fonts\n");return 2;}
 if(loadfont()<0){put(2,"wm: selected NT font missing or invalid; import original FON files on host\n");return 2;}
 /* Integer magnification, independent of titlebar geometry. */
 if(!defaults&&!termscale&&termfont>=2&&W>=1920&&scale==1)termscale=2;
 COLS=W/CW;
 if(!defaults&&!cursorexplicit&&W>=1280)cursorscale=2;
 if(loadwall()<0){put(2,"wm: invalid or unreadable wallpaper (P6/MXW1)\n");return 2;}
 history=sbrk(WINDOWS*HISTORY*COLS);
 if(history==(void*)-1){put(2,"wm: insufficient memory for history\n");return 1;}
 /* Check the frame allocation before switching away from the console. */
 if(allocframe()<0){put(2,"wm: insufficient memory for selected resolution\n");return 1;}
 int kb=open("/dev/kbd",RD),ms=open("/dev/mouse",RD),fb=open("/dev/fb",WR);
 if(kb<0||ms<0||fb<0){if(fb>=0)close(fb);put(2,"wm: display or input unavailable\n");return 1;}
 struct fbconfig mode={(uint)W,(uint)H,banked?FB_BANKED:0};
 if(write(fb,&mode,sizeof(mode))!=sizeof(mode)){
  close(fb);put(2,"wm: display rejected selected resolution\n");return 1;
 }
 if(palettechanged&&write(fb,&palette,sizeof(palette))!=sizeof(palette)){close(fb);put(2,"wm: palette rejected\n");return 1;}
 if((startup?newtool(startup):startupapp[0]?newapp(startupapp):newterm())<0){
  while(count)retire(order[count-1],1);
  if(fb>=0)close(fb);
  put(2,"wm: insufficient memory or terminal unavailable\n");return 1;
 }
 while(running){
  for(int batch=0;batch<4&&S(READY,ms,RD,0)>0;batch++){
   struct mouse_event events[32];int n=read(ms,events,sizeof(events));
   if(n<=0)break;
   for(int j=0;j<n/(int)sizeof(events[0]);j++)mouse(events[j]);
  }
  char keys[64];int nk=S(READY,kb,RD,0)>0?read(kb,keys,sizeof(keys)):0;
  for(int batch=0;batch<nk;batch++){uchar k=(uchar)keys[batch];
   if(k==27){running=0;break;}
   if(shortcut(k))continue;
   if(focus>=0){struct window*q=windows+focus;if(q->kind)continue;
    if(k==3&&S(JOBCTL,JOB_INTERRUPT,q->pid,0)>0){q->khead=q->ktail;continue;}
    if(k==KEY_PGUP||k==KEY_PGDN){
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
    if(!q->hidden&&(zoom<0||zoom==i))changed|=1u<<i;}}}
  if(running&&reloadpending)reloadconfig();
  if(running)animate();
  if(running&&(dirty||changed||pointerdirty||region))draw(fb);
  if(running)S(SLEEP,1,0,0);
 }
 while(count)retire(order[count-1],1);
 close(fb);if(failed){put(2,"wm: framebuffer failed\n");return 1;}return 0;
}
