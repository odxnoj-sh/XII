#ifndef XII_PAGE_H
#define XII_PAGE_H
#include "../font/unicode.h"

#define URLMAX 2048
#define DEPTH 200
#define FIELDW 24
#define CLASSES 32
#define BUCKETS 4096
#define COLUMNS 1024
#define COUNT(a) (sizeof(a)/sizeof(*(a)))
#define AUTO (-0x7fffffff-1)
#define PERCENT 65536

enum { BOLD=1, UNDER=2, INVERT=4 };
enum { BLACK=16, PAPER=255 };
enum { HIDE=8, BARE=16, MIDDLE=32, NUMBER=64, INSIDE=128, OWNPAPER=256 };
enum { FACE=7 };
enum { K_LINK, K_TEXT, K_CHECK, K_RADIO, K_SELECT, K_SUBMIT, K_HIDDEN, K_FOLD, K_LABEL };
enum { NONE, INLINE, CONTENTS, BLOCK, ATOM, FLEX, GRID, TABLE, GROUP, ROW, CELL };
enum { NORMAL, PRE, NOWRAP, PRELINE };
enum { START, CENTER, RIGHT, BETWEEN, TOP };
enum { ACROSS=1, DOWN=2, COVER=-1, CONTAIN=-2 };

struct cell { uint cp; ushort item; uchar attr,fg,bg; };
struct item { int kind,form,href,name,value,line,col,width,rows,checked,options,count,cap,node; uchar secret,multi; char *text; };
struct form { int action,post,parts; };
struct option { int label,value; };
struct picture { char *url; uint key; int spot,w,h,wide,high,paper,guess,madew,madeh,asked,ready,wall,whole,common; };
struct text { char *s; int n,cap; };
struct entry { char *url,*body; int n,status,age,cut,part,post,helped; char type[64]; };
struct attribute { uint name; int n; const char *value; };
struct node { uint tag,id; int parent,child,last,next,nth,at,n,class,classes,item,picture; };
struct piece { const char *s; int n; };
struct test { int kind; uint name; int a,b; struct piece value; };
struct compound { uint tag,id; int class,classes,test,tests; char joint; };
struct declaration { uchar property,strong,raw; int v,n; const char *s; };
struct css { const char *url; char **texts; struct compound *compounds; struct test *tests; uint *names; struct declaration *declarations; struct rule *rules;
	int width,dark,scheme,textcount,textcap,textsize,compoundcount,compoundcap,testcount,testcap,namecount,namecap,declarationcount,declarationcap,rulecount,rulecap; };
struct rule { struct css *css; int compound,compounds,declaration,declarations,next,order; uint key,weight; uchar pseudo,strong,custom; };
struct sheet { char *url,*text; const char *media; int n,median,asked,ready,used; struct css css; };
struct style {
	int fg,bg,paper,margin[4],padding[4],w,least,most,h,highest,basis,gapx,gapy,left,right,top;
	int columns,areas,area,column,row,before,after,item,scope,min,max,wall,wallx,wally,wallw;
	short grow; ushort flags;
	uchar display,inner,aside,clear,off,align,valign,space,change,down,wrap,justify,centre,cut,faded,blocks,tight,tone,ink,mark,fit,tiles,indent;
};
struct run { int row,text,node; short col,n; ushort item; uchar attr,fg,bg,kind; };
struct box { int row,rows,node; short col,cols; uchar bg,under,tight; };
struct cellbox { int node,col,row,cols,rows,bottom,run,runend,box,boxend; };
struct hole { int side,edge,end; };
struct tape { int line,widest,word,narrowest,space,floats; };
struct flow { int x,w,row,gap,start,col,stop,from,lined,space,tall,fresh,holes,align,marker,atoms; };
enum { R_TEXT, R_CONTROL, R_PICTURE };

static struct node *nodes;
static struct style *styles;
static struct attribute *attributes;
static struct item *items,*kept;
static struct form *forms;
static struct option *options;
static struct picture *pictures;
static struct sheet *sheets;
static struct run *runs;
static struct box *boxes;
static struct piece *pieces;
static struct cellbox *cellboxes;
static struct hole *holes;
static uint *classes,*letters;
static int *numbers,*order,*rowstart,*places;
static char *pool;
static struct entry *page;
static struct css inner,scrap;
static int nodecount,nodecap,stylecap,attrcount,attrcap,itemcount,itemcap,keptcount,keptcap,keeping,formcount,formcap,optioncount,optioncap;
static int picturecount,picturecap,sheetcount,sheetcap,runcount,runcap,boxcount,boxcap,piececount,piececap,cellboxcount,cellboxcap,holecount,holecap;
static int classcount,classcap,lettercount,lettercap,numbercount,numbercap,poolcount,poolcap,ordercap,rowcap,linecount,chaincount,chaincap,placecount,placecap,documentletters;
static int buckets[BUCKETS],openform,stack[DEPTH],depth,latin,full,refresh,restore,scheme,darkpage,canvas;
static int width=80,height=24,cellw=8,cellh=16,graphic,dark,underlined,textonly,plaincolours,focus=-1,checking,walls;
static struct rule **chain;
static struct flow flow;
static struct cell screen[COLUMNS],word[256];
static int wordlen,wordcols;
static uint fragment;
static char base[URLMAX],title[128],refreshurl[URLMAX],scratch[URLMAX],joined[URLMAX];
static char out[8192];
static int outn;

static int lower(int c){return c>='A'&&c<='Z'?c+32:c;}
static int blankchar(int c){return c==' '||c=='\n'||c=='\t'||c=='\r'||c=='\f';}
static int equal(const char *a,int n,const char *b){while(n&&*b&&*a==*b)a++,b++,n--;return !n&&!*b;}
static int same(const char *a,int n,const char *b){while(n&&*b&&lower((uchar)*a)==*b)a++,b++,n--;return !n&&!*b;}
static int begins(const char *a,int n,const char *b){while(*b&&n&&lower((uchar)*a)==*b)a++,b++,n--;return !*b;}
static int find(const char *s,int n,const char *t){
	int first=*t,other=first>='a'&&first<='z'?first-32:first;
	for(int i=0;i<n;i++)if((s[i]==first||s[i]==other)&&begins(s+i,n-i,t))return i;
	return -1;
}
static int tube(const char *url,const char *part){int at=find(url,len(url),part);return at>0&&find(url,at,"//www.youtube")>0?at+len(part):0;}
static uint hash(const char *s,int n){uint h=2166136261u;while(n--)h=(h^lower((uchar)*s++))*16777619;return h?h:1;}
static uint mix(uint h,uint v){return (h^v)*16777619;}
static int most(int a,int b){return a>b?a:b;}
static int least(int a,int b){return a<b?a:b;}
static int append(char *d,int cap,const char *s){int n=len(d);if(n+len(s)>=cap)return -1;copybytes(d+n,s,len(s)+1);return 0;}
static int grow(void *array,int *cap,int need,int size){
	if(need<=*cap)return 0;
	if(reserve(array,cap,most(need,64),size)==0)return 0;
	full=1;return -1;
}
static int keep(const char *s,int n){
	if(grow(&pool,&poolcap,poolcount+n+1,1)<0)return 0;
	int at=poolcount;copybytes(pool+at,s,n);pool[at+n]=0;poolcount+=n+1;return at;
}
static void add(struct text *t,const char *s,int n){
	if(grow(&t->s,&t->cap,t->n+n+1,1)<0)return;
	copybytes(t->s+t->n,s,n);t->n+=n;t->s[t->n]=0;
}
static void adds(struct text *t,const char *s){add(t,s,len(s));}

static void flush(void){send(1,out,outn);outn=0;}
static void emit(const char *s,int n){while(n--){if(outn==sizeof(out))flush();out[outn++]=*s++;}}
static void emits(const char *s){emit(s,len(s));}
static void emitn(int v){char t[12];emit(t,fmtint(t,v));}
static int utf8(char *b,uint c){
	int n=0;
	if(c<0x80)b[n++]=c;
	else if(c<0x800){b[n++]=0xc0|c>>6;b[n++]=0x80|(c&63);}
	else if(c<0x10000){b[n++]=0xe0|c>>12;b[n++]=0x80|(c>>6&63);b[n++]=0x80|(c&63);}
	else{b[n++]=0xf0|c>>18;b[n++]=0x80|(c>>12&63);b[n++]=0x80|(c>>6&63);b[n++]=0x80|(c&63);}
	return n;
}
static void emitcp(uint c){char b[4];emit(b,utf8(b,c));}

static const char latinnames[]="nbsp iexcl cent pound curren yen brvbar sect uml copy ordf laquo not shy reg macr deg plusmn sup2 sup3 acute micro para "
	"middot cedil sup1 ordm raquo frac14 frac12 frac34 iquest Agrave Aacute Acirc Atilde Auml Aring AElig Ccedil Egrave Eacute Ecirc Euml Igrave "
	"Iacute Icirc Iuml ETH Ntilde Ograve Oacute Ocirc Otilde Ouml times Oslash Ugrave Uacute Ucirc Uuml Yacute THORN szlig agrave aacute acirc "
	"atilde auml aring aelig ccedil egrave eacute ecirc euml igrave iacute icirc iuml eth ntilde ograve oacute ocirc otilde ouml divide oslash "
	"ugrave uacute ucirc uuml yacute thorn yuml ";
static const char greeknames[]="Alpha Beta Gamma Delta Epsilon Zeta Eta Theta Iota Kappa Lambda Mu Nu Xi Omicron Pi Rho - Sigma Tau Upsilon Phi Chi Psi Omega "
	"- - - - - - - alpha beta gamma delta epsilon zeta eta theta iota kappa lambda mu nu xi omicron pi rho sigmaf sigma tau upsilon phi chi psi omega ";
static const struct { const char *name; ushort cp; } wideentities[]={
	{"amp",'&'},{"lt",'<'},{"gt",'>'},{"quot",'"'},{"apos",'\''},{"AMP",'&'},{"LT",'<'},{"GT",'>'},{"QUOT",'"'},
	{"ndash",0x2013},{"mdash",0x2014},{"horbar",0x2015},{"lsquo",0x2018},{"rsquo",0x2019},{"sbquo",0x201a},{"ldquo",0x201c},{"rdquo",0x201d},{"bdquo",0x201e},
	{"dagger",0x2020},{"Dagger",0x2021},{"bull",0x2022},{"hellip",0x2026},{"permil",0x2030},{"prime",0x2032},{"Prime",0x2033},{"lsaquo",0x2039},{"rsaquo",0x203a},
	{"frasl",0x2044},{"trade",0x2122},{"euro",0x20ac},{"larr",0x2190},{"uarr",0x2191},{"rarr",0x2192},{"darr",0x2193},{"harr",0x2194},{"rArr",0x21d2},{"lArr",0x21d0},
	{"ensp",32},{"emsp",32},{"thinsp",32},{"numsp",32},{"minus",0x2212},{"zwnj",0x200c},{"zwj",0x200d},{"lrm",0x200e},{"rlm",0x200f},
	{"forall",0x2200},{"part",0x2202},{"exist",0x2203},{"empty",0x2205},{"nabla",0x2207},{"isin",0x2208},{"notin",0x2209},{"prod",0x220f},{"sum",0x2211},
	{"lowast",0x2217},{"radic",0x221a},{"infin",0x221e},{"cap",0x2229},{"cup",0x222a},{"int",0x222b},{"asymp",0x2248},{"ne",0x2260},{"equiv",0x2261},{"le",0x2264},{"ge",0x2265},
	{"sub",0x2282},{"sup",0x2283},{"loz",0x25ca},{"spades",0x2660},{"clubs",0x2663},{"hearts",0x2665},{"diams",0x2666},{"check",0x2713},{"times",215},
	{"OElig",0x152},{"oelig",0x153},{"Scaron",0x160},{"scaron",0x161},{"Yuml",0x178},{"fnof",0x192},{"circ",0x2c6},{"tilde",0x2dc},
	{"inodot",0x131},{"scedil",0x15f},{"Scedil",0x15e},{"gbreve",0x11f},{"Gbreve",0x11e},{"Idot",0x130},{"ccaron",0x10d},{"zcaron",0x17e},{"nacute",0x144},{"lstrok",0x142},
	{"lpar",'('},{"rpar",')'},{"lsqb",'['},{"rsqb",']'},{"lbrace",'{'},{"rbrace",'}'},{"num",'#'},{"dollar",'$'},{"percnt",'%'},{"ast",'*'},{"plus",'+'},{"comma",','},
	{"period",'.'},{"sol",'/'},{"colon",':'},{"semi",';'},{"equals",'='},{"quest",'?'},{"commat",'@'},{"bsol",'\\'},{"lowbar",'_'},{"grave",'`'},{"vert",'|'},{"verbar",'|'},
	{"excl",'!'},{"hyphen",0x2010},{"dash",0x2010},{"Tab",'\t'},{"NewLine",'\n'},{"NonBreakingSpace",160},{"star",0x2606},{"starf",0x2605},{"copysr",0x2117},{"numero",0x2116}
};
static uint casedhash(const char *s,int n){uint h=2166136261u;while(n--)h=(h^(uchar)*s++)*16777619;return h?h:1;}
static uint named(const char *s,int n){
	static struct { uint name; ushort cp; } known[1024];
	if(!known[0].cp){
		const char *lists[]={latinnames,greeknames};
		for(uint i=0;i<COUNT(wideentities)+2;i++){
			const char *p=i<2?lists[i]:wideentities[i-2].name;
			for(int cp=i<2?i?0x391:160:wideentities[i-2].cp;*p;cp++){
				int k=0;while(p[k]&&p[k]!=' ')k++;
				uint h=casedhash(p,k),at=h%1023+1;
				while(known[at].name&&known[at].name!=h)at=at%1023+1;
				known[at].name=h;known[at].cp=cp;p+=k+!!p[k];
			}
		}
		known[0].cp=1;
	}
	uint h=casedhash(s,n),at=h%1023+1;
	while(known[at].name&&known[at].name!=h)at=at%1023+1;
	return known[at].name?known[at].cp:0;
}
static uint entity(const char **p,const char *end){
	const char *s=*p+1;int n=0;
	if(s<end&&*s=='#'){
		uint v=0;int hex=s+1<end&&lower(s[1])=='x',digits=0;
		for(s+=1+hex;s<end;s++,digits++){
			int c=lower(*s),d=c>='0'&&c<='9'?c-'0':hex&&c>='a'&&c<='f'?c-'a'+10:-1;
			if(d<0)break;
			if(v<0x110000)v=v*(hex?16:10)+d;
		}
		if(!digits)return 0;
		*p=s+(s<end&&*s==';');
		return v&&v<0x110000?v:0xfffd;
	}
	while(s+n<end&&n<16&&((lower(s[n])>='a'&&lower(s[n])<='z')||(s[n]>='0'&&s[n]<='9')))n++;
	uint cp=n?named(s,n):0;
	if(cp)*p=s+n+(s+n<end&&s[n]==';');
	return cp;
}
static const ushort cp1252[32]={
	0x20ac,0xfffd,0x201a,0x192,0x201e,0x2026,0x2020,0x2021,0x2c6,0x2030,0x160,0x2039,0x152,0xfffd,0x17d,0xfffd,
	0xfffd,0x2018,0x2019,0x201c,0x201d,0x2022,0x2013,0x2014,0x2dc,0x2122,0x161,0x203a,0x153,0xfffd,0x17e,0x178
};
static const ushort cp1251[64]={
	0x402,0x403,0x201a,0x453,0x201e,0x2026,0x2020,0x2021,0x20ac,0x2030,0x409,0x2039,0x40a,0x40c,0x40b,0x40f,
	0x452,0x2018,0x2019,0x201c,0x201d,0x2022,0x2013,0x2014,0xfffd,0x2122,0x459,0x203a,0x45a,0x45c,0x45b,0x45f,
	0xa0,0x40e,0x45e,0x408,0xa4,0x490,0xa6,0xa7,0x401,0xa9,0x404,0xab,0xac,0xad,0xae,0x407,
	0xb0,0xb1,0x406,0x456,0x491,0xb5,0xb6,0xb7,0x451,0x2116,0x454,0xbb,0x458,0x405,0x455,0x457
};
enum { UTF8, LATIN, TURKISH, CYRILLIC, KOI };
static uint single(uint c){
	static const char koi[]="\x4e\x30\x31\x46\x34\x35\x44\x33\x45\x38\x39\x3a\x3b\x3c\x3d\x3e\x3f\x4f\x40\x41\x42\x43\x36\x32\x4c\x4b\x37\x48\x4d\x49\x47\x4a";
	if(latin==CYRILLIC&&c>=0x80)return c<0xc0?cp1251[c-0x80]:0x350+c;
	if(latin==KOI&&c>=0xc0)return 0x400+koi[c&31]-(c>=0xe0?32:0);
	if(latin==TURKISH)switch(c){case 0xd0:return 0x11e;case 0xdd:return 0x130;case 0xde:return 0x15e;case 0xf0:return 0x11f;case 0xfd:return 0x131;case 0xfe:return 0x15f;}
	return c>=0x80&&c<0xa0?cp1252[c-0x80]:c;
}
static uint decode(const char **p,const char *end,int bytes){
	const char *s=*p;uint c=(uchar)*s;
	*p=s+1;
	if(c<0x80)return c;
	int more=c>=0xf0&&c<0xf5?3:c>=0xe0?2:c>=0xc2?1:0;
	if(bytes||!more||c>=0xf5||s+more>=end)return single(c);
	uint v=c&(63>>more);
	for(int i=1;i<=more;i++){if((s[i]&0xc0)!=0x80)return single(c);v=v<<6|(s[i]&63);}
	*p=s+more+1;return v;
}
static int literal;
static uint next(const char **p,const char *end){
	uint c=**p=='&'&&!literal?entity(p,end):0;
	return c?c>=0x80&&c<0xa0?cp1252[c-0x80]:c:decode(p,end,latin);
}
static int charset(const char *s,int n){
	if(begins(s,n,"iso-8859-9")||begins(s,n,"windows-1254"))return TURKISH;
	if(begins(s,n,"windows-1251")||begins(s,n,"cp1251"))return CYRILLIC;
	if(begins(s,n,"koi8"))return KOI;
	return begins(s,n,"iso-8859")||begins(s,n,"windows-125")||begins(s,n,"latin1")?LATIN:UTF8;
}
static const char *plain(uint c){
	if(c<0xad||(c>0xad&&c<0x2000))return 0;
	switch(c){
	case 0x2010:case 0x2011:case 0x2012:case 0x2013:case 0x2212:return "-";
	case 0x2014:case 0x2015:return "--";
	case 0x2018:case 0x2019:case 0x201a:case 0x2032:return "'";
	case 0x201c:case 0x201d:case 0x201e:case 0x2033:return "\"";
	case 0x2022:case 0x25cf:case 0x25aa:return "*";
	case 0x2026:return "...";
	case 0x2122:return "(TM)";
	case 0x20ac:return "EUR";
	case 0x2190:return "<-";
	case 0x2192:return "->";
	case 0x2039:return "<";
	case 0x203a:return ">";
	case 0x2044:return "/";
	case 0x2116:return "No.";
	}
	return c==0xad||c==0xfeff||(c>=0x200b&&c<=0x200f)||(c>=0x2028&&c<=0x202e)||c==0x2060||(c>=0xfe00&&c<=0xfe0f)||(c>=0xe000&&c<=0xf8ff)?"":0;
}

#define TAGS \
	T(a) T(address) T(area) T(article) T(aside) T(audio) T(b) T(base) T(basefont) T(big) T(blockquote) T(body) T(br) T(button) T(canvas) T(caption) T(center) \
	T(code) T(col) T(colgroup) T(command) T(datalist) T(dd) T(del) T(details) T(dialog) T(dir) T(div) T(dl) T(dt) T(embed) T(fieldset) T(figcaption) T(figure) T(font) \
	T(footer) T(form) T(frame) T(frameset) T(h1) T(h2) T(h3) T(h4) T(h5) T(h6) T(head) T(header) T(hgroup) T(hr) T(html) T(iframe) T(img) T(input) T(ins) T(kbd) \
	T(label) T(legend) T(li) T(link) T(listing) T(main) T(map) T(mark) T(menu) T(meta) T(nav) T(nobr) T(noembed) T(noframes) T(noscript) T(object) T(ol) T(optgroup) T(option) \
	T(p) T(param) T(picture) T(pre) T(q) T(rp) T(s) T(samp) T(script) T(search) T(section) T(select) T(source) T(strike) T(strong) T(style) T(summary) T(sup) T(svg) \
	T(table) T(tbody) T(td) T(template) T(textarea) T(tfoot) T(th) T(thead) T(title) T(tr) T(track) T(tt) T(u) T(ul) T(video) T(wbr) T(xmp)
#define T(name) T_##name,
enum { T_text, TAGS TAGCOUNT };
#undef T
#define T(name) #name,
static const char *const tagnames[]={"",TAGS};
#undef T
static uint tagid(const char *s,int n){
	static struct { uint hash,id; } known[512];
	if(!known[0].id){
		for(uint i=1;i<TAGCOUNT;i++){
			uint h=hash(tagnames[i],len(tagnames[i])),at=h%511+1;
			while(known[at].id)at=at%511+1;
			known[at].hash=h;known[at].id=i;
		}
		known[0].id=1;
	}
	uint h=hash(s,n),at=h%511+1;
	while(known[at].id&&known[at].hash!=h)at=at%511+1;
	return known[at].id?known[at].id:h|1u<<31;
}
static int isvoid(uint t){
	switch(t){case T_area:case T_base:case T_basefont:case T_br:case T_col:case T_command:case T_embed:case T_frame:case T_hr:case T_img:case T_input:case T_link:
	case T_meta:case T_param:case T_source:case T_track:case T_wbr:return 1;}
	return 0;
}
static int isblock(uint t){
	switch(t){case T_address:case T_article:case T_aside:case T_blockquote:case T_body:case T_center:case T_dd:case T_details:case T_dialog:case T_dir:case T_div:case T_dl:
	case T_dt:case T_fieldset:case T_figcaption:case T_figure:case T_footer:case T_form:case T_frameset:case T_h1:case T_h2:case T_h3:case T_h4:case T_h5:case T_h6:
	case T_header:case T_hgroup:case T_hr:case T_html:case T_legend:case T_li:case T_listing:case T_main:case T_menu:case T_nav:case T_noframes:case T_ol:case T_optgroup:case T_p:
	case T_pre:case T_search:case T_section:case T_summary:case T_ul:case T_xmp:return 1;}
	return 0;
}

static struct attribute *attribute(int n,const char *name){
	uint h=hash(name,len(name));
	struct attribute *a=attributes+nodes[n].at;
	for(int i=0;i<nodes[n].n;i++)if(a[i].name==h)return a+i;
	return 0;
}
static int decoded(char *d,int cap,const char *p,const char *end){
	int n=0;
	while(p<end&&n<cap-5)n+=utf8(d+n,next(&p,end));
	d[n]=0;return n;
}
static int value(int n,const char *name,char *d,int cap){
	struct attribute *a=attribute(n,name);
	d[0]=0;return a?decoded(d,cap,a->value,a->value+a->n):-1;
}
static int keeptext(const char *p,const char *end){
	if(grow(&pool,&poolcap,poolcount+(end-p)*3+1,1)<0)return 0;
	int at=poolcount;
	while(p<end)poolcount+=utf8(pool+poolcount,next(&p,end));
	pool[poolcount++]=0;return at;
}
static int keepvalue(int n,const char *name){
	struct attribute *a=attribute(n,name);
	return a?keeptext(a->value,a->value+a->n):-1;
}
static int is(int n,const char *name,const char *want){struct attribute *a=attribute(n,name);return a&&same(a->value,a->n,want);}
static int number10(int n,const char *name,int def){
	struct attribute *a=attribute(n,name);int v=0,i=0;
	for(;a&&i<a->n&&i<6&&a->value[i]>='0'&&a->value[i]<='9';i++)v=v*10+a->value[i]-'0';
	return i?v:def;
}
static int ours(const char *url){return begins(url,len(url),"stray://")||begins(url,len(url),"pounce://");}
static int resolve(const char *ref,char *d,int cap){
	static char clean[URLMAX];int n=0;
	static const char digits[]="0123456789ABCDEF";
	while(blankchar(*ref))ref++;
	for(;*ref&&*ref!='#';ref++){
		uchar c=*ref;
		if(c=='\n'||c=='\t'||c=='\r')continue;
		if(n+4>=(int)sizeof(clean))return -1;
		if(c<=32||c>=127){clean[n++]='%';clean[n++]=digits[c>>4];clean[n++]=digits[c&15];}
		else clean[n++]=c;
	}
	while(n>=3&&clean[n-1]=='0'&&clean[n-2]=='2'&&clean[n-3]=='%')n-=3;
	clean[n]=0;
	if(ours(base))return copystr(d,cap,clean);
	return httpredirect(d,cap,base,clean)<0||ours(d)?-1:0;
}
static int link(const char *ref){
	if(ref[0]=='#')return keep(ref,len(ref));
	if(resolve(ref,joined,sizeof(joined))<0)return -1;
	int at=keep(joined,len(joined));
	while(*ref&&*ref!='#')ref++;
	if(*ref){poolcount--;keep(ref,len(ref));}
	return at;
}

struct length { float px,percent; int none; };
static float decimal(const char **at,const char *end){
	const char *p=*at;float v=0,unit=1;int less=0;
	if(p<end&&(*p=='-'||*p=='+'))less=*p++=='-';
	while(p<end&&*p>='0'&&*p<='9'){if(v<1e7f)v=v*10+*p-'0';p++;}
	if(p<end&&*p=='.')while(++p<end&&*p>='0'&&*p<='9')v+=(*p-'0')*(unit/=10);
	*at=p;return less?-v:v;
}
static int nested;
static struct length sum(const char **at,const char *end);
static void gap(const char **at,const char *end){while(*at<end&&blankchar(**at))(*at)++;}
static float measured(struct length l){return l.px+l.percent*width*8/100;}
static struct length factor(const char **at,const char *end){
	static const struct { const char *name; float px; } units[]={{"px",1},{"rem",16},{"em",16},{"ex",8},{"ch",8},{"pt",1.333f},{"pc",16},{"in",96},{"cm",37.8f},{"mm",3.78f},{"q",.945f}};
	struct length r={0,0,0};const char *p=*at;
	gap(&p,end);
	int k=0;while(p+k<end&&((lower(p[k])>='a'&&lower(p[k])<='z')||(k&&p[k]=='-')))k++;
	if(k&&p+k<end&&p[k]=='('&&nested<24){
		int low=same(p,k,"max")||same(p,k,"clamp"),n=0;
		if(!low&&!same(p,k,"min")&&!same(p,k,"calc")){r.none=1;*at=end;return r;}
		int clamped=same(p,k,"clamp");
		nested++;
		for(p+=k;p<end&&(*p=='('||*p==',');n++){
			p++;struct length v=sum(&p,end);
			if(!n)r=v;
			else if(clamped&&n==2?measured(v)<measured(r):low?measured(v)>measured(r):measured(v)<measured(r))r=v;
			gap(&p,end);
		}
		nested--;
		if(p<end&&*p==')')p++;
		*at=p;return r;
	}
	if(p<end&&*p=='('&&nested<24){nested++;p++;r=sum(&p,end);nested--;gap(&p,end);if(p<end&&*p==')')p++;*at=p;return r;}
	if(k){r.none=1;*at=p+k;return r;}
	const char *from=p;
	r.px=decimal(&p,end);
	if(p==from){r.none=1;*at=p<end?p+1:p;return r;}
	if(p<end&&*p=='%'){p++;r.percent=r.px;r.px=0;}
	else{
		for(k=0;p+k<end&&lower(p[k])>='a'&&lower(p[k])<='z';)k++;
		if(k>1&&(same(p+k-2,2,"vw")||same(p+k-2,2,"vi")))r.px*=width*.08f;
		else if(k>1&&(same(p+k-2,2,"vh")||same(p+k-2,2,"vb")))r.px*=height*.2f;
		else for(uint i=0;i<COUNT(units);i++)if(same(p,k,units[i].name))r.px*=units[i].px;
		p+=k;
	}
	*at=p;return r;
}
static struct length product(const char **at,const char *end){
	struct length r=factor(at,end);
	for(;;){
		const char *p=*at;
		gap(&p,end);
		if(p==end||(*p!='*'&&*p!='/'))return r;
		int by=*p++;struct length v=factor(&p,end);
		if(by=='*'){float k=v.px;if(v.percent){k=r.px;r=v;}r.px*=k;r.percent*=k;}
		else if(v.px){r.px/=v.px;r.percent/=v.px;}
		*at=p;
	}
}
static struct length sum(const char **at,const char *end){
	struct length r=product(at,end);
	for(;;){
		const char *p=*at;
		gap(&p,end);
		if(p==end||(*p!='+'&&*p!='-'))return r;
		int less=*p++=='-';struct length v=product(&p,end);
		r.px+=less?-v.px:v.px;r.percent+=less?-v.percent:v.percent;r.none|=v.none;*at=p;
	}
}
static int encoded(struct length l){
	if(l.none)return AUTO;
	int px=l.px<0?(int)(l.px-.5f):(int)(l.px+.5f),percent=l.percent<0?(int)(l.percent-.5f):(int)(l.percent+.5f);
	return clamp(percent,-1000,1000)*PERCENT+clamp(px,-30000,30000);
}
static int length(const char *s,int n){const char *p=s,*end=s+n;return encoded(product(&p,end));}
static int share(int v){int px=(short)v;return (v-px)/PERCENT;}
static int spanof(int v,int cols){return v==AUTO?AUTO:((short)v+4)/8+cols*share(v)/100;}

static const char colournames[]="black000000 silverc0c0c0 gray808080 grey808080 whiteffffff maroon800000 redff0000 purple800080 fuchsiaff00ff magentaff00ff green008000 lime00ff00 "
	"olive808000 yellowffff00 navy000080 blue0000ff teal008080 aqua00ffff cyan00ffff orangeffa500 browna52a2a pinkffc0cb goldffd700 crimsondc143c tomatoff6347 coralff7f50 "
	"salmonfa8072 khakif0e68c indigo4b0082 violetee82ee orchidda70d6 plumdda0dd tand2b48c beigef5f5dc ivoryfffff0 snowfffafa linenfaf0e6 whitesmokef5f5f5 gainsborodcdcdc "
	"lightgrayd3d3d3 lightgreyd3d3d3 darkgraya9a9a9 darkgreya9a9a9 dimgray696969 dimgrey696969 slategray708090 darkslategray2f4f4f lightslategray778899 darkred8b0000 "
	"darkgreen006400 darkblue00008b darkcyan008b8b darkmagenta8b008b darkorangeff8c00 darkviolet9400d3 lightblueadd8e6 lightgreen90ee90 lightyellowffffe0 lightcyane0ffff "
	"lightpinkffb6c1 royalblue4169e1 steelblue4682b4 dodgerblue1e90ff deepskyblue00bfff skyblue87ceeb cornflowerblue6495ed midnightblue191970 mediumblue0000cd forestgreen228b22 "
	"seagreen2e8b57 limegreen32cd32 yellowgreen9acd32 olivedrab6b8e23 darkolivegreen556b2f firebrickb22222 indianredcd5c5c chocolated2691e siennaa0522d saddlebrown8b4513 "
	"perucd853f burlywooddeb887 wheatf5deb3 lavendere6e6fa alicebluef0f8ff ghostwhitef8f8ff floralwhitefffaf0 antiquewhitefaebd7 cornsilkfff8dc oldlacefdf5e6 mintcreamf5fffa "
	"honeydewf0fff0 azuref0ffff seashellfff5ee hotpinkff69b4 deeppinkff1493 orangeredff4500 rebeccapurple663399 turquoise40e0d0 thistled8bfd8 ";
static int hexdigit(int c){c=lower(c);return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:-1;}
static int channel(float v){return v<=0?0:v>=1?255:(int)(v*255+.5f);}
static float cuberoot(float v){float r=v>1?1:v<.001f?.1f:.5f;for(int i=0;i<12;i++)r-=(r*r*r-v)/(3*r*r);return r;}
static int gamma(float v){
	if(v<=.0031308f)return channel(12.92f*v);
	float x=cuberoot(v),y=x;
	for(int i=0;i<8;i++){float q=y*y*y*y;y-=(q*y-v)/(5*q);}
	return channel(1.055f*(x*.1667f+y*.8333f)-.055f);
}
static void turn(float degrees,float *c,float *s){
	float x=(degrees-360*(int)(degrees/360))*.0174533f/8,x2=x*x;
	*s=x*(1-x2/6*(1-x2/20*(1-x2/42)));*c=1-x2/2*(1-x2/12*(1-x2/30));
	for(int i=0;i<3;i++){float a=*c**c-*s**s;*s*=2**c;*c=a;}
}
static int oklab(float l,float a,float b){
	float x=l+.3963378f*a+.2158038f*b,y=l-.1055613f*a-.0638542f*b,z=l-.0894842f*a-1.2914855f*b;
	x*=x*x;y*=y*y;z*=z*z;
	return gamma(4.0767417f*x-3.3077116f*y+.2309699f*z)<<16|gamma(-1.268438f*x+2.6097574f*y-.3413194f*z)<<8|gamma(-.0041961f*x-.7034186f*y+1.7076147f*z);
}
static float hue(float p,float q,float t){
	t+=t<0?1:t>1?-1:0;
	return t<1/6.f?p+(q-p)*6*t:t<.5f?q:t<2/3.f?p+(q-p)*(2/3.f-t)*6:p;
}
enum { CLEAR=-1, UNKNOWN=-2, CURRENT=-3, INHERIT=-4 };
static int colour(const char *s,int n){
	while(n&&blankchar(*s))s++,n--;
	int k=0;
	if(n&&*s=='#'){
		uint v=0;
		for(k=0;k+1<n&&k<8&&hexdigit(s[k+1])>=0;k++)v=v<<4|hexdigit(s[k+1]);
		if(k==4||k==3){int solid=k==3||(v&15)>5;if(k==4)v>>=4;return solid?(int)((v>>8)*17<<16|(v>>4&15)*17<<8|(v&15)*17):CLEAR;}
		if(k==8)return (v&255)<90?CLEAR:(int)(v>>8);
		return k==6?(int)v:UNKNOWN;
	}
	while(k<n&&((lower(s[k])>='a'&&lower(s[k])<='z')||(k&&s[k]=='-')))k++;
	if(k<n&&s[k]=='('){
		const char *p=s+k+1,*end=s+n;float v[4]={0,0,0,1};int percent[4]={0},i=0;
		if(same(s,k,"light-dark")){
			const char *e=p;int nest=0;
			while(e<end&&(nest||*e!=',')){nest+=*e=='(';nest-=*e==')';e++;}
			if(!dark)return colour(p,e-p);
			return e<end?(scheme=1,colour(e+1,end-e-2)):UNKNOWN;
		}
		if(same(s,k,"color-mix")){while(p<end&&*p!=',')p++;return p<end?colour(p+1,end-p-1):UNKNOWN;}
		for(;i<4&&p<end&&*p!=')';i++){
			while(p<end&&(blankchar(*p)||*p==','||*p=='/'))p++;
			if(p==end||*p==')')break;
			if(begins(p,end-p,"none")){p+=4;continue;}
			const char *from=p;v[i]=decimal(&p,end);
			if(p==from)return UNKNOWN;
			if(p<end&&*p=='%'){percent[i]=1;p++;}
			while(p<end&&lower(*p)>='a'&&lower(*p)<='z')p++;
		}
		if(i<3)return UNKNOWN;
		if(percent[3])v[3]/=100;
		if(v[3]<.35f)return CLEAR;
		if(begins(s,k,"rgb"))for(i=0;i<3;i++)v[i]=percent[i]?v[i]/100:v[i]/255;
		else if(begins(s,k,"hsl")){
			float l=v[2]/100,sat=v[1]/100,q=l<.5f?l*(1+sat):l+sat-l*sat,h=v[0]/360;
			v[0]=hue(2*l-q,q,h+1/3.f);v[1]=hue(2*l-q,q,h);v[2]=hue(2*l-q,q,h-1/3.f);
		}else if(begins(s,k,"oklch")){
			float c,x;turn(v[2],&c,&x);
			if(percent[1])v[1]*=.004f;
			return oklab(percent[0]?v[0]/100:v[0],v[1]*c,v[1]*x);
		}else if(begins(s,k,"oklab"))return oklab(percent[0]?v[0]/100:v[0],v[1],v[2]);
		else return UNKNOWN;
		return channel(v[0])<<16|channel(v[1])<<8|channel(v[2]);
	}
	if(!k)return UNKNOWN;
	if(same(s,k,"transparent"))return CLEAR;
	if(same(s,k,"currentcolor"))return CURRENT;
	if(same(s,k,"inherit"))return INHERIT;
	for(const char *p=colournames;*p;){
		int m=0;while(p[m]!=' ')m++;
		if(m==k+6){
			int i=0;while(i<k&&lower(s[i])==p[i])i++;
			if(i==k){uint v=0;for(;i<m;i++)v=v<<4|hexdigit(p[i]);return v;}
		}
		p+=m+1;
	}
	return UNKNOWN;
}

#define PROPERTIES \
	P(display) P(visibility) P(opacity) P(color) P(background) P(font) P(text_decoration) P(text_align) P(text_transform) P(white_space) P(list_style) P(width) P(min_width) \
	P(max_width) P(height) P(max_height) P(overflow) P(margin_top) P(margin_right) P(margin_bottom) P(margin_left) P(padding_top) P(padding_right) P(padding_bottom) \
	P(padding_left) P(float) P(clear) P(position) P(left) P(right) P(top) P(flex_direction) P(flex_wrap) P(justify_content) P(align_items) P(flex_grow) P(flex_basis) P(column_gap) \
	P(row_gap) P(grid_template_columns) P(grid_template_areas) P(grid_area) P(grid_column) P(grid_row) P(content) P(vertical_align) P(clip) P(grid_auto_flow) P(object_fit) \
	P(background_image) P(background_repeat) P(background_position_x) P(background_position_y) P(background_size) P(text_indent)
#define P(name) P_##name,
enum { P_custom, PROPERTIES PROPERTYCOUNT, P_margin, P_padding, P_flex, P_flex_flow, P_gap, P_grid_template, P_font_weight, P_background_color, P_text_decoration_line,
	P_list_style_type, P_clip_path, P_inset, P_overflow_x, P_overflow_y, P_margin_inline, P_padding_inline, P_margin_block, P_padding_block, P_margin_inline_start,
	P_margin_inline_end, P_padding_inline_start, P_padding_inline_end, P_max_inline_size, P_inline_size, P_place_items, P_place_content, P_grid_gap, P_transform, P_background_position, PROPERTYEND };
#undef P
#define P(name) #name,
static const char *const propertynames[]={"-",PROPERTIES "-","margin","padding","flex","flex_flow","gap","grid_template","font_weight","background_color","text_decoration_line",
	"list_style_type","clip_path","inset","overflow_x","overflow_y","margin_inline","padding_inline","margin_block","padding_block","margin_inline_start",
	"margin_inline_end","padding_inline_start","padding_inline_end","max_inline_size","inline_size","place_items","place_content","grid_gap","transform","background_position"};
#undef P
static int propertyid(const char *s,int n){
	static struct { uint hash,id; } known[256];
	if(!known[0].id){
		for(uint i=1;i<PROPERTYEND;i++){
			char name[32];int k=0;
			for(;propertynames[i][k];k++)name[k]=propertynames[i][k]=='_'?'-':propertynames[i][k];
			uint h=hash(name,k),at=h%255+1;
			while(known[at].id)at=at%255+1;
			known[at].hash=h;known[at].id=i;
		}
		known[0].id=1;
	}
	uint h=hash(s,n),at=h%255+1;
	while(known[at].id&&known[at].hash!=h)at=at%255+1;
	return known[at].id;
}
static void declared(struct css *c,int property,int strong,int raw,int v,const char *s,int n){
	if(grow(&c->declarations,&c->declarationcap,c->declarationcount+1,sizeof(*c->declarations))<0)return;
	c->declarations[c->declarationcount++]=(struct declaration){property,strong,raw,v,n,s};
}
static int token(const char **at,const char *end,const char **from){
	const char *p=*at;int nest=0;
	gap(&p,end);*from=p;
	while(p<end&&(nest>0||(!blankchar(*p)&&*p!='/'&&*p!=','))){nest+=*p=='(';nest-=*p==')';p++;}
	*at=p;return p-*from;
}
static int wordin(const char *s,int n,const char *w){
	for(int i=0,k=len(w);i+k<=n;i++)if((!i||blankchar(s[i-1]))&&begins(s+i,n-i,w)&&(i+k==n||blankchar(s[i+k])))return 1;
	return 0;
}
static int anyof(const char *v,int n,const char *const *words){for(int i=0;words[i];i++)if(wordin(v,n,words[i]))return i;return -1;}
static void backdrop(struct css *c,int id,int strong,const char *v,int n){
	static const char *const words[]={"left","center","right","top","middle","bottom",0};
	const char *p=v,*end=v+n,*from,*url=0;int all=id==P_background,at[2],set,tiles,size,sized,m,urln=0;
	for(int stop=',';stop==','&&!url;){
		at[0]=at[1]=set=size=0;tiles=ACROSS|DOWN;sized=id==P_background_size;
		do{
			m=token(&p,end,&from);stop=p<end?*p++:0;
			int k=anyof(from,m,words),number=m&&((*from>='0'&&*from<='9')||*from=='-'||*from=='.'||begins(from,m,"calc("));
			if(begins(from,m,"url(")){url=from;urln=m;}
			else if(begins(from,m,"no-repeat"))tiles=0;
			else if(begins(from,m,"repeat-"))tiles=from[7]=='x'?ACROSS:DOWN;
			else if(sized){if(!size)size=begins(from,m,"cover")?COVER:begins(from,m,"contain")?CONTAIN:number?length(from,m):0;}
			else if(k>=0||number){
				int axis=k<0||k==1?set&1:k/3;
				at[axis]=k<0?length(from,m):k%3*50*PERCENT;set|=1<<axis;
			}
			if(stop=='/')sized=1;
		}while(stop&&stop!=',');
	}
	if(set==1&&id!=P_background_position_y)at[1]=50*PERCENT;
	if(set==2)at[0]=50*PERCENT;
	if(all||id==P_background_image)declared(c,P_background_image,strong,0,!!url,url,urln);
	if(all&&!url&&!set&&!size&&tiles==(ACROSS|DOWN))return;
	if(all||id==P_background_repeat)declared(c,P_background_repeat,strong,0,tiles,v,n);
	if(all||id==P_background_position||id==P_background_position_x)declared(c,P_background_position_x,strong,0,at[0],v,n);
	if(all||id==P_background_position||id==P_background_position_y)declared(c,P_background_position_y,strong,0,at[id==P_background_position_y?set>1:1],v,n);
	if(all||id==P_background_size)declared(c,P_background_size,strong,0,size,v,n);
}
static void property(struct css *c,int id,int strong,const char *v,int n){
	const char *p=v,*end=v+n,*from;int k=0,x[4]={0};
	if(find(v,n,"var(")>=0){declared(c,id,strong,1,0,v,n);return;}
	int inherit=same(v,n,"inherit");
	switch(id){
	case P_margin:case P_padding:case P_inset:{
		while(k<4&&p<end){int m=token(&p,end,&from);if(!m)break;x[k++]=length(from,m);}
		if(!k)return;
		if(k<2)x[1]=x[0];
		if(k<3)x[2]=x[0];
		if(k<4)x[3]=x[1];
		if(id==P_inset){declared(c,P_top,strong,0,x[0],v,n);declared(c,P_right,strong,0,x[1],v,n);declared(c,P_left,strong,0,x[3],v,n);return;}
		for(int i=0;i<4;i++)declared(c,(id==P_margin?P_margin_top:P_padding_top)+i,strong,0,x[i],v,n);
		return;}
	case P_margin_inline:case P_padding_inline:case P_margin_block:case P_padding_block:{
		int to=id==P_margin_inline?P_margin_right:id==P_padding_inline?P_padding_right:id==P_margin_block?P_margin_top:P_padding_top,m=token(&p,end,&from);
		x[0]=x[1]=length(from,m);m=token(&p,end,&from);if(m)x[1]=length(from,m);
		int across=id==P_margin_inline||id==P_padding_inline;
		declared(c,to,strong,0,across?x[1]:x[0],v,n);declared(c,to+2,strong,0,across?x[0]:x[1],v,n);return;}
	case P_margin_inline_start:id=P_margin_left;break;
	case P_margin_inline_end:id=P_margin_right;break;
	case P_padding_inline_start:id=P_padding_left;break;
	case P_padding_inline_end:id=P_padding_right;break;
	case P_max_inline_size:id=P_max_width;break;
	case P_inline_size:id=P_width;break;
	case P_overflow_x:case P_overflow_y:id=P_overflow;break;
	case P_text_decoration_line:id=P_text_decoration;break;
	case P_list_style_type:id=P_list_style;break;
	case P_clip_path:id=P_clip;break;
	case P_place_items:id=P_align_items;break;
	case P_place_content:id=P_justify_content;break;
	case P_gap:case P_grid_gap:{
		int m=token(&p,end,&from);x[0]=x[1]=length(from,m);m=token(&p,end,&from);if(m)x[1]=length(from,m);
		declared(c,P_row_gap,strong,0,x[0],v,n);declared(c,P_column_gap,strong,0,x[1],v,n);return;}
	case P_flex_flow:property(c,P_flex_direction,strong,v,n);property(c,P_flex_wrap,strong,v,n);return;
	case P_flex:{
		int grows=100,basis=0,numbers=0;
		if(same(v,n,"none")||same(v,n,"initial")){grows=0;basis=AUTO;}
		else if(same(v,n,"auto"))basis=AUTO;
		else while(p<end){
			int m=token(&p,end,&from),plain=1;
			if(!m)break;
			for(int i=0;i<m;i++)plain&=(from[i]>='0'&&from[i]<='9')||from[i]=='.';
			if(plain&&numbers<2){if(!numbers++){const char *q=from;grows=decimal(&q,from+m)*100;}}
			else basis=begins(from,m,"auto")||begins(from,m,"content")?AUTO:length(from,m);
		}
		declared(c,P_flex_grow,strong,0,grows,v,n);declared(c,P_flex_basis,strong,0,basis,v,n);return;}
	case P_grid_template:{
		const char *slash=v;while(slash<end&&*slash!='/')slash++;
		if(slash<end)declared(c,P_grid_template_columns,strong,0,1,slash+1,end-slash-1);
		if(find(v,slash-v,"\"")>=0||find(v,slash-v,"'")>=0)declared(c,P_grid_template_areas,strong,0,1,v,slash-v);
		return;}
	case P_font:case P_font_weight:{
		static const char *const heavy[]={"bold","bolder","600","700","800","900",0},*const light[]={"normal","400","300","lighter","100","200","500",0};
		if(inherit)return;
		k=anyof(v,n,heavy)>=0?1:id==P_font||anyof(v,n,light)>=0?0:-1;
		if(k>=0)declared(c,P_font,strong,0,k,v,n);
		return;}
	case P_background:case P_background_color:{
		int found=UNKNOWN;
		while(p<end){
			int m=token(&p,end,&from);
			if(p<end&&(*p==','||*p=='/'))p++;
			if(!m){if(p==end)break;continue;}
			k=begins(from,m,"linear-gradient(")?1:0;
			if(k){const char *q=from+16;while(q<from+m&&found<0){const char *w;int l=token(&q,from+m-1,&w);if(l)found=colour(w,l);if(q<from+m)q++;}break;}
			k=same(from,m,"none")||same(from,m,"initial")||same(from,m,"unset")?CLEAR:colour(from,m);
			if(k!=UNKNOWN&&(k!=CLEAR||found==UNKNOWN))found=k;
		}
		if(found!=UNKNOWN&&found!=INHERIT)declared(c,P_background,strong,0,found,v,n);
		if(id==P_background&&!inherit)backdrop(c,id,strong,v,n);
		return;}
	case P_background_image:case P_background_repeat:case P_background_position:case P_background_position_x:case P_background_position_y:case P_background_size:
		if(!inherit)backdrop(c,id,strong,v,n);
		return;
	}
	switch(id){
	case P_display:{
		static const char *const words[]={"none","contents","inline","block","inline-block","flex","inline-flex","grid","inline-grid","table","inline-table","table-row-group",
			"table-header-group","table-footer-group","table-row","table-cell","list-item","flow-root","table-caption","-webkit-box","-webkit-flex","run-in",0};
		static const uchar means[]={NONE,CONTENTS,INLINE,BLOCK,ATOM,FLEX,FLEX|16,GRID,GRID|16,TABLE,TABLE|16,GROUP,GROUP,GROUP,ROW,CELL,BLOCK,BLOCK,BLOCK,BLOCK,FLEX,INLINE};
		k=anyof(v,n,words);if(k>=0)declared(c,id,strong,0,means[k],v,n);return;}
	case P_visibility:k=!inherit&&(begins(v,n,"hidden")||begins(v,n,"collapse"));if(!inherit)declared(c,id,strong,0,k,v,n);return;
	case P_opacity:declared(c,id,strong,0,n==1&&*v=='0',v,n);return;
	case P_color:k=colour(v,n);if(k!=UNKNOWN&&k!=CLEAR&&k!=CURRENT)declared(c,id,strong,0,k,v,n);return;
	case P_text_decoration:{static const char *const w[]={"none","underline",0};k=anyof(v,n,w);if(k>=0)declared(c,id,strong,0,k,v,n);return;}
	case P_text_align:{static const char *const w[]={"left","center","right","start","-webkit-center","end","justify","","-webkit-right",0};k=anyof(v,n,w);if(k>=0)declared(c,id,strong,0,k%3,v,n);return;}
	case P_text_transform:{static const char *const w[]={"none","uppercase","lowercase","capitalize",0};k=anyof(v,n,w);if(k>=0)declared(c,id,strong,0,k,v,n);return;}
	case P_white_space:{static const char *const w[]={"normal","pre","nowrap","pre-line","","pre-wrap","","","","break-spaces",0};
		k=begins(v,n,"pre-wrap")||begins(v,n,"break-spaces")?PRE:anyof(v,n,w);if(k>=0)declared(c,id,strong,0,k,v,n);return;}
	case P_list_style:{static const char *const w[]={"none","decimal","lower-alpha","upper-alpha","lower-roman","upper-roman",0};if(!inherit){k=anyof(v,n,w);declared(c,id,strong,0,k<0?0:k?2:1,v,n);}return;}
	case P_object_fit:declared(c,id,strong,0,!begins(v,n,"fill"),v,n);return;
	case P_overflow:declared(c,id,strong,0,begins(v,n,"hidden")||begins(v,n,"clip"),v,n);return;
	case P_float:declared(c,id,strong,0,begins(v,n,"left")||begins(v,n,"inline-start")?1:begins(v,n,"right")||begins(v,n,"inline-end")?2:0,v,n);return;
	case P_clear:declared(c,id,strong,0,begins(v,n,"both")?3:begins(v,n,"left")?1:begins(v,n,"right")?2:0,v,n);return;
	case P_position:declared(c,id,strong,0,begins(v,n,"absolute")||begins(v,n,"fixed")?1:begins(v,n,"relative")||begins(v,n,"sticky")?2:0,v,n);return;
	case P_flex_direction:if(find(v,n,"column")>=0||find(v,n,"row")>=0)declared(c,id,strong,0,find(v,n,"column")>=0,v,n);return;
	case P_flex_wrap:if(find(v,n,"wrap")>=0)declared(c,id,strong,0,find(v,n,"nowrap")<0,v,n);return;
	case P_justify_content:declared(c,id,strong,0,find(v,n,"space-")>=0?BETWEEN:find(v,n,"center")>=0?CENTER:find(v,n,"end")>=0||same(v,n,"right")?RIGHT:START,v,n);return;
	case P_align_items:declared(c,id,strong,0,find(v,n,"center")>=0?CENTER:find(v,n,"end")>=0?RIGHT:START,v,n);return;
	case P_flex_grow:k=decimal(&p,end)*100;declared(c,id,strong,0,k,v,n);return;
	case P_vertical_align:declared(c,id,strong,0,begins(v,n,"middle")?CENTER:begins(v,n,"bottom")?RIGHT:begins(v,n,"top")?TOP:START,v,n);return;
	case P_clip:declared(c,id,strong,0,begins(v,n,"rect(0")||begins(v,n,"rect(1px")||begins(v,n,"inset(50%")||begins(v,n,"inset(100%")||begins(v,n,"circle(0"),v,n);return;
	case P_transform:if(find(v,n,"-100%")>=0||find(v,n,"scale(0)")>=0)declared(c,P_left,strong,0,-9999,v,n);return;
	case P_grid_auto_flow:declared(c,id,strong,0,find(v,n,"column")>=0,v,n);return;
	case P_grid_template_columns:case P_grid_template_areas:case P_grid_area:case P_grid_column:case P_grid_row:case P_content:
		declared(c,id,strong,0,same(v,n,"none")||same(v,n,"auto")||same(v,n,"normal")?0:1,v,n);return;
	case P_custom:return;
	}
	if(!inherit)declared(c,id,strong,0,length(v,n),v,n);
}
static int nests;
static const char *closing(const char *s,const char *end){
	nests=0;
	for(int nest=1;s<end;s++){
		if(*s=='"'||*s=='\''){char q=*s;while(++s<end&&*s!=q)if(*s=='\\')s++;}
		else if(*s=='/'&&s+1<end&&s[1]=='*'){int k=find(s+2,end-s-2,"*/");if(k<0)return end;s+=k+3;}
		else if(*s=='{'){nest++;nests=1;}
		else if(*s=='}'&&!--nest)return s;
	}
	return end;
}
static const char *statement(const char *s,const char *end){
	for(int nest=0;s<end&&(nest>0||(*s!=';'&&*s!='{'));s++){
		if(*s=='"'||*s=='\''){char q=*s;while(++s<end&&*s!=q)if(*s=='\\')s++;if(s>=end)return end;continue;}
		nest+=*s=='(';nest-=*s==')';
	}
	return s;
}
static void declare(struct css *c,const char *s,int n){
	const char *end=s+n;
	while(s<end){
		const char *p,*v,*e;
		while(s<end&&(blankchar(*s)||*s==';'||*s=='}'))s++;
		if(end-s>1&&s[0]=='/'&&s[1]=='*'){int k=find(s+2,end-s-2,"*/");s=k<0?end:s+k+4;continue;}
		p=s;
		e=s=statement(s,end);
		if(s<end&&*s=='{'){s=closing(s+1,end);continue;}
		for(v=p;v<e&&*v!=':';v++);
		if(v==e)continue;
		int k=v-p;while(k&&blankchar(p[k-1]))k--;
		for(v++;v<e&&blankchar(*v);v++);
		int m=e-v,strong=find(v,m,"!important");
		if(strong>=0)m=strong;
		while(m&&blankchar(v[m-1]))m--;
		if(k>2&&p[0]=='-'&&p[1]=='-')declared(c,P_custom,strong>=0,0,casedhash(p,k),v,m);
		else{int id=propertyid(p,k);if(id&&m)property(c,id,strong>=0,v,m);}
	}
}

enum { ATTRIBUTE, NTH, NTHTYPE, NOT, ANY, ROOT, EMPTY, CHECKED, LINKED, TARGET, NEVER, LAST, LASTTYPE, DISABLED };
static int compound(struct css *c,const char **at,const char *end,struct compound *m,struct rule *r);
static int nametoken(const char **at,const char *end,char *d,int cap){
	const char *p=*at;int k=0;
	for(;p<end&&k<cap;p++){
		int c=lower((uchar)*p);
		if(c=='\\'&&p+1<end){
			c=*++p;
			if(hexdigit(c)>=0){int v=0;while(p<end&&hexdigit(*p)>=0)v=v*16+hexdigit(*p++);if(p==end||!blankchar(*p))p--;c=v;}
		}else if(!((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c>=128))break;
		d[k++]=c;
	}
	*at=p;return k;
}
static int addtest(struct css *c,struct test t){
	if(grow(&c->tests,&c->testcap,c->testcount+1,sizeof(*c->tests))<0)return -1;
	c->tests[c->testcount++]=t;return 0;
}
static int among(struct css *c,const char *s,const char *end,struct test *t,struct rule *r){
	static struct { struct compound c;struct rule r; } hold[64];
	static int held;
	int from=held,rc=0;
	while(s<end&&!rc){
		gap(&s,end);
		if(held==(int)COUNT(hold)){rc=-1;break;}
		int at=held++;
		hold[at].r=(struct rule){0};
		rc=compound(c,&s,end,&hold[at].c,&hold[at].r);
		gap(&s,end);
		if(s<end&&*s!=','){if(t->kind==ANY){held--;while(s<end&&*s!=',')s++;rc=0;}else rc=-1;}
		else r->weight=most(r->weight,hold[at].r.weight);
		if(s<end)s++;
	}
	int n=held-from;held=from;
	if(rc||(!n&&t->kind==NOT)||grow(&c->compounds,&c->compoundcap,c->compoundcount+n,sizeof(*c->compounds))<0)return -1;
	t->a=c->compoundcount;t->b=n;
	for(int i=0;i<n;i++)c->compounds[c->compoundcount++]=hold[from+i].c;
	return 0;
}
static void nth(const char *s,int n,struct test *t){
	const char *p=s,*end=s+n;
	gap(&p,end);
	if(begins(p,end-p,"odd")){t->a=2;t->b=1;return;}
	if(begins(p,end-p,"even")){t->a=2;t->b=0;return;}
	const char *from=p;int v=decimal(&p,end);
	if(p<end&&lower(*p)=='n'){
		if(p==from||(p==from+1&&(*from=='-'||*from=='+')))v=*from=='-'?-1:1;
		t->a=v;p++;gap(&p,end);
		if(p<end&&(*p=='+'||*p=='-')){int less=*p++=='-';gap(&p,end);v=decimal(&p,end);t->b=less?-v:v;}
	}else{t->a=0;t->b=v;}
}
static int pseudo(struct css *c,const char **at,const char *end,struct rule *r,struct test *t){
	static const struct { const char *name;int kind,b; } simple[]={
		{"root",ROOT,0},{"scope",ROOT,0},{"empty",EMPTY,0},{"checked",CHECKED,0},{"link",LINKED,0},{"any-link",LINKED,0},{"target",TARGET,0},{"first-child",NTH,1},
		{"last-child",LAST,0},{"first-of-type",NTHTYPE,1},{"last-of-type",LASTTYPE,0},{"disabled",DISABLED,0},{"hover",NEVER,0},{"active",NEVER,0},{"focus",NEVER,0},
		{"focus-visible",NEVER,0},{"focus-within",NEVER,0},{"visited",NEVER,0},{"popover-open",NEVER,0},{"fullscreen",NEVER,0},{"modal",NEVER,0},{"autofill",NEVER,0},
		{"playing",NEVER,0},{"defined",ANY,0},{"enabled",ANY,0}
	};
	char name[48];const char *p=*at+1;int twice=p<end&&*p==':';
	p+=twice;
	int k=nametoken(&p,end,name,sizeof(name));
	if(!k)return -1;
	if(same(name,k,"before")||same(name,k,"after")){r->pseudo=1+(name[0]=='a');*at=p;return 0;}
	if(twice)return -1;
	*t=(struct test){0};
	r->weight+=1<<8;
	if(p<end&&*p=='('){
		const char *from=p+1;int nest=0;
		do{nest+=*p=='(';nest-=*p++==')';}while(p<end&&nest);
		const char *last=p-!nest;
		*at=p;
		struct rule inside={0};
		if(same(name,k,"not")){t->kind=NOT;r->weight-=1<<8;if(among(c,from,last,t,&inside)<0)return -1;}
		else if(same(name,k,"is")||same(name,k,"where")||same(name,k,"matches")||same(name,k,"-webkit-any")){
			t->kind=ANY;r->weight-=1<<8;if(among(c,from,last,t,&inside)<0)return -1;
			if(name[0]=='w')inside.weight=0;
		}else if(same(name,k,"nth-child")){t->kind=NTH;nth(from,last-from,t);}
		else if(same(name,k,"nth-of-type")){t->kind=NTHTYPE;nth(from,last-from,t);}
		else return -1;
		r->weight+=inside.weight;
		return 1;
	}
	*at=p;
	if(same(name,k,"only-child")){t[0]=(struct test){.kind=NTH,.b=1};t[1]=(struct test){.kind=LAST};return 2;}
	for(uint i=0;i<COUNT(simple);i++)if(same(name,k,simple[i].name)){
		if(simple[i].kind==ANY)return 0;
		t->kind=simple[i].kind;t->b=simple[i].b;return 1;
	}
	return -1;
}
static int compound(struct css *c,const char **at,const char *end,struct compound *m,struct rule *r){
	char name[128];const char *p=*at,*start=p;
	*m=(struct compound){.class=c->namecount,.test=c->testcount};
	uint listed[16];int count=0;struct test tests[12];int testing=0;
	while(p<end&&!blankchar(*p)&&*p!='>'&&*p!='+'&&*p!='~'&&*p!=','&&*p!=')'){
		if(*p=='*'){p++;continue;}
		if(*p=='.'||*p=='#'){
			int kind=*p++,k=nametoken(&p,end,name,sizeof(name));
			if(!k)return -1;
			if(kind=='#'){m->id=hash(name,k);r->weight+=1<<16;}
			else{if(count==(int)COUNT(listed))return -1;listed[count++]=hash(name,k);r->weight+=1<<8;}
		}else if(*p=='['){
			struct test t={.kind=ATTRIBUTE};
			for(p++;p<end&&blankchar(*p);p++);
			int k=nametoken(&p,end,name,sizeof(name));
			t.name=hash(name,k);gap(&p,end);
			if(p<end&&*p!=']'){
				if(*p!='=')t.a=*p++;
				else t.a='=';
				if(p>=end||*p++!='=')return -1;
				gap(&p,end);
				char q=p<end&&(*p=='"'||*p=='\'')?*p++:0;
				t.value.s=p;while(p<end&&(q?*p!=q:*p!=']'&&!blankchar(*p)))p++;
				t.value.n=p-t.value.s;
				while(p<end&&*p!=']')p++;
			}
			if(!k||p++>=end||testing==(int)COUNT(tests))return -1;
			tests[testing++]=t;r->weight+=1<<8;
		}else if(*p==':'){
			if(testing+2>(int)COUNT(tests))return -1;
			int k=pseudo(c,&p,end,r,tests+testing);
			if(k<0)return -1;
			testing+=k;
		}else{
			int k=nametoken(&p,end,name,sizeof(name));
			if(!k||m->tag)return -1;
			m->tag=tagid(name,k);r->weight++;
		}
	}
	if(p==start)return -1;
	if(grow(&c->names,&c->namecap,c->namecount+count,sizeof(uint))<0)return -1;
	m->class=c->namecount;m->classes=count;m->test=c->testcount;m->tests=testing;
	for(int i=0;i<count;i++)c->names[c->namecount++]=listed[i];
	for(int i=0;i<testing;i++)if(addtest(c,tests[i])<0)return -1;
	*at=p;return 0;
}
static int selector(struct css *c,struct rule *r,const char *s,int n){
	struct compound parts[24];const char *p=s,*end=s+n;int k=0;char joint=0;
	for(;;){
		int apart=p<end&&blankchar(*p);
		gap(&p,end);
		if(p==end)break;
		if(*p=='>'||*p=='+'||*p=='~'){joint=*p++;continue;}
		if(k&&!joint&&apart)joint=' ';
		if(k==(int)COUNT(parts)||compound(c,&p,end,parts+k,r)<0)return -1;
		parts[k++].joint=joint;joint=0;
	}
	if(!k||joint||grow(&c->compounds,&c->compoundcap,c->compoundcount+k,sizeof(*c->compounds))<0)return -1;
	r->compound=c->compoundcount;r->compounds=k;
	while(k--)c->compounds[c->compoundcount++]=parts[k];
	struct compound *m=c->compounds+r->compound;
	r->key=m->id?m->id:m->classes?c->names[m->class]:m->tag;
	return 0;
}
static int pixelsof(const char **at,const char *end){return measured(sum(at,end))*100;}
static int compare(int a,const char **at,const char *end,int *result){
	const char *p=*at;
	gap(&p,end);
	if(p==end||(*p!='<'&&*p!='>'))return a;
	int more=*p++=='>',equals=p<end&&*p=='=';
	if(equals)p++;
	gap(&p,end);
	int b=begins(p,end-p,"width")?(p+=5,width*1200):pixelsof(&p,end);
	*result&=(more?a>b:a<b)||(equals&&a==b);*at=p;return b;
}
static int feature(const char *s,int n){
	const char *end=s+n;int here=width*1200,yes=1;
	gap(&s,end);
	n=end-s;
	if(begins(s,n,"min-width:")){s+=10;return here>=pixelsof(&s,end);}
	if(begins(s,n,"max-width:")){s+=10;return here<=pixelsof(&s,end);}
	if(begins(s,n,"width")||(n&&(*s=='.'||(*s>='0'&&*s<='9')))){
		int a=*s=='w'?(s+=5,here):pixelsof(&s,end);
		a=compare(a,&s,end,&yes);compare(a,&s,end,&yes);return yes;
	}
	if(begins(s,n,"prefers-color-scheme")){int asks=find(s,n,"dark")>=0;if(asks&&dark)scheme=1;return asks==dark;}
	if(begins(s,n,"prefers-reduced-motion"))return find(s,n,"no-pref")<0;
	if(begins(s,n,"hover")||begins(s,n,"any-hover"))return find(s,n,"none")<0;
	return begins(s,n,"min-height")||(begins(s,n,"pointer")&&find(s,n,"fine")>=0)||find(s,n,"landscape")>=0;
}
static int media(const char *s,int n){
	int any=0,ok=1,not=0;
	for(int i=0;i<=n;){
		if(i==n||s[i]==','){any|=ok^not;ok=1;not=0;if(i++==n)break;continue;}
		if(blankchar(s[i])){i++;continue;}
		int k=i;
		if(s[i]=='('){
			for(int nest=0;i<n;){nest+=s[i]=='(';nest-=s[i++]==')';if(!nest)break;}
			nested++;
			ok&=nested<32&&(s[k+1]=='('||begins(s+k+1,i-k-1,"not ")?media(s+k+1,i-k-2):feature(s+k+1,i-k-2));
			nested--;
			continue;
		}
		while(i<n&&!blankchar(s[i])&&s[i]!='('&&s[i]!=',')i++;
		if(same(s+k,i-k,"not"))not=1;
		else if(same(s+k,i-k,"or")){any|=ok^not;ok=1;not=0;}
		else if(!same(s+k,i-k,"and")&&!same(s+k,i-k,"only")&&!same(s+k,i-k,"screen")&&!same(s+k,i-k,"all"))ok=0;
	}
	return any;
}
static int listend(const char *s,int n,int i){
	for(int nest=0;i<n&&(s[i]!=','||nest>0);i++){nest+=s[i]=='('||s[i]=='[';nest-=s[i]==')'||s[i]==']';}
	return i;
}
static void stylesheet(struct css *c,const char *s,int n);
static void unnest(struct css *c,const char *head,int heads,const char *s,const char *end){
	static int deep;struct text t={0},inner={0};
	if(deep==8||c->textsize>4<<20)return;
	add(&t,head,heads);adds(&t,"{");
	while(s<end){
		while(s<end&&(blankchar(*s)||*s==';'||*s=='}'))s++;
		if(end-s>1&&s[0]=='/'&&s[1]=='*'){int k=find(s+2,end-s-2,"*/");s=k<0?end:s+k+4;continue;}
		const char *from=s;
		s=statement(s,end);
		int k=s-from;
		if(s==end||*s==';'){add(&t,from,k);adds(&t,";");continue;}
		const char *body=++s;
		s=closing(s,end);
		if(*from=='@'){add(&inner,from,k);adds(&inner,"{");add(&inner,head,heads);}
		else for(int i=0;i<k;i++){
			int stop=listend(from,k,i),refers=find(from+i,stop-i,"&")>=0;
			for(int j=0;j<heads;j++){
				int last=listend(head,heads,j);
				if(i||j)adds(&inner,",");
				if(!refers){add(&inner,head+j,last-j);adds(&inner," ");}
				for(int m=i;m<stop;m++)if(from[m]=='&')add(&inner,head+j,last-j);else add(&inner,from+m,1);
				j=last;
			}
			i=stop;
		}
		adds(&inner,"{");add(&inner,body,s-body);adds(&inner,*from=='@'?"}}":"}");
	}
	adds(&t,"}");
	if(inner.n)add(&t,inner.s,inner.n);
	free(inner.s);
	if(!t.s||grow(&c->texts,&c->textcap,c->textcount+1,sizeof(*c->texts))<0){free(t.s);return;}
	c->texts[c->textcount++]=t.s;c->textsize+=t.n;
	deep++;stylesheet(c,t.s,t.n);deep--;
}
static void stylesheet(struct css *c,const char *s,int n){
	const char *end=s+n;
	while(s<end){
		while(s<end&&(blankchar(*s)||*s=='}'))s++;
		if(end-s>1&&s[0]=='/'&&s[1]=='*'){int k=find(s+2,end-s-2,"*/");s=k<0?end:s+k+4;continue;}
		if(end-s>3&&s[0]=='<'&&s[1]=='!'){s+=4;continue;}
		const char *head=s;
		while(s<end&&*s!='{'&&*s!=';'){if(*s=='"'||*s=='\''){char q=*s;while(++s<end&&*s!=q);if(s==end)break;}s++;}
		if(s==end)return;
		int heads=s-head;
		if(*s++==';')continue;
		if(*head=='@'&&(begins(head,heads,"@media")?media(head+6,heads-6):begins(head,heads,"@supports")?find(head,heads,"not")<0:begins(head,heads,"@layer")))continue;
		const char *body=s;
		s=closing(s,end);
		if(*head=='@')continue;
		if(nests){unnest(c,head,heads,body,s);continue;}
		struct rule r={.declaration=c->declarationcount};
		declare(c,body,s-body);
		r.declarations=c->declarationcount-r.declaration;
		if(!r.declarations)continue;
		for(int i=0;i<r.declarations;i++){struct declaration *d=c->declarations+r.declaration+i;r.strong|=d->strong;r.custom|=d->property==P_custom;}
		for(int k=0,i;k<heads;k=i+1){
			struct rule one=r;
			i=listend(head,heads,k);
			if(selector(c,&one,head+k,i-k)==0&&grow(&c->rules,&c->rulecap,c->rulecount+1,sizeof(*c->rules))==0)c->rules[c->rulecount++]=one;
		}
	}
}
static void forgetcss(struct css *c){while(c->textcount)free(c->texts[--c->textcount]);free(c->texts);free(c->compounds);free(c->tests);free(c->names);free(c->declarations);free(c->rules);*c=(struct css){0};}

static int element(int n){while(n&&!nodes[n].tag)n=nodes[n].next;return n;}
static int matches(const struct css *c,const struct compound *m,int n);
static int turnof(int at,const struct test *t){
	int from=at-t->b;
	return t->a?from%t->a==0&&from/t->a>=0:!from;
}
static int passes(const struct css *c,const struct test *t,int n){
	const struct node *e=nodes+n;int k=0;
	switch(t->kind){
	case ATTRIBUTE:{
		const struct attribute *a=attributes+e->at;
		if(t->name==hash("open",4)&&e->tag==T_details)return e->item&&items[e->item-1].checked;
		while(k<e->n&&a[k].name!=t->name)k++;
		if(k==e->n)return 0;
		if(!t->a)return 1;
		a+=k;
		const char *v=t->value.s;int m=t->value.n;
		if(t->a!='='&&t->a!='|'&&!m)return 0;
		switch(t->a){
		case '=':return a->n==m&&hash(a->value,m)==hash(v,m);
		case '^':return a->n>=m&&hash(a->value,m)==hash(v,m);
		case '$':return a->n>=m&&hash(a->value+a->n-m,m)==hash(v,m);
		case '|':return a->n>=m&&hash(a->value,m)==hash(v,m)&&(a->n==m||a->value[m]=='-');
		}
		uint want=hash(v,m);
		for(k=0;k+m<=a->n;k++)if(hash(a->value+k,m)==want&&(t->a=='*'||((!k||blankchar(a->value[k-1]))&&(k+m==a->n||blankchar(a->value[k+m])))))return 1;
		return 0;}
	case NTH:return turnof(e->nth,t);
	case NTHTYPE:for(int i=element(nodes[e->parent].child);i;i=element(nodes[i].next)){k+=nodes[i].tag==e->tag;if(i==n)break;}return turnof(k,t);
	case LAST:return !element(e->next);
	case LASTTYPE:for(k=element(e->next);k&&nodes[k].tag!=e->tag;)k=element(nodes[k].next);return !k;
	case NOT:case ANY:for(;k<t->b;k++)if(matches(c,c->compounds+t->a+k,n))return t->kind==ANY;return t->kind==NOT;
	case ROOT:return e->tag==T_html;
	case EMPTY:return !e->child;
	case CHECKED:checking=1;return e->item&&(items[e->item-1].kind==K_CHECK||items[e->item-1].kind==K_RADIO)&&items[e->item-1].checked;
	case LINKED:return e->tag==T_a&&attribute(n,"href");
	case TARGET:return fragment&&e->id==fragment;
	case DISABLED:return !!attribute(n,"disabled");
	}
	return 0;
}
static int matches(const struct css *c,const struct compound *m,int n){
	const struct node *e=nodes+n;
	if((m->tag&&m->tag!=e->tag)||(m->id&&m->id!=e->id)||m->classes>e->classes)return 0;
	for(int i=0;i<m->classes;i++){
		int k=0;while(k<e->classes&&classes[e->class+k]!=c->names[m->class+i])k++;
		if(k==e->classes)return 0;
	}
	for(int i=0;i<m->tests;i++)if(!passes(c,c->tests+m->test+i,n))return 0;
	return 1;
}
static int applies(const struct css *c,const struct compound *m,int left,int n){
	if(!matches(c,m,n))return 0;
	while(--left){
		int joint=m++->joint;
		if(joint=='>')return (n=nodes[n].parent)&&applies(c,m,left,n);
		if(joint==' '){
			while((n=nodes[n].parent))if(applies(c,m,left,n))return 1;
			return 0;
		}
		int before=0;
		for(int i=element(nodes[nodes[n].parent].child);i&&i!=n;i=element(nodes[i].next)){
			if(joint=='~'&&applies(c,m,left,i))return 1;
			before=i;
		}
		return joint=='+'&&before&&applies(c,m,left,before);
	}
	return 1;
}
static void addrules(struct css *c){
	for(int i=0;i<c->rulecount;i++){
		struct rule *r=c->rules+i;int *head=buckets+r->key%BUCKETS;
		r->css=c;
		if(grow(&chain,&chaincap,chaincount+1,sizeof(*chain))<0)return;
		r->order=chaincount;r->next=*head;chain[chaincount++]=r;*head=chaincount;
	}
}

static struct variable { uint name;int scope,n;const char *s; } *variables;
static int variablecount,variablecap,*scopes,scopecount,scopecap;
static struct variable *variable(uint name,int scope){
	uint at=mix(name,scope)%variablecap;
	while(variables[at].scope&&(variables[at].name!=name||variables[at].scope!=scope))at=(at+1)%variablecap;
	return variables+at;
}
static void setvariable(uint name,int scope,const char *s,int n){
	if(variablecount*2>=variablecap){
		int cap=variablecap?variablecap*2+1:255;struct variable *old=variables;
		if(!(variables=calloc(cap,sizeof(*variables)))){variables=old;full=1;return;}
		int was=variablecap;variablecap=cap;
		for(int i=0;i<was;i++)if(old[i].scope)*variable(old[i].name,old[i].scope)=old[i];
		free(old);
	}
	struct variable *v=variable(name,scope);
	variablecount+=!v->scope;*v=(struct variable){name,scope,n,s};
}
static int expand(char *d,int cap,const char *s,int n,int scope,int deep){
	int k=0;const char *end=s+n;
	while(s<end){
		if(!begins(s,end-s,"var(")){if(k+1>=cap)return -1;d[k++]=*s++;continue;}
		const char *name,*fallback=0;int nest=1;
		for(s+=4;s<end&&blankchar(*s);)s++;
		for(name=s;s<end&&*s!=','&&*s!=')'&&!blankchar(*s);)s++;
		uint h=casedhash(name,s-name);
		gap(&s,end);
		if(s<end&&*s==',')fallback=++s;
		for(;s<end;s++){nest+=*s=='(';nest-=*s==')';if(!nest)break;}
		struct variable *v=0;
		for(int at=scope;at&&variablecap;at=scopes[at])if((v=variable(h,at))->scope)break;else v=0;
		int got=deep>12?-1:v?expand(d+k,cap-k,v->s,v->n,scope,deep+1):-1;
		if(got<0&&fallback&&deep<=12)got=expand(d+k,cap-k,fallback,s-fallback,scope,deep+1);
		if(got<0)return -1;
		k+=got;
		if(s<end)s++;
	}
	return k;
}
static int addpiece(const char *s,int n){
	if(grow(&pieces,&piececap,piececount+1,sizeof(*pieces))<0)return 0;
	pieces[piececount]=(struct piece){s,n};return piececount++;
}
static int picture(const char *url,uint key,int wall){
	for(int i=0;i<picturecount;i++)if(pictures[i].key==key&&eq(pictures[i].url,url))return i+1;
	char *own=grow(&pictures,&picturecap,picturecount+1,sizeof(*pictures))<0?0:duplicate(url);
	if(!own)return 0;
	pictures[picturecount++]=(struct picture){.url=own,.key=key,.spot=-1,.wall=wall,.common=CLEAR};return picturecount;
}
static const char *sheeturl;
static int wallpaper(const char *s,int n){
	char held[URLMAX];
	for(s+=4,n-=5;n>0&&(blankchar(*s)||*s=='"'||*s=='\'');s++)n--;
	while(n>0&&(blankchar(s[n-1])||s[n-1]=='"'||s[n-1]=='\''))n--;
	if(n<1||n>=URLMAX||begins(s,n,"data:"))return 0;
	copybytes(scratch,s,n);scratch[n]=0;
	copystr(held,sizeof(held),base);
	if(sheeturl)copystr(base,sizeof(base),sheeturl);
	int found=resolve(scratch,joined,sizeof(joined))==0;
	copystr(base,sizeof(base),held);
	return found?picture(joined,hash(joined,len(joined)),1):0;
}
static void apply(struct style *s,const struct declaration *d,int after){
	int v=d->v;
	if(after&&d->property==P_clear)s->clear|=v?4:0;
	if(after&&d->property!=P_content&&d->property!=P_display)return;
	switch(d->property){
	case P_display:if(after){if(!v){if(after==1)s->before=0;else s->after=0;}}else{s->display=v&15;s->inner=v>>4;}return;
	case P_visibility:s->flags=v?s->flags|HIDE:s->flags&~HIDE;return;
	case P_opacity:s->faded=v;return;
	case P_color:if(v>=0)s->fg=v;return;
	case P_background:s->bg=v==CURRENT?s->fg:v;return;
	case P_background_image:s->wall=v?wallpaper(d->s,d->n):0;return;
	case P_background_repeat:s->tiles=v;return;
	case P_background_position_x:s->wallx=v;return;
	case P_background_position_y:s->wally=v;return;
	case P_background_size:s->wallw=v;return;
	case P_text_indent:s->indent=(short)v<=-200;return;
	case P_font:s->flags=v?s->flags|BOLD:s->flags&~BOLD;return;
	case P_text_decoration:s->flags=v?s->flags|UNDER:s->flags&~UNDER;return;
	case P_text_align:s->align=v;return;
	case P_text_transform:s->change=v;return;
	case P_white_space:s->space=v;return;
	case P_list_style:s->flags=(s->flags&~(BARE|NUMBER))|(!v?0:v==1?BARE:NUMBER);return;
	case P_width:s->w=v;return;
	case P_min_width:s->least=v;return;
	case P_max_width:s->most=v;return;
	case P_height:s->h=v;return;
	case P_max_height:if(v)s->highest=v;else s->h=0;return;
	case P_object_fit:s->fit=v;return;
	case P_overflow:s->cut=v;return;
	case P_margin_top:case P_margin_right:case P_margin_bottom:case P_margin_left:s->margin[d->property-P_margin_top]=v;return;
	case P_padding_top:case P_padding_right:case P_padding_bottom:case P_padding_left:s->padding[d->property-P_padding_top]=v;return;
	case P_float:s->aside=v;return;
	case P_clear:s->clear=(s->clear&4)|v;return;
	case P_position:s->off=v;return;
	case P_left:s->left=v;return;
	case P_right:s->right=v;return;
	case P_top:s->top=v;return;
	case P_flex_direction:s->down=v;return;
	case P_flex_wrap:s->wrap=v;return;
	case P_justify_content:s->justify=v;return;
	case P_align_items:s->centre=v;return;
	case P_flex_grow:s->grow=clamp(v,0,30000);return;
	case P_flex_basis:s->basis=v;return;
	case P_column_gap:s->gapx=v;return;
	case P_row_gap:s->gapy=v;return;
	case P_vertical_align:s->valign=v;return;
	case P_clip:if(v)s->display=NONE;return;
	case P_grid_auto_flow:s->down=v?2:s->down;return;
	case P_grid_template_columns:s->columns=v?addpiece(d->s,d->n):0;return;
	case P_grid_template_areas:s->areas=v?addpiece(d->s,d->n):0;return;
	case P_grid_area:s->area=v?addpiece(d->s,d->n):0;return;
	case P_grid_column:s->column=v?addpiece(d->s,d->n):0;return;
	case P_grid_row:s->row=v?addpiece(d->s,d->n):0;return;
	case P_content:{
		int at=v&&d->n>2&&(d->s[0]=='"'||d->s[0]=='\'')?addpiece(d->s,d->n):0;
		if(after==1)s->before=at;else if(after==2)s->after=at;
		return;}
	}
}
static char **owned;
static int ownedcount,ownedcap;
static void applied(struct style *s,struct css *c,int from,int n,int strong,int after){
	static char copy[4096];
	sheeturl=c->url;
	for(int i=from;i<from+n;i++){
		struct declaration *d=c->declarations+i;
		if(d->strong!=strong||!d->property)continue;
		if(!d->raw){apply(s,d,after);continue;}
		int k=expand(copy,sizeof(copy),d->s,d->n,s->scope,0);
		if(k<0)continue;
		const char *text=copy;
		if(d->property==P_grid_template_columns||d->property==P_grid_template_areas||d->property==P_grid_template||d->property==P_grid_area||d->property==P_content){
			char *own=grow(&owned,&ownedcap,ownedcount+1,sizeof(*owned))<0?0:malloc(k+1);
			if(!own)continue;
			copybytes(own,copy,k);text=owned[ownedcount++]=own;
		}
		scrap.declarationcount=0;
		property(&scrap,d->property,strong,text,k);
		for(int j=0;j<scrap.declarationcount;j++)if(!scrap.declarations[j].raw)apply(s,scrap.declarations+j,after);
	}
}
static int tint(int n,const char *name){
	char text[16]="#";
	int k=value(n,name,text+1,sizeof(text)-1),v=k<1?UNKNOWN:colour(text+1,k);
	return v==UNKNOWN&&k==6?colour(text,7):v;
}
static void natural(int n,struct style *s){
	uint t=nodes[n].tag;int up=nodes[n].parent;char text[64];
	int listed=0;
	if(isblock(t))s->display=BLOCK;
	switch(t){
	case T_head:case T_script:case T_style:case T_template:case T_title:case T_map:case T_area:case T_datalist:case T_noembed:case T_param:case T_source:case T_track:case T_base:
	case T_link:case T_meta:case T_canvas:case T_svg:case T_col:case T_colgroup:case T_rp:s->display=NONE;return;
	case T_dialog:if(!attribute(n,"open"))s->display=NONE;break;
	case T_table:s->display=TABLE;s->align=START;s->flags&=~(BOLD|MIDDLE);break;
	case T_caption:s->display=BLOCK;s->align=CENTER;break;
	case T_thead:case T_tbody:case T_tfoot:s->display=GROUP;break;
	case T_tr:s->display=ROW;break;
	case T_th:s->flags|=BOLD;s->display=CELL;s->valign=CENTER;break;
	case T_td:s->display=CELL;s->valign=CENTER;break;
	case T_h1:case T_h2:case T_h3:case T_h4:case T_h5:case T_h6:s->flags|=BOLD;s->margin[0]=s->margin[2]=16;break;
	case T_p:case T_fieldset:s->margin[0]=s->margin[2]=16;break;
	case T_pre:case T_listing:case T_xmp:s->space=PRE;s->margin[0]=s->margin[2]=16;break;
	case T_blockquote:s->margin[0]=s->margin[2]=16;s->margin[3]=s->margin[1]=32;break;
	case T_figure:s->margin[0]=s->margin[2]=16;break;
	case T_dd:s->margin[3]=32;break;
	case T_ul:case T_ol:case T_menu:case T_dir:
		for(int i=up;i&&!listed;i=nodes[i].parent)listed=nodes[i].tag==T_ul||nodes[i].tag==T_ol;
		if(!listed)s->margin[0]=s->margin[2]=16;
		s->padding[3]=32;s->flags=(s->flags&~(NUMBER|BARE))|(t==T_ol?NUMBER:0);
		if(is(n,"type","none"))s->flags|=BARE;
		break;
	case T_dl:s->margin[0]=s->margin[2]=16;break;
	case T_center:s->align=CENTER;s->flags|=MIDDLE;break;
	case T_b:case T_strong:s->flags|=BOLD;break;
	case T_u:case T_ins:s->flags|=UNDER;break;
	case T_nobr:s->space=NOWRAP;break;
	case T_mark:s->bg=0xffff00;s->fg=0;break;
	case T_a:if(attribute(n,"href"))s->flags|=UNDER;break;
	case T_button:s->flags&=~UNDER;break;
	}
	if(!nodes[n].n)return;
	if(value(n,"align",text,sizeof(text))>0){
		int a=begins(text,64,"center")||begins(text,64,"middle")?CENTER:begins(text,64,"right")?RIGHT:START;
		if(t==T_table||t==T_img||t==T_iframe){
			if(a==CENTER&&t==T_table)s->margin[1]=s->margin[3]=AUTO;
			else if(a==RIGHT||begins(text,64,"left"))s->aside=a==RIGHT?2:1;
		}else{s->align=a;if(t==T_div||t==T_td||t==T_th)s->flags=a==CENTER?s->flags|MIDDLE:s->flags&~MIDDLE;}
	}
	if(value(n,"valign",text,sizeof(text))>0)s->valign=begins(text,64,"top")?START:begins(text,64,"bottom")?RIGHT:CENTER;
	if(attribute(n,"nowrap"))s->space=NOWRAP;
	int v=tint(n,"bgcolor");
	if(v>=0)s->bg=v;
	if((t==T_body||t==T_table||t==T_td||t==T_th)&&value(n,"background",scratch,sizeof(scratch))>0&&resolve(scratch,joined,sizeof(joined))==0)s->wall=picture(joined,hash(joined,len(joined)),1);
	if((v=t==T_font?tint(n,"color"):t==T_body?tint(n,"text"):-1)>=0)s->fg=v;
	struct attribute *a=t==T_table||t==T_td||t==T_th||t==T_img||t==T_hr?attribute(n,"width"):0;
	if(a&&(v=length(a->value,a->n))>0)s->w=v;
	if(attribute(n,"hidden")||attribute(n,"popover"))s->display=NONE;
}
static int light(int rgb){return ((rgb>>16)*3+(rgb>>8&255)*6+(rgb&255))/10;}
static int shown(int rgb){
	if(rgb<0||!dark||scheme)return rgb;
	int r=rgb>>16,g=rgb>>8&255,b=rgb&255,turn=255-most(r,most(g,b))-least(r,least(g,b));
	return (r+turn)<<16|(g+turn)<<8|(b+turn);
}
static int neutral(int rgb){int r=rgb>>16,g=rgb>>8&255,b=rgb&255;return most(r,most(g,b))-least(r,least(g,b))<28;}
static int cube(int rgb){return 16+((rgb>>16)+25)/51*36+((rgb>>8&255)+25)/51*6+((rgb&255)+25)/51;}
static int tone(int rgb){
	if(rgb<0||plaincolours)return 0;
	rgb=shown(rgb);
	int l=light(rgb);
	if(neutral(rgb)&&(dark?l<44:l>242))return 0;
	return !dark&&neutral(rgb)&&l>188?FACE:cube(rgb);
}
static int ink(int fg,int paper){
	if(plaincolours)return 0;
	int back=tone(paper),under=back==0?dark?28:228:back==FACE?200:light(shown(paper));
	fg=shown(fg);
	if(fg<0||(neutral(fg)&&(under<128?light(fg)>190:light(fg)<90))||(light(fg)>under?light(fg)-under:under-light(fg))<72)return (under<128)==dark?0:under<128?231:16;
	return cube(fg);
}
static int shutfold(int n){return nodes[n].tag==T_details&&nodes[n].item&&!items[nodes[n].item-1].checked;}
static void cascade(int n){
	struct node *e=nodes+n;struct style *s=styles+n,*up=styles+e->parent;
	*s=(struct style){.fg=up->fg,.bg=CLEAR,.paper=up->paper,.w=AUTO,.least=AUTO,.most=AUTO,.h=AUTO,.highest=AUTO,.basis=AUTO,.gapx=AUTO,.gapy=AUTO,.left=AUTO,.right=AUTO,.top=AUTO,.item=up->item,.scope=up->scope,.min=-1,
		.flags=up->flags&~(INSIDE|OWNPAPER),.display=INLINE,.align=up->align,.space=up->space,.change=up->change,.tiles=ACROSS|DOWN,.indent=up->indent};
	if(!e->tag){if(shutfold(e->parent))s->display=NONE;return;}
	if(!up->display&&e->parent){s->display=NONE;return;}
	natural(n,s);
	uint tag=e->tag;
	if(!s->display&&tag!=T_dialog&&tag!=T_noembed&&!(tag==T_svg||tag==T_canvas)&&!attribute(n,"hidden"))return;
	struct rule *hits[512];int hit=0,custom=0,strong=0;
	for(int k=-3;k<e->classes;k++){
		uint key=k==-3?0:k==-2?tag:k==-1?e->id:classes[e->class+k];
		if(!key&&k!=-3)continue;
		for(int i=buckets[key%BUCKETS];i&&hit<(int)COUNT(hits);i=chain[i-1]->next){
			struct rule *r=chain[i-1];
			if(r->key!=key||!applies(r->css,r->css->compounds+r->compound,r->compounds,n))continue;
			int at=hit++;
			for(;at&&(hits[at-1]->weight>r->weight||(hits[at-1]->weight==r->weight&&hits[at-1]->order>r->order));at--)hits[at]=hits[at-1];
			hits[at]=r;custom|=r->custom&&!r->pseudo;strong|=r->strong;
		}
	}
	struct attribute *own=attribute(n,"style");
	int inlined=inner.declarationcount,inlines=0;
	if(own){declare(&inner,own->value,own->n);inlines=inner.declarationcount-inlined;for(int i=0;i<inlines;i++)custom|=!inner.declarations[inlined+i].property;}
	if(custom&&grow(&scopes,&scopecap,scopecount+1,sizeof(int))==0){
		scopes[scopecount]=s->scope;s->scope=scopecount++;
		for(int pass=0;pass<2;pass++)for(int i=0;i<=hit;i++){
			struct css *c=i<hit?hits[i]->css:&inner;int from=i<hit?hits[i]->declaration:inlined,k=i<hit?hits[i]->custom&&!hits[i]->pseudo?hits[i]->declarations:0:inlines;
			for(int j=from;j<from+k;j++){struct declaration *d=c->declarations+j;if(!d->property&&d->strong==pass)setvariable(d->v,s->scope,d->s,d->n);}
		}
	}
	for(int pass=0;pass<=strong+(inlines>0)&&pass<2;pass++){
		for(int i=0;i<hit;i++)if(!pass||hits[i]->strong)applied(s,hits[i]->css,hits[i]->declaration,hits[i]->declarations,pass,hits[i]->pseudo);
		applied(s,&inner,inlined,inlines,pass,0);
	}
	if(tag==T_html||tag==T_body){if(!s->display)s->display=BLOCK;s->flags&=~HIDE;s->faded=0;s->most=AUTO;}
	if(s->off==1){
		if(s->faded||(s->left!=AUTO&&(s->left<=-200||share(s->left)<=-100))||(s->top!=AUTO&&(s->top<=-30||share(s->top)<=-100))||((s->w!=AUTO&&s->w<=1)&&(s->h!=AUTO&&s->h<=1)))s->display=NONE;
		s->aside=0;
	}
	if(s->cut&&(s->h==0||(s->h==1&&s->w!=AUTO&&s->w<=1)))s->display=NONE;
	if(up->display==FLEX||up->display==GRID)s->aside=0;
	if((s->aside||up->display==FLEX||up->display==GRID)&&(s->display==INLINE||s->display==ATOM))s->display=BLOCK;
	if(tag==T_summary&&nodes[e->parent].tag==T_details)s->item=nodes[e->parent].item;
	else if(shutfold(e->parent))s->display=NONE;
	else if(e->item)s->item=e->item;
	if(s->wall&&(s->wallw<0||share(s->wallw)))s->wall=picture(pictures[s->wall-1].url,mix(pictures[s->wall-1].key,n),1);
	struct picture *p=s->wall?pictures+s->wall-1:0;
	if(p&&(!graphic||textonly||plaincolours||p->ready<0||(dark&&!scheme)))s->wall=0;
	else if(p&&p->common>=0&&(s->tiles==(ACROSS|DOWN)||s->wallw==COVER))s->bg=p->common;
	if(s->bg>=0){s->paper=s->bg;s->flags|=OWNPAPER;}
	s->tone=tone(s->paper);s->ink=ink(s->fg,s->paper);
	int inside=s->display==INLINE||(s->display==ATOM&&s->w==AUTO);
	s->mark=inside?s->tone!=up->tone?s->tone:up->mark:0;
	if(tag==T_button||up->tight){
		s->tight=1;
		if(s->display!=INLINE&&s->display&&tag!=T_button)s->margin[1]=s->margin[3]=8;
		if(s->display)s->display=INLINE;
	}
}
static void cascadeall(void){
	if(grow(&styles,&stylecap,nodecount,sizeof(*styles))<0){nodecount=1;return;}
	styles[0]=(struct style){.fg=CLEAR,.bg=CLEAR,.paper=CLEAR,.w=AUTO,.least=AUTO,.most=AUTO,.display=BLOCK,.min=-1};
	for(int n=1;n<nodecount;n++)cascade(n);
	for(int n=nodecount-1;n>0;n--){
		struct style *s=styles+n;
		if(s->display&&s->display!=INLINE&&s->display!=CONTENTS&&!s->aside&&!(s->display==ATOM&&!s->blocks)&&!(s->inner&&s->display==FLEX))s->blocks=1;
		if(s->display&&s->blocks)styles[nodes[n].parent].blocks=1;
	}
}

static int columnsof(uint cp){return cp>=0x1100?mx_cpwidth(cp):1;}
static void bounds(int row,int *l,int *r){
	*l=flow.x;*r=flow.x+flow.w;
	for(int i=flow.holes;i<holecount;i++)if(row<holes[i].end){
		if(holes[i].side==1)*l=most(*l,holes[i].edge);
		else *r=least(*r,holes[i].edge);
	}
}
static int below(int row){
	int to=0;
	for(int i=flow.holes;i<holecount;i++)if(row<holes[i].end&&(!to||holes[i].end<to))to=holes[i].end;
	return to;
}
static int writing;
static struct run *addrun(int kind,int col,int n,int item){
	if(grow(&runs,&runcap,runcount+1,sizeof(*runs))<0)return 0;
	runs[runcount]=(struct run){.row=flow.row,.text=lettercount,.col=col,.n=n,.item=item,.kind=kind,.node=writing};
	return runs+runcount++;
}
static void addletter(uint cp){if(grow(&letters,&lettercap,lettercount+1,sizeof(*letters))==0)letters[lettercount++]=cp;}
static void marker(void){
	int n=flow.marker;char t[16];
	if(!n)return;
	flow.marker=0;
	struct style *s=styles+n;struct run *r;
	int k=0;
	if(s->flags&NUMBER){
		int list=nodes[n].parent,at=number10(n,"value",number10(list,"start",1)-1+nodes[n].nth);
		k=fmtint(t,at);t[k++]='.';
	}else t[k++]='*';
	if(!(r=addrun(R_TEXT,most(0,flow.x-1-k),k,0)))return;
	r->fg=s->ink;
	for(int i=0;i<k;i++)addletter(t[i]);
}
static int anchored,opening;
static void settle_gap(void){if(!flow.fresh)flow.row+=flow.gap;flow.gap=flow.fresh=0;}
static int lineboxes;
static void openline(void){
	int l,r,to;
	if(flow.lined)return;
	settle_gap();
	for(;;){
		bounds(flow.row,&l,&r);
		if(l>flow.x)l++;
		if(r<flow.x+flow.w)r--;
		if(r-l>=least(flow.w,12)||!(to=below(flow.row)))break;
		flow.row=to;
	}
	if(anchored){restore=flow.row;anchored=0;}
	marker();
	flow.start=flow.col=l;flow.stop=most(r,l+1);flow.from=runcount;lineboxes=boxcount;flow.atoms=cellboxcount;flow.lined=flow.tall=1;flow.space=0;
}
static void shift(int from,int to,int box,int boxend,int right,int down){
	for(int i=from;i<to;i++){runs[i].col+=right;runs[i].row+=down;}
	for(int i=box;i<boxend;i++){boxes[i].col+=right;boxes[i].row+=down;}
}
static void closeline(void){
	if(!flow.lined)return;
	int spare=flow.stop-flow.col,by=flow.align==CENTER?spare/2:flow.align==RIGHT?spare:0;
	for(int i=flow.from;i<runcount;i++){
		if(by>0)runs[i].col+=by;
		if(!(runs[i].kind&128))runs[i].row+=flow.tall-1;
		runs[i].kind&=127;
	}
	if(by>0)for(int i=lineboxes;i<boxcount;i++)boxes[i].col+=by;
	for(int i=flow.atoms;i<cellboxcount;i++){
		struct cellbox *c=cellboxes+i;int how=styles[c->node].valign,down=flow.row+flow.tall-c->bottom;
		if(down>0&&how!=TOP)shift(c->run,c->runend,c->box,c->boxend,0,how==CENTER?down/2:down);
	}
	cellboxcount=flow.atoms;
	flow.row+=flow.tall;flow.lined=flow.space=0;lineboxes=boxcount;
}
static void put1(struct cell c){
	struct run *r=runcount>flow.from?runs+runcount-1:0;
	int w=columnsof(c.cp);
	if(!r||r->kind!=R_TEXT||r->col+r->n!=flow.col||r->text+r->n!=lettercount||r->item!=c.item||r->attr!=c.attr||r->fg!=c.fg||r->bg!=c.bg||r->n>30000){
		if(!(r=addrun(R_TEXT,flow.col,0,c.item)))return;
		r->attr=c.attr;r->fg=c.fg;r->bg=c.bg;
	}
	addletter(c.cp);
	if(w==2)addletter(0);
	r->n+=w;flow.col+=w;
}
static void spaces(void){
	int n=flow.space;
	flow.space=0;
	if(flow.col==flow.start)return;
	struct run *r=runcount>flow.from?runs+runcount-1:0;
	if(n==1&&wordlen&&r&&r->kind==R_TEXT&&r->col+r->n==flow.col&&r->item==word[0].item&&r->attr==word[0].attr&&r->fg==word[0].fg&&r->bg==word[0].bg){
		struct cell c=word[0];c.cp=' ';put1(c);
	}else flow.col+=n;
}
static void flushword(void){
	if(!wordlen)return;
	if(flow.lined&&flow.col+flow.space+wordcols>flow.stop&&flow.col>flow.start)closeline();
	openline();spaces();
	for(int i=0;i<wordlen;i++){
		if(flow.col+columnsof(word[i].cp)>flow.stop&&flow.col>flow.start){closeline();openline();}
		put1(word[i]);
	}
	wordlen=wordcols=0;
}
static void letter(struct cell c){
	if(wordlen==(int)COUNT(word))flushword();
	word[wordlen++]=c;wordcols+=columnsof(c.cp);opening=0;
}
static void endline(void){flushword();closeline();}
static void spacer(int n){if(opening)return;flushword();if(flow.lined&&flow.col>flow.start)flow.space=most(flow.space,n);}
static void linebreak(void){
	flushword();
	if(!flow.lined)openline();
	closeline();
}
static struct cell pen(int n){
	struct style *s=styles+n;
	return (struct cell){.item=s->item,.attr=(s->flags&(BOLD|UNDER))|(underlined&&s->item&&items[s->item-1].kind==K_LINK?UNDER:0),.fg=s->ink,.bg=s->mark};
}
static void say(int n,const char *s){struct cell c=pen(n);for(const char *end=s+len(s);s<end;letter(c)){c.cp=decode(&s,end,0);if(c.cp==' '){spacer(1);c.cp=0;while(s<end&&*s==' ')s++;if(s==end)return;c.cp=decode(&s,end,0);}}}
static uint changed(uint c,int change,int first){
	int small=(c>='a'&&c<='z')||(c>=0xe0&&c<0xff&&c!=0xf7)||(c>=0x430&&c<0x450),big=(c>='A'&&c<='Z')||(c>=0xc0&&c<0xdf&&c!=0xd7)||(c>=0x410&&c<0x430);
	return small&&(change==1||(change==3&&first))?c-32:big&&change==2?c+32:c;
}
static void words(int n){
	struct node *e=nodes+n;struct style *s=styles+e->parent;struct cell c=pen(e->parent);
	int first=1;
	if(s->flags&HIDE)return;
	if(!wordlen)writing=n;
	for(int i=e->at;i<e->at+e->n&&!full;i++){
		uint cp=letters[i];
		if(cp<=32){
			first=1;
			if(cp=='\n'&&(s->space==PRE||s->space==PRELINE)){linebreak();continue;}
			if(s->space!=PRE){spacer(1);continue;}
			c.cp=' ';
			if(cp=='\t')do letter(c);while(((flow.lined?flow.col-flow.start:0)+wordcols)%8);
			else letter(c);
			continue;
		}
		c.cp=cp==0xa0?' ':s->change?changed(cp,s->change,first):cp;first=0;
		int wide=cp>=0x2e80&&columnsof(cp)==2;
		if(wide)flushword();
		letter(c);
		if(wide)flushword();
	}
}
static int rowsof(int v){int px=v==AUTO?0:(short)v;return px<10?0:px<30?1:2;}
static int edge(int v,int w){return v==AUTO?0:clamp(spanof(v,w),0,w/2);}
static void walk(int n);
static void block(int n);
static int isitem(int c);
static void measure(int n,int *min,int *max);
static void string(int n,int at){
	struct cell c=pen(n);const char *s=pieces[at].s,*end=s+pieces[at].n;char quote=*s++;
	while(s<end&&*s!=quote){
		if(*s=='\\'&&s+1<end&&hexdigit(s[1])>=0){uint v=0;for(s++;s<end&&hexdigit(*s)>=0;s++)v=v*16+hexdigit(*s);if(s<end&&*s==' ')s++;c.cp=v;}
		else c.cp=decode(&s,end,0);
		const char *as=plain(c.cp);
		if(c.cp==' '){spacer(1);continue;}
		if(as)for(;*as;as++){c.cp=*as;letter(c);}
		else if(c.cp>32&&c.cp<0x110000)letter(c);
	}
	if(end[-1]==quote&&end>pieces[at].s+2&&end[-2]==' ')spacer(1);
}
static void children(int n){
	struct style *s=styles+n;
	if(s->before)string(n,s->before);
	for(int c=nodes[n].child;c&&!full;c=nodes[c].next)walk(c);
	if(s->after)string(n,s->after);
}
static void pressed(int n){
	struct cell c=pen(n);int label=items[nodes[n].item-1].href;
	c.cp='[';letter(c);opening=1;
	children(n);
	if(opening&&label>=0)say(n,pool+label);
	opening=flow.space=0;
	c.cp=']';letter(c);
}
static int hollow(int n){
	for(int c=nodes[n].child;c;c=nodes[c].next){
		if(!nodes[c].tag){if(isitem(c))return 0;continue;}
		if(styles[c].display&&(nodes[c].tag==T_img?nodes[c].picture||attribute(c,"alt"):nodes[c].tag==T_input||styles[c].before||styles[c].after||!hollow(c)))return 0;
	}
	return 1;
}
static void inlined(int n){
	struct style *s=styles+n;
	if(nodes[n].tag==T_button&&nodes[n].item){pressed(n);return;}
	int in=edge(s->margin[3],80)+edge(s->padding[3],80),end=edge(s->margin[1],80)+edge(s->padding[1],80),own=s->mark&&s->mark!=styles[nodes[n].parent].mark&&!s->tight;
	struct cell c=pen(n);c.cp=' ';c.attr=0;
	if(own&&s->padding[3]>0&&s->padding[3]!=AUTO){spacer(edge(s->margin[3],80)>0);letter(c);}
	else if(in)spacer(least(in,2));
	if(nodes[n].tag==T_a&&nodes[n].item&&!(s->flags&HIDE)&&hollow(n)){
		char label[160];
		if(value(n,"aria-label",label,sizeof(label))<1)value(n,"title",label,sizeof(label));
		say(n,label);
	}
	children(n);
	if(own&&s->padding[1]>0&&s->padding[1]!=AUTO){letter(c);if(edge(s->margin[1],80))spacer(1);}
	else if(end)spacer(least(end,2));
}
static int fitted;
static int isolate(int n,int x,int w,int row){
	struct flow saved=flow;int held=holecount,held2=lineboxes;
	flow=(struct flow){.x=x,.w=most(w,1),.row=row,.fresh=1,.holes=holecount,.align=styles[nodes[n].tag?n:nodes[n].parent].align};
	lineboxes=boxcount;
	if(nodes[n].tag){fitted=1;block(n);fitted=0;}
	else words(n);
	endline();
	int bottom=flow.row;
	for(int i=held;i<holecount;i++)bottom=most(bottom,holes[i].end);
	holecount=held;flow=saved;lineboxes=held2;return bottom;
}
static int outer(int n,int w){
	int min,max;struct style *s=styles+n;
	measure(n,&min,&max);
	if(nodes[n].tag&&s->w!=AUTO&&share(s->w))max=most(least(min,w),spanof(s->w,w));
	if(nodes[n].tag&&s->most!=AUTO)max=least(max,most(min,spanof(s->most,w)));
	return clamp(max,0,w);
}
static int placed(int n,int x,int w,int row){
	if(grow(&cellboxes,&cellboxcap,cellboxcount+1,sizeof(*cellboxes))<0)return row;
	int at=cellboxcount++,run=runcount,box=boxcount,bottom=isolate(n,x,w,row);
	cellboxes[at]=(struct cellbox){.node=n,.bottom=bottom,.run=run,.runend=runcount,.box=box,.boxend=boxcount};
	return bottom;
}
static void atom(int n){
	flushword();
	int want=outer(n,flow.w),from,bottom;
	if(want<1)return;
	if(flow.lined&&flow.col>flow.start&&flow.col+flow.space+want>flow.stop)closeline();
	openline();
	if(flow.col>flow.start)flow.col+=flow.space;
	flow.space=0;from=runcount;
	want=least(want,flow.stop-flow.col);
	bottom=placed(n,flow.col,want,flow.row);
	for(int i=from;i<runcount;i++)runs[i].kind|=128;
	if(bottom==flow.row)return;
	flow.tall=most(flow.tall,bottom-flow.row);flow.col+=want;flow.space=1;
}
static void hole(int side,int edge,int end){
	if(grow(&holes,&holecap,holecount+1,sizeof(*holes))==0)holes[holecount++]=(struct hole){side,edge,end};
}
static void reversed(char *a,int n,int size){
	for(int i=0,j=n-1;i<j;i++,j--)for(int k=0;k<size;k++){char t=a[i*size+k];a[i*size+k]=a[j*size+k];a[j*size+k]=t;}
}
static void rotate(void *a,int from,int mid,int end,int size){
	char *p=(char *)a+from*size;
	reversed(p,mid-from,size);reversed(p+(mid-from)*size,end-mid,size);reversed(p,end-from,size);
}
static int beside(int n,int x,int w,int row){
	int run=runcount,box=boxcount,bottom=isolate(n,x,w,row);
	if(!flow.lined)return bottom;
	rotate(runs,flow.from,run,runcount,sizeof(*runs));rotate(boxes,lineboxes,box,boxcount,sizeof(*boxes));
	run=runcount-run;box=boxcount-box;flow.from+=run;lineboxes+=box;
	for(struct cellbox *c=cellboxes+flow.atoms;c<cellboxes+cellboxcount;c++){c->run+=run;c->runend+=run;c->box+=box;c->boxend+=box;}
	return bottom;
}
static void floated(int n){
	struct style *s=styles+n;int l,r,to,side=s->aside,explicit=s->w!=AUTO;
	flushword();
	int want=most(outer(n,flow.w),1),busy=flow.lined&&flow.col>flow.start,pull=s->margin[3]==AUTO?0:spanof(s->margin[3],flow.w);
	if(flow.lined&&!busy){flow.lined=0;}
	if(side==1&&!busy&&1-pull>=want){
		int at=flow.row+(flow.fresh?0:flow.gap);
		bounds(at,&l,&r);
		if(l+pull>=flow.x){hole(1,l,beside(n,l+pull,least(want,-pull),at));return;}
	}
	int row=busy?flow.row+(side==1||flow.stop-flow.col<want+2):flow.row+(flow.fresh?0:flow.gap);
	for(;;){
		bounds(row,&l,&r);
		if(r-l>=want||!(to=below(row)))break;
		row=to;
	}
	want=least(want,r-l);
	int x=side==1?l:r-want,bottom=beside(n,x,explicit&&side==1&&want>10?want-1:want,row);
	if(bottom==row)return;
	hole(side,side==1?x+want:x,bottom);
	if(busy&&side==2&&row==flow.row)flow.stop=least(flow.stop,x-1);
}
static struct { int x,w,row; } holder;
static int overlay(int n){
	struct style *s=styles+n;int left=s->left!=AUTO&&(s->right==AUTO||s->w!=AUTO),row=flow.row+(flow.fresh?0:flow.gap),busy=flow.lined&&flow.col>flow.start;
	if((!left&&(s->left!=AUTO||s->right==AUTO))||(s->top!=AUTO&&share(s->top)))return 0;
	int want=outer(n,holder.w),x=left?holder.x+spanof(s->left,holder.w):holder.x+holder.w-spanof(s->right,holder.w)-want;
	if(want<1)return 1;
	if(want*5>holder.w*3||x<0||x+want>width||(left&&busy))return 0;
	if(s->top!=AUTO&&holder.row+((short)s->top+10)/20<row)return 0;
	if(s->top!=AUTO)row=holder.row+((short)s->top+10)/20;
	int bottom=beside(n,x,want,row);
	if(bottom==row)return 1;
	hole(left?1:2,left?x+want:x,bottom);
	if(busy&&row==flow.row)flow.stop=least(flow.stop,x-1);
	return 1;
}
static void clearance(int sides){
	for(int i=flow.holes;i<holecount;i++)if(sides&holes[i].side&&flow.row+(flow.fresh?0:flow.gap)<holes[i].end){flow.row=holes[i].end;flow.gap=0;}
}

static int *claim(int n){
	if(grow(&numbers,&numbercap,numbercount+n,sizeof(int))<0)return 0;
	numbercount+=n;return numbers+numbercount-n;
}
static int isitem(int c){
	if(nodes[c].tag||!styles[c].display)return !!styles[c].display;
	for(int i=nodes[c].at;i<nodes[c].at+nodes[c].n;i++)if(letters[i]>32)return 1;
	return 0;
}
static int apart(int before,int n){
	int touch=0;
	if(!before)return 0;
	if(nodes[before].tag)touch+=edge(styles[before].margin[1],80)+edge(styles[before].padding[1],80);
	if(nodes[n].tag)touch+=edge(styles[n].margin[3],80)+edge(styles[n].padding[3],80);
	return touch?0:2;
}
static void stretch(int box,int boxend,int node,int bottom){
	if(box<boxend&&boxes[box].node==node)boxes[box].rows=bottom-boxes[box].row;
}
static void align(struct cellbox *c,int how,int bottom){
	int by=how==CENTER?(bottom-c->bottom)/2:how==RIGHT?bottom-c->bottom:0;
	int own=c->box<c->boxend&&boxes[c->box].node==c->node;
	stretch(c->box,c->boxend,c->node,bottom);
	if(by>0)shift(c->run,c->runend,c->box+own,c->boxend,0,by);
}
static void rowitems(int n){
	struct style *s=styles+n;int gapx=s->gapx==AUTO?0:edge(s->gapx,flow.w),W=flow.w,first=numbercount,count=0,before=0,all=0;
	enum { NODE, MIN, BASE, SIZE, SPACE, FIELDS };
	for(int c=nodes[n].child;c;c=nodes[c].next){
		int min,max,*v;
		if(!isitem(c))continue;
		measure(c,&min,&max);
		if(!max&&nodes[c].tag&&styles[c].bg<0)continue;
		struct style *t=styles+c;
		int base=nodes[c].tag&&t->basis!=AUTO?spanof(t->basis,W):outer(c,W);
		if(!(v=claim(FIELDS)))break;
		v[NODE]=c;v[MIN]=least(min,W);v[BASE]=clamp(base,0,W);v[SPACE]=most(gapx,apart(before,c));before=c;count++;
		all+=v[MIN]+(count>1?v[SPACE]:0);
	}
	marker();
	int wraps=s->wrap||all>W,done=0;
	for(int from=0;from<count&&!full;){
		int *v=numbers+first+from*FIELDS,k=0,used=0,weight=0;
		for(;from+k<count;k++){
			int need=most(v[k*FIELDS+BASE],v[k*FIELDS+MIN])+(k?v[k*FIELDS+SPACE]:0);
			if(wraps&&k&&used+need>W)break;
			used+=need;weight+=nodes[v[k*FIELDS]].tag?styles[v[k*FIELDS]].grow:0;
		}
		int gaps=0,free=W-used,slack=0;
		for(int i=1;i<k;i++)gaps+=v[i*FIELDS+SPACE];
		for(int i=0;i<k;i++){int *t=v+i*FIELDS;t[SIZE]=most(t[BASE],t[MIN]);slack+=t[SIZE]-t[MIN];}
		if(free<0)for(int i=0;i<k;i++){int *t=v+i*FIELDS;t[SIZE]-=slack?(t[SIZE]-t[MIN])*least(-free,slack)/slack:0;}
		else if(weight){
			for(int again=1,round=0;again&&round<k;round++){
				int room=W-gaps,shares=0;again=0;
				for(int i=0;i<k;i++){int *t=v+i*FIELDS,g=nodes[t[NODE]].tag?styles[t[NODE]].grow:0;if(g&&t[SIZE]>=0){shares+=g;room-=t[BASE];}else room-=t[SIZE]<0?-t[SIZE]-1:t[SIZE];}
				for(int i=0;i<k&&shares;i++){
					int *t=v+i*FIELDS,g=nodes[t[NODE]].tag?styles[t[NODE]].grow:0;
					if(!g||t[SIZE]<0)continue;
					int size=t[BASE]+(int)((float)room*g/shares);
					if(size<t[MIN]){t[SIZE]=-t[MIN]-1;again=1;}else t[SIZE]=size;
				}
			}
			for(int i=0;i<k;i++)if(v[i*FIELDS+SIZE]<0)v[i*FIELDS+SIZE]=-v[i*FIELDS+SIZE]-1;
			free=0;
		}
		int x=flow.x+(free>0&&s->justify==CENTER?free/2:free>0&&s->justify==RIGHT?free:0),row,bottom,cell=cellboxcount;
		settle_gap();
		row=bottom=flow.row;
		if(done)row=bottom=flow.row+rowsof(s->gapy);
		for(int i=0;i<k;i++){
			v=numbers+first+(from+i)*FIELDS;
			int item=v[NODE],size=most(v[SIZE],1);
			if(i)x+=v[SPACE]+(free>0&&s->justify==BETWEEN&&k>1?free*i/(k-1)-free*(i-1)/(k-1):0);
			bottom=most(bottom,placed(item,x,least(size,most(1,flow.x+W-x)),row));
			x+=size;
		}
		for(int i=cell;i<cellboxcount;i++)align(cellboxes+i,s->centre,bottom);
		cellboxcount=cell;
		if(bottom>row){flow.row=bottom;done=1;}
		from+=k;
	}
	flow.fresh=!done&&flow.fresh;numbercount=first;
}

static void gather(int n,int *rows,int *columns){
	for(int c=nodes[n].child;c;c=nodes[c].next){
		struct style *s=styles+c;
		if(!nodes[c].tag||!s->display)continue;
		if(s->display==GROUP||(s->display==CONTENTS)){gather(c,rows,columns);continue;}
		if(nodes[c].tag==T_caption)continue;
		int line=(*rows)++,col=0,one=s->display!=ROW;
		for(int d=one?c:nodes[c].child;d;d=nodes[d].next){
			if(one&&styles[d].display==ROW)break;
			if(!nodes[d].tag||!styles[d].display)continue;
			int span=clamp(number10(d,"colspan",1),1,200),down=clamp(number10(d,"rowspan",1),1,4000);
			for(int i=cellboxcount-1,moved=1;moved;){
				moved=0;
				for(i=cellboxcount-1;i>=0&&cellboxes[i].row+4000>line&&i>=cellboxcount-600;i--){
					struct cellbox *b=cellboxes+i;
					if(b->row<0)break;
					if(b->row<line&&b->row+b->rows>line&&b->col<col+1&&b->col+b->cols>col){col=b->col+b->cols;moved=1;}
				}
			}
			if(grow(&cellboxes,&cellboxcap,cellboxcount+1,sizeof(*cellboxes))<0)return;
			cellboxes[cellboxcount++]=(struct cellbox){.node=d,.col=col,.row=line,.cols=span,.rows=down};
			col+=span;*columns=most(*columns,col);
			if(one)c=d;
		}
	}
}
static int startcells(void){
	if(grow(&cellboxes,&cellboxcap,cellboxcount+1,sizeof(*cellboxes))<0)return -1;
	cellboxes[cellboxcount++]=(struct cellbox){.row=-1};
	return cellboxcount;
}
static int between(int n){
	struct attribute *a=attribute(n,"cellspacing");int pad=number10(n,"cellpadding",1);
	return a&&a->n==1&&*a->value=='0'&&pad<3?1:2;
}
static int measuredcells(int base,int columns,int space){
	int at=numbercount,*v=claim(columns*4);
	if(!v)return -1;
	for(int i=0;i<columns*4;i++)v[i]=0;
	for(int pass=0;pass<2;pass++)for(int i=base;i<cellboxcount;i++){
		struct cellbox b=cellboxes[i];int min,max;
		if((b.cols>1)!=pass)continue;
		measure(b.node,&min,&max);
		v=numbers+at;
		int width=styles[b.node].w;
		if(width!=AUTO&&!share(width))max=most(min,spanof(width,0));
		if(!pass){
			int *t=v+b.col*4;
			t[0]=most(t[0],min);t[1]=most(t[1],max);
			if(width!=AUTO&&share(width)>0)t[2]=most(t[2],share(width));
			if(width!=AUTO&&!share(width))t[3]=1;
			continue;
		}
		int low=0,high=0,filled=0;
		for(int k=b.col;k<b.col+b.cols;k++){low+=v[k*4];high+=v[k*4+1];filled+=v[k*4+1]>0;}
		int inside=(most(filled,1)-1)*space;
		if(!filled){v[b.col*4]=min;v[b.col*4+1]=max;continue;}
		for(int k=b.col,addlow=most(0,min-low-inside),addhigh=most(0,max-high-inside),left=filled;k<b.col+b.cols;k++)if(v[k*4+1]>0){
			int more=addlow/left,much=addhigh/left;
			v[k*4]+=more;v[k*4+1]+=much;addlow-=more;addhigh-=much;left--;
		}
	}
	v=numbers+at;
	for(int k=0;k<columns;k++)v[k*4+1]=most(v[k*4+1],v[k*4]);
	return at;
}
static void lay(int base,int rows,int at,int gaprows){
	for(int r=0,next=base;r<rows&&!full;r++){
		int from=next,top,bottom,band=-1,line;
		while(next<cellboxcount&&cellboxes[next].row==r)next++;
		if(from==next){if(gaprows<0)continue;}
		settle_gap();
		if(r&&gaprows>0)flow.row+=gaprows;
		top=bottom=flow.row;
		line=from<next?nodes[cellboxes[from].node].parent:0;
		if(line&&styles[line].display==ROW&&styles[line].tone!=styles[nodes[line].parent].tone&&grow(&boxes,&boxcap,boxcount+1,sizeof(*boxes))==0){
			band=boxcount;boxes[boxcount++]=(struct box){.row=top,.col=flow.x,.cols=flow.w,.bg=styles[line].tone,.node=line};
		}
		for(int i=from;i<next;i++){
			struct cellbox b=cellboxes[i];int *v=numbers+at,x=v[b.col*2],last=b.col+b.cols-1;
			while(last>b.col&&!v[last*2+1])last--;
			int w=v[last*2]+v[last*2+1]-x,run=runcount,box=boxcount,end=cellboxcount;
			b.bottom=w>0?isolate(b.node,x,w,top):top;
			cellboxcount=end;
			b.run=run;b.runend=runcount;b.box=box;b.boxend=boxcount;cellboxes[i]=b;
		}
		for(int i=next-1;i>=base&&(r-cellboxes[i].row<200);i--)if(cellboxes[i].row+cellboxes[i].rows-1==r||(r==rows-1&&cellboxes[i].row+cellboxes[i].rows>r))bottom=most(bottom,cellboxes[i].bottom);
		for(int i=next-1;i>=base&&(r-cellboxes[i].row<200);i--)if(cellboxes[i].row+cellboxes[i].rows-1==r||(r==rows-1&&cellboxes[i].row+cellboxes[i].rows>r))align(cellboxes+i,styles[cellboxes[i].node].valign,bottom);
		if(band>=0)boxes[band].rows=bottom-top;
		flow.row=bottom;
		if(bottom>top)flow.fresh=0;
	}
}
static void table(int n){
	int rows=0,columns=0,base=startcells(),held=numbercount,space=between(n),W=flow.w;
	if(base<0)return;
	for(int c=nodes[n].child;c;c=nodes[c].next)if(nodes[c].tag==T_caption&&styles[c].display)block(c);
	endline();
	gather(n,&rows,&columns);
	int at=columns?measuredcells(base,columns,space):-1,out=numbercount;
	if(at<0||!claim(columns*2)){cellboxcount=base-1;numbercount=held;return;}
	int *v=numbers+at,*x=numbers+out,low=0,high=0,used=0,gaps=0,pct=0;
	for(int k=0;k<columns;k++){low+=v[k*4];high+=v[k*4+1];used+=v[k*4+1]>0;pct+=v[k*4+2];}
	gaps=(most(used,1)-1)*space;
	if(low+gaps>W&&space>1){space=1;gaps=most(used,1)-1;}
	int room=most(W-gaps,used);
	if(pct&&high<room)for(int k=0;k<columns;k++)if(v[k*4+2]){
		int want=most(v[k*4],room*least(v[k*4+2],100)/most(pct,100));
		high+=want-v[k*4+1];v[k*4+1]=want;
	}
	int spread=0;
	for(int k=0;k<columns;k++)if(!v[k*4+2]&&!v[k*4+3])spread+=v[k*4+1];
	for(int k=0,sum=0;k<columns;k++){
		int min=v[k*4],max=v[k*4+1],w;
		if(!max)w=0;
		else if(high<=room){
			int extra=room-high,loose=!v[k*4+2]&&!v[k*4+3];
			w=max+(spread?loose?(int)((float)extra*max/spread):0:(int)((float)extra*max/most(high,1)));
		}else if(low<=room)w=min+(high>low?(int)((float)(max-min)*(room-low)/(high-low)):0);
		else w=most(1,(int)((float)min*room/low));
		x[k*2]=flow.x+sum;x[k*2+1]=w;sum+=w?w+space:0;
	}
	marker();
	lay(base,rows,out,0);
	cellboxcount=base-1;numbercount=held;
}

struct track { int min,fixed; float part; };
static struct { uint name; int line; } gridlines[64];
static int gridlinecount;
static int tracksof(const char *s,int n,int W,int gapx,struct track *t,int cap){
	const char *p=s,*end=s+n,*from;int k=0,m;
	while(p<end&&k<cap){
		if((m=token(&p,end,&from))<1){if(p<end)p++;continue;}
		if(*from=='['){
			for(p=from+1;p<end&&*p!=']';){
				char name[64];int m;
				gap(&p,end);
				if((m=nametoken(&p,end,name,sizeof(name)))<1){if(p<end&&*p!=']')p++;continue;}
				if(gridlinecount<(int)COUNT(gridlines)){gridlines[gridlinecount].name=hash(name,m);gridlines[gridlinecount++].line=k+1;}
			}
			continue;
		}
		if(begins(from,m,"repeat(")){
			const char *q=from+7,*last=from+m-1,*body;int times,min=0;
			gap(&q,last);
			int fill=begins(q,last-q,"auto-");
			times=fill?0:(int)decimal(&q,last);
			while(q<last&&*q!=',')q++;
			body=q+1;
			struct track one[16];int known=gridlinecount,each=body<last?tracksof(body,last-body,W,gapx,one,16):0;
			gridlinecount=known;
			if(!each)continue;
			if(fill){for(int i=0;i<each;i++)min+=most(1,one[i].fixed!=AUTO?one[i].fixed:one[i].min)+gapx;times=most(1,(W+gapx)/min);}
			for(int i=0;i<times;i++)for(int j=0;j<each&&k<cap;j++)t[k++]=one[j];
			continue;
		}
		struct track one={-1,AUTO,0};
		const char *q=from,*last=from+m;
		if(begins(from,m,"minmax(")){
			for(q+=7;q<last&&*q!=',';)q++;
			int low=length(from+7,q-from-7);
			one.min=low==AUTO?-1:spanof(low,W);
			if(q<last)q++;
			gap(&q,last);last--;
		}else if(begins(from,m,"fit-content("))q=last;
		const char *unit=q;
		while(unit<last&&((*unit>='0'&&*unit<='9')||*unit=='.'))unit++;
		if(unit>q&&begins(unit,last-unit,"fr"))one.part=decimal(&q,last);
		else if(q<last){int v=length(q,last-q);if(v!=AUTO)one.fixed=most(0,spanof(v,W));}
		t[k++]=one;
	}
	return k;
}
static int gridline(const char **at,const char *end,const char *side){
	char name[72];int n=nametoken(at,end,name,64);
	for(int pass=0;n&&pass<2;pass++){
		for(int i=0;i<gridlinecount;i++)if(gridlines[i].name==hash(name,n))return gridlines[i].line;
		while(*side)name[n++]=*side++;
	}
	return 0;
}
static int lineof(const char *s,int n,int columns,int *span){
	const char *p=s,*end=s+n,*slash=s;int a=0,b=0,wide=0;
	gap(&p,end);
	while(slash<end&&*slash!='/')slash++;
	if(begins(p,end-p,"span")){p+=4;gap(&p,end);wide=decimal(&p,end);}
	else if(p<end&&lower((uchar)*p)>='a'&&lower((uchar)*p)<='z'){
		const char *q=p;
		a=gridline(&p,end,"-start");
		if(slash>=end)b=gridline(&q,end,"-end");
	}else a=decimal(&p,end);
	if(slash<end){
		p=slash+1;gap(&p,end);
		if(begins(p,end-p,"span")){p+=4;gap(&p,end);wide=decimal(&p,end);}
		else if(p<end&&lower((uchar)*p)>='a'&&lower((uchar)*p)<='z')b=gridline(&p,end,"-end");
		else{const char *q=p;b=decimal(&p,end);if(p==q)b=0;if(b<0&&columns)b=columns+2+b;}
	}
	if(a<0)a=columns?columns+2+a:0;
	*span=b>a&&a>0?b-a:most(wide,1);
	return a>0?a:b>1&&wide?b-wide:0;
}
static int areaof(int areas,int area,struct cellbox *b,int *columns){
	const char *p=pieces[areas].s,*end=p+pieces[areas].n,*name=pieces[area].s;int n=pieces[area].n,row=0,found=0;
	while(n&&blankchar(name[n-1]))n--;
	while(p<end){
		char q=*p++;int col=0;
		if(q!='"'&&q!='\'')continue;
		while(p<end&&*p!=q){
			gap(&p,end);
			const char *from=p;
			while(p<end&&*p!=q&&!blankchar(*p))p++;
			if(p==from)break;
			if(p-from==n&&hash(from,n)==hash(name,n)){
				if(!found){b->row=row;b->col=col;found=1;}
				b->rows=row-b->row+1;b->cols=most(b->cols,col-b->col+1);
			}
			col++;
		}
		*columns=most(*columns,col);row++;p++;
	}
	return found;
}
static void grid(int n){
	struct style *s=styles+n;struct track t[64];
	gridlinecount=0;
	int gapx=s->gapx==AUTO?0:edge(s->gapx,flow.w),W=flow.w,columns=s->columns?tracksof(pieces[s->columns].s,pieces[s->columns].n,W,gapx,t,64):0,given=columns,held=numbercount;
	if(!columns&&!s->areas){
		if(s->down==2){rowitems(n);return;}
		for(int c=nodes[n].child;c;c=nodes[c].next)if(isitem(c)){walk(c);endline();flow.gap=most(flow.gap,rowsof(s->gapy));}
		return;
	}
	int base=startcells(),rows=0,row=0,col=0;
	if(base<0)return;
	if(s->areas){struct cellbox b={0};struct piece none={"",0};int at=addpiece(none.s,none.n);areaof(s->areas,at,&b,&columns);}
	columns=clamp(columns,1,64);
	for(int pass=0;pass<2;pass++)for(int c=nodes[n].child;c;c=nodes[c].next){
		if(!isitem(c))continue;
		struct cellbox b={.node=c,.rows=1,.cols=1};struct style *u=styles+c;int at=0,down=0,fixed=0;
		if(nodes[c].tag&&u->area&&s->areas)fixed=areaof(s->areas,u->area,&b,&columns);
		if(!fixed&&nodes[c].tag){
			if(u->area&&!u->column){
				const char *p=pieces[u->area].s,*end=p+pieces[u->area].n,*parts[4]={p,0,0,0};int k=0,ends[4]={0};
				for(const char *q=p;q<=end&&k<4;q++)if(q==end||*q=='/'){ends[k]=q-parts[k];if(++k<4)parts[k]=q+1;}
				if(k==4){char both[48];int m=0;for(int i=1;i<4;i+=2)for(int j=0;j<ends[i]&&m<46;j++){if(!j&&i==3)both[m++]='/';both[m++]=parts[i][j];}at=lineof(both,m,columns,&b.cols);}
			}
			if(u->column)at=lineof(pieces[u->column].s,pieces[u->column].n,columns,&b.cols);
			if(u->row)down=lineof(pieces[u->row].s,pieces[u->row].n,0,&b.rows);
			b.cols=least(b.cols,columns);b.rows=clamp(b.rows,1,100);
		}
		if(!fixed&&down&&at){b.row=down-1;b.col=clamp(at-1,0,columns-1);fixed=1;}
		if(fixed==pass)continue;
		if(!fixed){
			if(at){if(at-1<col)row++;col=at-1;}
			for(int tries=0;tries<100000;tries++){
				int busy=col+b.cols>columns;
				if(busy){col=0;row++;continue;}
				for(int i=base;i<cellboxcount&&!busy;i++){struct cellbox *o=cellboxes+i;busy=o->row<row+b.rows&&o->row+o->rows>row&&o->col<col+b.cols&&o->col+o->cols>col;}
				if(!busy)break;
				if(at)row++;else col++;
			}
			b.row=row;b.col=clamp(col,0,columns-1);col+=b.cols;
		}
		rows=most(rows,b.row+b.rows);
		if(grow(&cellboxes,&cellboxcap,cellboxcount+1,sizeof(*cellboxes))<0)break;
		int i=cellboxcount++;
		for(;i>base&&cellboxes[i-1].row>b.row;i--)cellboxes[i]=cellboxes[i-1];
		cellboxes[i]=b;
	}
	for(int k=given;k<columns&&k<64;k++)t[k]=(struct track){-1,AUTO,given?0:1};
	int at=measuredcells(base,columns,gapx),out=numbercount;
	if(at<0||!claim(columns*2)){cellboxcount=base-1;numbercount=held;return;}
	int *v=numbers+at,*x=numbers+out,used=0,low=0,live=0,needed=0;float parts=0;
	if(gapx<1)gapx=1;
	for(int k=0;k<columns;k++)needed+=most(t[k].fixed!=AUTO?t[k].fixed:v[k*4],t[k].min);
	uchar covered[64]={0};
	for(int i=base;i<cellboxcount;i++)for(int k=0;k<cellboxes[i].cols&&cellboxes[i].col+k<64;k++)covered[cellboxes[i].col+k]=1;
	for(int k=0;k<columns&&needed>W;k++)if(!covered[k])t[k]=(struct track){-1,AUTO,0};
	for(int k=0;k<columns;k++){
		live+=t[k].part||t[k].fixed!=AUTO||v[k*4+1];
		int w=t[k].part?0:t[k].fixed!=AUTO?t[k].fixed:v[k*4+1];
		if(t[k].fixed!=AUTO&&w<v[k*4]&&w>0)w=v[k*4];
		x[k*2+1]=w;used+=t[k].part?0:w;parts+=t[k].part;low+=t[k].part?t[k].min<0?v[k*4]:t[k].min:0;
	}
	int room=W-most(live-1,0)*gapx;
	if(used+low>room&&used){for(int k=0;k<columns;k++)if(!t[k].part&&x[k*2+1])x[k*2+1]=most(1,(int)((float)x[k*2+1]*most(room-low,columns)/used));used=most(room-low,columns);}
	for(int again=used+low<=room;again;){
		again=0;
		for(int k=0;k<columns;k++){
			int floor=t[k].min<0?v[k*4]:t[k].min;
			if(!t[k].part||floor<=(int)((room-used)*t[k].part/parts))continue;
			x[k*2+1]=floor;used+=floor;parts-=t[k].part;t[k].part=0;again=1;
		}
	}
	for(int k=0;k<columns;k++)if(t[k].part)x[k*2+1]=most(1,(int)((room-used)*t[k].part/parts));
	for(int k=0,sum=0;k<columns;k++){
		x[k*2]=flow.x+least(sum,W-1);
		if(!t[k].part&&t[k].fixed==AUTO&&!v[k*4+1]){x[k*2+1]=0;continue;}
		x[k*2+1]=clamp(x[k*2+1],1,most(1,W-sum));sum+=x[k*2+1]+gapx;
	}
	marker();
	lay(base,rows,out,rowsof(s->gapy));
	cellboxcount=base-1;numbercount=held;
}

static void picturesize(int n,int room,int *cols,int *rows){
	struct style *s=styles+n;struct picture *p=nodes[n].picture?pictures+nodes[n].picture-1:0;
	int w=s->w==AUTO?0:share(s->w)?room*8*share(s->w)/100+(short)s->w:(short)s->w,h=number10(n,"height",0),limit=s->most==AUTO?0:share(s->most)?room*8*share(s->most)/100:(short)s->most;
	int nw=p?p->w:0,nh=p?p->h:0,aw=number10(n,"width",0),exact=0;
	if(s->h!=AUTO&&!share(s->h)&&(short)s->h>0)h=(short)s->h;
	if(!nw&&aw&&h){nw=aw;nh=number10(n,"height",0);}
	if(!w&&!h){w=nw;h=nh;exact=nw>0;}
	else if(w&&nw&&nh&&(!h||w!=aw)){h=(int)((float)w*nh/nw);exact=1;}
	else if(!w&&nw&&nh){w=(int)((float)h*nw/nh);exact=1;}
	*cols=*rows=0;
	if(w<=0||h<=0)return;
	if(s->fit&&nw&&nh){if(w*nh>h*nw)w=most(1,h*nw/nh);else h=most(1,w*nh/nw);exact=1;}
	if(limit&&w>limit){h=(int)((float)h*limit/w);w=limit;}
	if(s->highest!=AUTO&&!share(s->highest)&&(short)s->highest>0&&h>(short)s->highest){w=most(1,(int)((float)w*(short)s->highest/h));h=(short)s->highest;}
	if(w>room*8){h=(int)((float)h*room*8/w);w=room*8;}
	w=least(w,8000);h=clamp(h,1,16000);
	int wide=most(1,w*cellw/8),high=most(1,exact?(int)((float)wide*nh/nw+.5f):h*cellw/8);
	*cols=(wide+cellw-1)/cellw;*rows=(high+cellh-1)/cellh;
	if(p&&h>4){p->wide=wide;p->high=high;p->guess=!p->w&&(!aw||!number10(n,"height",0));p->paper=s->tone;}
}
static int unreadable(const char *s){
	const char *end=s+len(s);
	while(s<end){uint c=decode(&s,end,0);const char *as=plain(c);if(c>32&&!(as&&!*as))return 0;}
	return 1;
}
static const char *face(const struct item *t){return pool+(t->href>=0?t->href:t->value);}
static int fieldwidth(int i){
	struct item *t=items+i;
	return t->kind==K_TEXT?t->width:t->kind==K_SUBMIT?clamp(len(face(t)),1,60)+4:t->kind==K_SELECT?t->width:3;
}
static int visible(int n){
	struct picture *p=nodes[n].picture?pictures+nodes[n].picture-1:0;
	return p&&graphic&&!textonly&&p->ready>=0;
}
static void caption(int n,char *d,int cap){
	struct node *e=nodes+n;
	if(value(n,"alt",d,cap)<0)copystr(d,cap,e->picture&&pictures[e->picture-1].ready>=0?"image":"");
}
static int extent(int n);
static int isitem(int c);
static int silent(int n){
	for(int c=nodes[n].child;c;c=nodes[c].next)if(isitem(c)&&(!nodes[c].tag||extent(c)>=0||!silent(c)))return 0;
	return 1;
}
static int sprited(int n){
	struct style *s=styles+n;
	return s->wall&&s->display!=INLINE&&nodes[n].tag!=T_img&&s->w!=AUTO&&s->h!=AUTO&&!share(s->w)&&!share(s->h)&&(short)s->w>4&&(short)s->h>4&&(s->indent||silent(n));
}
static int colsof(const struct style *s){return ((short)s->w*cellw/8+cellw-1)/cellw;}
static int tallof(const struct style *s){return ((short)s->h*cellw/8+cellh-1)/cellh;}
static int extent(int n){
	struct node *e=nodes+n;int cols,rows;char text[160];
	switch(e->tag){
	case T_img:
		picturesize(n,width,&cols,&rows);
		if(cols&&(visible(n)||rows<2))return cols;
		caption(n,text,sizeof(text));
		return text[0]?least(len(text)+2,40):0;
	case T_input:case T_select:case T_textarea:return e->item&&items[e->item-1].kind!=K_HIDDEN?fieldwidth(e->item-1):0;
	case T_video:
		if(visible(n))picturesize(n,width,&cols,&rows);else cols=0;
		return most(cols,7);
	case T_iframe:case T_frame:case T_audio:return 7;
	}
	return sprited(n)?colsof(styles+n):-1;
}

static struct tape tape;
static void tapeline(void){tape.widest=most(tape.widest,tape.line);tape.narrowest=most(tape.narrowest,tape.word);tape.line=tape.word=tape.space=0;}
static void tapeword(int min,int max){
	tape.narrowest=most(tape.narrowest,most(min,tape.word));tape.word=0;
	if(max){tape.line+=tape.space+max;tape.space=0;}
}
static void tapeletters(int n){
	int space=styles[nodes[n].parent].space;
	for(int i=nodes[n].at,to=i+nodes[n].n;i<to;i++){
		uint cp=letters[i];
		if(cp=='\n'&&(space==PRE||space==PRELINE)){tapeline();continue;}
		if(cp<=32&&space!=PRE){
			if(space!=NOWRAP){tape.narrowest=most(tape.narrowest,tape.word);tape.word=0;}
			else if(tape.word&&!tape.space)tape.word++;
			tape.space=tape.line>0;continue;
		}
		int w=columnsof(cp);
		tape.line+=tape.space+w;tape.space=0;tape.word+=w;
		if(w==2&&cp>=0x2e80){tape.narrowest=most(tape.narrowest,2);if(space!=NOWRAP&&space!=PRE)tape.word=0;}
	}
}
static void tapechildren(int n){
	struct style *s=styles+n;
	if(s->before)tapeword(0,least(pieces[s->before].n-2,20));
	for(int c=nodes[n].child;c;c=nodes[c].next){
		struct style *t=styles+c;int min,max;
		if(!t->display)continue;
		if(!nodes[c].tag){tapeletters(c);continue;}
		if(nodes[c].tag==T_br){tapeline();continue;}
		if((t->display==INLINE||t->display==CONTENTS)&&!t->aside&&extent(c)<0){
			int l=edge(t->margin[3],80)+edge(t->padding[3],80),r=edge(t->margin[1],80)+edge(t->padding[1],80);
			if(l)tapeword(0,least(l,2)-1);
			if(nodes[c].tag==T_button)tape.line+=2;
			tapechildren(c);
			if(r)tapeword(0,least(r,2)-1);
			continue;
		}
		measure(c,&min,&max);
		if(t->aside){tape.floats+=max+1;tape.narrowest=most(tape.narrowest,min);}
		else if(t->display==INLINE||t->display==ATOM||t->inner){tapeword(min,max);if(max&&t->display!=INLINE)tape.space=1;}
		else{tapeline();tape.widest=most(tape.widest,max);tape.narrowest=most(tape.narrowest,min);}
	}
	if(s->after)tapeword(0,least(pieces[s->after].n-2,20));
}
static int across(const struct style *s){
	struct track t[64];const struct piece *p=pieces+(s->columns?s->columns:s->areas);int quotes=0;
	if(s->display!=GRID||p==pieces)return 0;
	if(s->columns)return find(p->s,p->n,"auto-f")<0?tracksof(p->s,p->n,width,0,t,64):0;
	for(int i=0;i<p->n;i++)quotes+=p->s[i]=='"'||p->s[i]=='\'';
	return quotes==2?64:0;
}
static void measure(int n,int *min,int *max){
	struct style *s=styles+n;int low=0,high=0,w;
	if(s->min>=0){*min=s->min;*max=s->max;return;}
	struct tape saved=tape;
	tape=(struct tape){0};
	if(!nodes[n].tag){tapeletters(n);tapeline();low=tape.narrowest;high=tape.widest;}
	else if((w=extent(n))>=0){high=w;low=nodes[n].tag==T_img?least(w,8):least(w,12);}
	else if(s->display==TABLE){
		int rows=0,columns=0,held=numbercount,base=startcells(),space=between(n);
		if(base>0){
			gather(n,&rows,&columns);
			int at=columns?measuredcells(base,columns,space):-1,used=0;
			for(int k=0;at>=0&&k<columns;k++){int *v=numbers+at+k*4;low+=v[0];high+=v[1];used+=v[1]>0;}
			low+=most(used-1,0);high+=most(used-1,0)*space;
			cellboxcount=base-1;numbercount=held;
		}
	}else if((s->display==FLEX&&s->down!=1)||s->display==GRID){
		int k=0,before=0,widest=0,narrow=0,wide=0,tracks=across(s),gapx=s->gapx==AUTO?0:edge(s->gapx,80);
		for(int c=nodes[n].child;c;c=nodes[c].next){
			int a,b;
			if(!isitem(c))continue;
			measure(c,&a,&b);
			if(!b)continue;
			int apart_=k++?most(gapx,s->display==GRID?1:apart(before,c)):0;
			if(nodes[c].tag&&(styles[c].column||(styles[c].area&&s->columns)))tracks=0;
			widest=most(widest,b);high+=b+apart_;before=c;
			if((k-1)%most(tracks,1)==0)narrow=wide=0;
			narrow+=a+(narrow?apart_:0);wide+=b+(wide?apart_:0);
			if(tracks){low=most(low,narrow);widest=most(widest,wide);}
			if(s->wrap||s->display==GRID)low=most(low,a);else low+=a+apart_;
		}
		if(s->display==GRID&&(tracks||(!s->columns&&!s->areas&&s->down!=2)))high=widest;
	}else{
		tapechildren(n);tapeline();
		low=tape.narrowest;high=most(tape.widest+tape.floats,tape.narrowest);
		if(nodes[n].tag==T_summary&&s->item)high+=4;
	}
	tape=saved;
	if(nodes[n].tag&&s->display!=CONTENTS){
		int edges=edge(s->margin[1],80)+edge(s->margin[3],80)+edge(s->padding[1],80)+edge(s->padding[3],80);
		if(s->w!=AUTO&&!share(s->w)&&extent(n)<0){high=(short)s->w>0?spanof(s->w,0):high;low=least(low,high);edges=edge(s->margin[1],80)+edge(s->margin[3],80);}
		if(s->most!=AUTO&&!share(s->most)){high=least(high,spanof(s->most,0));low=least(low,high);}
		if(s->least!=AUTO&&!share(s->least)){int v=least(spanof(s->least,0),width);high=most(high,v);low=most(low,v);}
		low+=edges;high+=edges;
	}
	s->min=least(low,16000);s->max=clamp(high,s->min,16000);
	*min=s->min;*max=s->max;
}

static void solid(int kind,int w,int h,int item,int what){
	flushword();
	if(flow.lined&&flow.col>flow.start&&flow.col+flow.space+w>flow.stop)closeline();
	openline();
	if(flow.col>flow.start)flow.col+=flow.space;
	flow.space=0;w=clamp(w,1,flow.stop-flow.col);
	struct run *r=addrun(kind|(h>1?128:0),flow.col,w,item);
	if(r)r->text=what;
	for(int k=1;kind!=R_PICTURE&&k<h;k++)if((r=addrun(kind|128,flow.col,w,item))){r->row+=k;r->text=kind==R_TEXT?what:k;}
	flow.col+=w;flow.tall=most(flow.tall,h);
}
static void underlay(int n,int rows){
	struct run *r=runs+runcount-1;
	if(!styles[n].wall||!runcount||grow(&boxes,&boxcap,boxcount+1,sizeof(*boxes))<0)return;
	r->kind|=128;boxes[boxcount++]=(struct box){.row=flow.row,.rows=rows,.col=r->col,.cols=r->n,.node=n,.tight=1};
}
static int roomy(void){return runcount+flow.row+lettercount-documentletters<1<<20;}
static void sprite(int n){
	struct style *s=styles+n;int cols=least(colsof(s),width),rows=tallof(s),at=lettercount;
	if(s->flags&HIDE||!roomy())return;
	for(int i=0;i<cols;i++)addletter(0xa0);
	solid(R_TEXT,cols,rows,s->item,at);underlay(n,rows);
}
static void image(int n){
	struct node *e=nodes+n;struct style *s=styles+n;int cols,rows;char alt[160];
	if(s->flags&HIDE)return;
	picturesize(n,most(1,flow.w),&cols,&rows);
	if(cols&&number10(n,"height",9)<5){if(cols>1){flushword();openline();flow.col=least(flow.col+cols,flow.stop);}return;}
	if(cols&&visible(n)){solid(R_PICTURE,cols,rows,s->item,e->picture-1);underlay(n,rows);return;}
	if(e->picture)pictures[e->picture-1].spot=flow.row;
	caption(n,alt,sizeof(alt));
	if(!alt[0])return;
	struct cell c=pen(n);
	c.cp='[';letter(c);opening=1;say(n,alt);opening=0;c.cp=']';letter(c);
}
static int replaced(int n){
	struct node *e=nodes+n;struct style *s=styles+n;
	if(sprited(n)){sprite(n);return 1;}
	switch(e->tag){
	case T_br:linebreak();if(s->clear)clearance(s->clear&3);return 1;
	case T_wbr:flushword();return 1;
	case T_img:image(n);return 1;
	case T_hr:{
		flushword();openline();
		struct run *r=addrun(R_TEXT,flow.col,flow.stop-flow.col,0);
		if(r){for(int i=flow.col;i<flow.stop;i++)addletter(0x2500);flow.col=flow.stop;}
		return 1;}
	case T_input:case T_select:case T_textarea:
		if(e->item&&items[e->item-1].kind!=K_HIDDEN&&!(s->flags&HIDE))solid(R_CONTROL,fieldwidth(e->item-1),most(1,items[e->item-1].rows),e->item,0);
		return 1;
	case T_iframe:if(e->item)say(n,tube(pool+items[e->item-1].href,"/embed/")?"[video]":"[frame]");return 1;
	case T_audio:if(e->item)say(n,"[audio]");return 1;
	case T_video:
		if(!e->item)return 1;
		if(visible(n)){image(n);linebreak();}
		say(n,"[video]");return 1;
	case T_frame:{
		char name[64];
		endline();
		if(!e->item)return 1;
		say(n,"[frame:");spacer(1);value(n,"name",name,sizeof(name));say(n,name[0]?name:pool+items[e->item-1].href);
		struct cell c=pen(n);c.cp=']';letter(c);endline();return 1;}
	}
	return 0;
}
static void column(int n){
	struct style *s=styles+n;int gap=rowsof(s->gapy);
	for(int c=nodes[n].child;c&&!full;c=nodes[c].next){
		if(!isitem(c))continue;
		int w=s->centre&&nodes[c].tag?outer(c,flow.w):flow.w;
		if(w&&w<flow.w){
			endline();settle_gap();
			int by=(flow.w-w)/(s->centre==CENTER?2:1),bottom=isolate(c,flow.x+by,w,flow.row);
			if(bottom>flow.row)flow.row=bottom;
		}else{walk(c);endline();}
		flow.gap=most(flow.gap,gap);
	}
}
static void contents(int n){
	struct style *s=styles+n;
	if(replaced(n))return;
	if(s->display==TABLE)table(n);
	else if(s->display==GRID)grid(n);
	else if(s->display==FLEX&&s->down!=1)rowitems(n);
	else if(s->display==FLEX)column(n);
	else children(n);
}
static void block(int n){
	struct style *s=styles+n;const struct style *up=styles+nodes[n].parent;struct flow saved;
	uint tag=nodes[n].tag;
	int fit=fitted,W=flow.w,held=holecount,box=-1,own=s->tone!=(nodes[n].parent?up->tone:canvas)&&s->flags&OWNPAPER,wall=s->wall&&tag!=T_html&&tag!=T_body&&!sprited(n);
	fitted=0;
	int ox=flow.x,ow=flow.w;
	if((tag==T_html||tag==T_body)&&s->tone==canvas)own=0;
	endline();
	if(s->clear&3)clearance(s->clear&3);
	if((s->display==TABLE||s->display==FLEX||s->display==GRID||s->cut)&&holecount>flow.holes){
		int row=flow.row+(flow.fresh?0:flow.gap),to,l,r,min,max;
		measure(n,&min,&max);
		for(bounds(row,&l,&r);r-l<least(min,W)&&(to=below(row));bounds(row,&l,&r))row=to;
		if(row>flow.row+(flow.fresh?0:flow.gap)){flow.row=row;flow.gap=0;flow.fresh=1;}
		flow.x=l;flow.w=W=most(r-l,1);
	}
	int left=edge(s->margin[3],W),right=edge(s->margin[1],W),in=edge(s->padding[3],W),out=edge(s->padding[1],W);
	if(W-left-right-in-out<least(W,14))left=right=in=out=0;
	int avail=W-left-right,w=avail;
	if(!fit){
		int min=0,max=0;
		if(s->w!=AUTO&&spanof(s->w,W)>0)w=spanof(s->w,W);
		else if(s->display==TABLE){measure(n,&min,&max);w=max-left-right;}
		if(s->most!=AUTO&&spanof(s->most,W)>0)w=least(w,spanof(s->most,W));
		if(s->least!=AUTO)w=most(w,spanof(s->least,W));
		if(w<avail){measure(n,&min,&max);w=most(w,min-left-right);}
		w=clamp(w,1,avail);
		if((s->margin[1]==AUTO&&s->margin[3]==AUTO)||up->flags&MIDDLE)left+=(avail-w)/2;
		else if(s->margin[3]==AUTO)left+=avail-w;
	}
	flow.gap=most(flow.gap,rowsof(s->margin[0]));
	int above=rowsof(s->padding[0]),under=rowsof(s->padding[2]);
	saved=flow;
	if((own||wall)&&grow(&boxes,&boxcap,boxcount+1,sizeof(*boxes))==0){
		settle_gap();
		box=boxcount;boxes[boxcount++]=(struct box){.row=flow.row,.col=flow.x+left,.cols=w,.bg=!own?0:s->tone?s->tone:PAPER,.node=n};
		flow.row+=least(above,1);flow.fresh=1;
	}else flow.gap=most(flow.gap,above);
	int fx=holder.x,fw=holder.w,fr=holder.row;
	if(s->off){holder.x=flow.x+left;holder.w=w;holder.row=flow.row+(flow.fresh?0:flow.gap);}
	flow.x+=left+in;flow.w=most(1,w-in-out);flow.align=s->align;
	if(tag==T_li&&!(s->flags&(BARE|HIDE))&&s->display==BLOCK&&up->display!=FLEX&&up->display!=GRID)flow.marker=n;
	if(tag==T_summary&&s->item&&items[s->item-1].kind==K_FOLD){say(n,items[s->item-1].checked?"[-]":"[+]");spacer(1);}
	contents(n);
	endline();
	if(flow.marker==n){openline();closeline();}
	if(s->clear&4||s->cut||box>=0)for(int i=held;i<holecount;i++)if(holes[i].end>flow.row+(flow.fresh?0:flow.gap)){flow.row=holes[i].end;flow.gap=flow.fresh=0;}
	flow.x=saved.x;flow.w=saved.w;flow.align=saved.align;
	holder.x=fx;holder.w=fw;holder.row=fr;
	if(box>=0&&wall&&s->h!=AUTO&&!share(s->h)&&roomy()&&flow.row<boxes[box].row+tallof(s)){flow.row=boxes[box].row+tallof(s);flow.gap=flow.fresh=0;under=0;}
	if(box>=0){
		if(flow.row==boxes[box].row+least(above,1)&&flow.fresh){boxcount=box;flow.row=saved.row;flow.gap=saved.gap;flow.fresh=saved.fresh;}
		else{flow.row+=least(under,1);flow.gap=flow.fresh=0;boxes[box].rows=flow.row-boxes[box].row;}
	}else flow.gap=most(flow.gap,under);
	flow.gap=most(flow.gap,rowsof(s->margin[2]));
	flow.x=ox;flow.w=ow;
}
static void walk(int n){
	struct node *e=nodes+n;struct style *s=styles+n;
	if(!s->display)return;
	if(!e->tag){words(n);return;}
	if(e->id&&e->id==fragment&&restore==-1){if(flow.lined&&flow.col>flow.start)restore=flow.row;else anchored=1;}
	if(s->off==1){flushword();if(overlay(n))return;}
	if(s->aside)floated(n);
	else if(s->display==CONTENTS)children(n);
	else if(s->display==INLINE){if(!replaced(n))inlined(n);}
	else if(s->display==ATOM||s->inner)atom(n);
	else block(n);
}

static int additem(int kind,int node){
	if(itemcount==65534||grow(&items,&itemcap,itemcount+1,sizeof(*items))<0)return -1;
	items[itemcount]=(struct item){.kind=kind,.form=openform,.href=-1,.name=-1,.value=-1,.line=-1,.node=node};
	nodes[node].item=itemcount+1;
	return itemcount++;
}
static int restored(int i){
	if(!keeping||i>=keptcount||kept[i].kind!=items[i].kind)return 0;
	items[i].checked=kept[i].checked;items[i].text=kept[i].text;items[i].cap=kept[i].cap;kept[i].text=0;return 1;
}
static void hold(int i){
	const char *text=pool+items[i].value;
	int n=len(text)+1;
	if(grow(&items[i].text,&items[i].cap,n,1)==0)copybytes(items[i].text,text,n);
}
static int addnode(uint tag){
	if(grow(&nodes,&nodecap,nodecount+1,sizeof(*nodes))<0)return 0;
	int n=nodecount++,up=depth?stack[depth-1]:0;struct node *p=nodes+up;
	nodes[n]=(struct node){.tag=tag,.parent=up};
	if(!n)return 0;
	nodes[n].nth=!!tag;
	if(p->last){nodes[p->last].next=n;nodes[n].nth+=nodes[p->last].nth;}
	else p->child=n;
	p->last=n;return n;
}
static void push(int n){if(depth<DEPTH)stack[depth++]=n;}
static int opened(uint tag){return depth>1&&nodes[stack[depth-1]].tag==tag;}
static void ensure(uint tag){
	if(depth==1){int n=addnode(T_html);nodes[n].at=attrcount;push(n);}
	if(tag==T_head||tag==T_body||tag==T_frameset)return;
	if(depth>2&&nodes[stack[2]].tag==T_head)depth=2;
	if(depth==2){int n=addnode(T_body);nodes[n].at=attrcount;push(n);}
}
static int headish(uint t){
	switch(t){case T_title:case T_meta:case T_link:case T_style:case T_script:case T_base:case T_template:case T_noscript:return 1;}
	return 0;
}
static int cellular(uint t){return t==T_td||t==T_th||t==T_caption;}
static int sectional(uint t){return t==T_tbody||t==T_thead||t==T_tfoot;}
static void shut(uint a,uint b,uint stop,uint stop2){
	for(int i=depth-1;i>0;i--){
		uint t=nodes[stack[i]].tag;
		if(t==a||t==b){depth=i;return;}
		if(t==stop||t==stop2||t==T_table||cellular(t))return;
	}
}
static void shuttable(int level){
	for(int i=depth-1;i>0;i--){
		uint t=nodes[stack[i]].tag;
		if(t==T_table){depth=i+1;return;}
		if(level<2&&sectional(t)){depth=i+1;return;}
		if(level<1&&t==T_tr){depth=i+1;return;}
	}
}
static int tabled(void){for(int i=depth-1;i>0;i--)if(nodes[stack[i]].tag==T_table)return 1;return 0;}
static void textnode(const char *p,const char *end){
	const char *q=p;
	while(q<end&&blankchar(*q))q++;
	uint up=nodes[stack[depth-1]].tag;
	if(q==end&&(depth<3||up==T_table||up==T_tr||sectional(up)||up==T_head))return;
	if(q<end)ensure(T_div);
	int before=nodes[stack[depth-1]].last,n=before&&!nodes[before].tag&&nodes[before].at+nodes[before].n==lettercount?before:addnode(0);
	if(grow(&letters,&lettercap,lettercount+(end-p)*4,sizeof(*letters))<0||!n)return;
	if(n!=before)nodes[n].at=lettercount;
	uint *to=letters+lettercount;
	while(p<end){
		uint c=(uchar)*p;
		if(c<0x80&&c!='&'){p++;if(c!='\r'&&c!=12)*to++=c;else if(c==12)*to++=' ';continue;}
		c=next(&p,end);
		const char *as=c==0xa0?0:plain(c);
		if(as)while(*as)*to++=(uchar)*as++;
		else *to++=c;
	}
	lettercount=to-letters;nodes[n].n=lettercount-nodes[n].at;
}
static const char *tagattributes(const char *p,const char *end,int n){
	nodes[n].at=attrcount;nodes[n].class=classcount;
	static uint idname,classname;
	if(!idname){idname=hash("id",2);classname=hash("class",5);}
	while(p<end&&*p!='>'){
		while(p<end&&(blankchar(*p)||*p=='/'))p++;
		const char *name=p;uint h=2166136261u;
		while(p<end&&!blankchar(*p)&&*p!='='&&*p!='>'&&*p!='/')h=(h^lower((uchar)*p++))*16777619;
		struct attribute a={h?h:1,0,""};int k=p-name;
		while(p<end&&blankchar(*p))p++;
		if(p<end&&*p=='='&&k){
			for(p++;p<end&&blankchar(*p);p++);
			char q=p<end&&(*p=='"'||*p=='\'')?*p++:0;
			a.value=p;
			if(q)while(p<end&&*p!=q)p++;
			else while(p<end&&!blankchar(*p)&&*p!='>')p++;
			a.n=p-a.value;
			if(q&&p<end)p++;
		}
		if(!k){if(p<end&&*p!='>')p++;continue;}
		if(grow(&attributes,&attrcap,attrcount+1,sizeof(a))<0)return end;
		attributes[attrcount++]=a;
		if(a.name==idname)nodes[n].id=a.n?hash(a.value,a.n):0;
		else if(a.name==classname)for(int i=0,j;i<a.n;i=j){
			while(i<a.n&&blankchar(a.value[i]))i++;
			for(j=i;j<a.n&&!blankchar(a.value[j]);)j++;
			if(j>i&&grow(&classes,&classcap,classcount+1,sizeof(uint))==0)classes[classcount++]=hash(a.value+i,j-i);
		}
	}
	nodes[n].n=attrcount-nodes[n].at;nodes[n].classes=classcount-nodes[n].class;
	return p<end?p+1:p;
}
static void meta(int n){
	char kind[32];
	if(value(n,"charset",kind,sizeof(kind))>0)latin=charset(kind,len(kind));
	if(value(n,"name",kind,sizeof(kind))>0&&same(kind,len(kind),"color-scheme")&&value(n,"content",kind,sizeof(kind))>0&&find(kind,len(kind),"dark")>=0&&dark)darkpage=1;
	if(value(n,"http-equiv",kind,sizeof(kind))<1||value(n,"content",scratch,sizeof(scratch))<1)return;
	int k=len(scratch),at=find(scratch,k,"charset=");
	if(same(kind,len(kind),"content-type")&&at>=0)latin=charset(scratch+at+8,k-at-8);
	at=find(scratch,k,"url=");
	if(same(kind,len(kind),"refresh")&&at>=0&&scratch[0]=='0'){
		char *u=scratch+at+4;
		if(*u=='\''||*u=='"'){u++;int e=len(u);if(e&&(u[e-1]=='\''||u[e-1]=='"'))u[e-1]=0;}
		if(resolve(u,refreshurl,sizeof(refreshurl))==0)refresh=1;
	}
}
static struct sheet *addsheet(const char *url,const struct attribute *media){
	int i=0;
	while(i<sheetcount&&(url?!sheets[i].url||!eq(sheets[i].url,url):sheets[i].url||sheets[i].used))i++;
	if(i<sheetcount&&sheets[i].used)return 0;
	if(i==sheetcount){
		char *own=url?duplicate(url):0;
		if((url&&!own)||grow(&sheets,&sheetcap,sheetcount+1,sizeof(*sheets))<0){free(own);return 0;}
		sheets[sheetcount++]=(struct sheet){.url=own};
	}
	if(grow(&places,&placecap,placecount+1,sizeof(int))<0)return 0;
	places[placecount++]=i;
	sheets[i].used=1;sheets[i].media=media?media->value:0;sheets[i].median=media?media->n:0;
	return sheets+i;
}
static void sheetlink(int n){
	char rel[48];
	if(value(n,"rel",rel,sizeof(rel))<1||find(rel,len(rel),"stylesheet")<0||find(rel,len(rel),"alternate")>=0||attribute(n,"disabled"))return;
	if(value(n,"href",scratch,sizeof(scratch))<1||resolve(scratch,joined,sizeof(joined))<0)return;
	struct attribute *only=attribute(n,"media");
	if(only&&same(only->value,only->n,"print"))only=attribute(n,"onload")?0:only;
	if(only&&same(only->value,only->n,"print"))return;
	addsheet(joined,only);
}
static int candidate(const char *s,int n){
	int best=-1,score=0;
	for(int i=0;i<n;){
		while(i<n&&(blankchar(s[i])||s[i]==','))i++;
		int from=i;
		while(i<n&&!blankchar(s[i]))i++;
		int to=i;
		if(to>from&&s[to-1]==',')to--;
		while(i<n&&blankchar(s[i]))i++;
		const char *p=s+i;float v=decimal(&p,s+n);
		int wide=p<s+n&&*p=='w'?(int)v:p<s+n&&*p=='x'?(int)(v*500):500;
		while(i<n&&s[i]!=',')i++;
		if(to>from&&(best<0||(score<600?wide>score:wide>=600&&wide<score))){best=from;score=wide;joined[0]=0;if(to-from<(int)sizeof(joined)){copybytes(joined,s+from,to-from);joined[to-from]=0;}}
	}
	return best;
}
static void addpicture(int n){
	static const char *const poster[]={"poster",0},*const plain[]={"data-src","data-lazy-src","data-original","data-lazy","src",0},*const sets[]={"srcset","data-srcset","data-lazy-srcset",0};
	const char *const *names=nodes[n].tag==T_video?poster:plain;int found=0;
	for(int i=0;names[i]&&!found;i++)found=value(n,names[i],scratch,sizeof(scratch))>0&&!begins(scratch,len(scratch),"data:")&&scratch[0]!='{'&&scratch[0]!='[';
	int up=nodes[n].parent;
	for(int c=nodes[up].tag==T_picture?nodes[up].child:0,mine=n;!found&&mine;mine=c?c:0,c=c?nodes[c].next:0){
		for(int i=0;sets[i]&&!found;i++){
			struct attribute *a=attribute(mine,sets[i]);
			if(!a||(mine!=n&&(is(mine,"type","image/avif")||is(mine,"type","image/webp")))||candidate(a->value,a->n)<0||begins(joined,len(joined),"data:"))continue;
			found=decoded(scratch,sizeof(scratch),joined,joined+len(joined))>0;
		}
	}
	if(!found||resolve(scratch,joined,sizeof(joined))<0)return;
	int w=number10(n,"width",0),h=number10(n,"height",9);
	if((w&&w<5)||h<5)return;
	nodes[n].picture=picture(joined,mix(hash(joined,len(joined)),w),0);
}
static void addlink(int n,const char *name){
	if(value(n,name,scratch,sizeof(scratch))<1||begins(scratch,len(scratch),"about:"))return;
	int href=link(scratch),i=href<0?-1:additem(K_LINK,n);
	if(i>=0)items[i].href=href;
}
static void addcontrol(int n){
	char type[16];
	value(n,"type",type,sizeof(type));
	int k=len(type),kind=same(type,k,"checkbox")?K_CHECK:same(type,k,"radio")?K_RADIO:same(type,k,"hidden")?K_HIDDEN:same(type,k,"submit")||same(type,k,"image")?K_SUBMIT:K_TEXT;
	if((openform<0&&kind!=K_CHECK&&kind!=K_RADIO)||same(type,k,"button")||same(type,k,"reset")||same(type,k,"file"))return;
	int i=additem(kind,n);
	if(i<0)return;
	items[i].name=keepvalue(n,"name");items[i].value=keepvalue(n,"value");items[i].secret=same(type,k,"password");
	if(kind==K_SUBMIT&&items[i].value>=0&&unreadable(pool+items[i].value)&&(value(n,"title",scratch,sizeof(scratch))>0||value(n,"alt",scratch,sizeof(scratch))>0))items[i].href=keep(scratch,len(scratch));
	if(items[i].value<0)items[i].value=kind==K_SUBMIT?keep("Submit",6):kind==K_CHECK||kind==K_RADIO?keep("on",2):keep("",0);
	if(!restored(i)){if(kind==K_TEXT)hold(i);items[i].checked=!!attribute(n,"checked");}
	items[i].width=clamp(number10(n,"size",FIELDW),4,200)+2;
}
static void select(int n,const char *p,const char *end){
	char label[128];
	int i=openform<0?-1:additem(K_SELECT,n),widest=1,chosen=0;
	if(i<0)return;
	items[i].name=keepvalue(n,"name");items[i].options=optioncount;
	while(p<end){
		int at=find(p,end-p,"<option"),k=0;
		if(at<0)break;
		int held=attrcount,option=addnode(T_option);
		if(!option)break;
		p=tagattributes(p+at+7,end,option);
		int has=keepvalue(option,"value");
		if(attribute(option,"selected"))chosen=items[i].count;
		attrcount=held;nodes[option].n=0;
		while(p<end&&blankchar(*p))p++;
		while(p<end&&*p!='<'&&k<(int)sizeof(label)-5){uint c=next(&p,end);k+=utf8(label+k,c<128&&blankchar(c)?' ':c);}
		while(k&&label[k-1]==' ')k--;
		label[k]=0;widest=most(widest,k);
		if(grow(&options,&optioncap,optioncount+1,sizeof(*options))<0)break;
		int label_=keep(label,k);
		options[optioncount++]=(struct option){label_,has<0?label_:has};items[i].count++;
	}
	if(!restored(i))items[i].checked=chosen;
	items[i].width=clamp(widest,1,60)+4;
	if(!items[i].count)items[i].kind=K_HIDDEN;
}
static void textarea(int n,const char *p,const char *end){
	int i=openform<0?-1:additem(K_TEXT,n);
	if(i<0)return;
	items[i].name=keepvalue(n,"name");items[i].value=keeptext(p,end);items[i].multi=1;
	items[i].width=clamp(number10(n,"cols",FIELDW),4,200)+2;
	if(!restored(i))hold(i);
}
static void settitle(const char *p,const char *end){
	int t=0;
	while(p<end&&blankchar(*p))p++;
	while(p<end&&t<(int)sizeof(title)-5){
		uint c=next(&p,end);const char *s=plain(c);
		if(s)for(;*s&&t<(int)sizeof(title)-5;s++)title[t++]=*s;
		else t+=utf8(title+t,c<32?' ':c);
	}
	title[t]=0;
}
static void newform(int n){
	char kind[32];
	if(grow(&forms,&formcap,formcount+1,sizeof(*forms))<0)return;
	value(n,"action",scratch,sizeof(scratch));
	int action=resolve(scratch,joined,sizeof(joined))<0?-1:keep(joined,len(joined)),post=is(n,"method","post");
	value(n,"enctype",kind,sizeof(kind));
	openform=formcount;forms[formcount++]=(struct form){action,post,same(kind,len(kind),"multipart/form-data")};
}
static const char *begin(uint tag,const char *p,const char *end){
	if(tag==T_html&&depth>1){while(p<end&&*p!='>')p++;return p<end?p+1:p;}
	if(tag!=T_html&&(depth<3||nodes[stack[2]].tag==T_head)){
		if(tag==T_head||(headish(tag)&&(depth<2||nodes[stack[1]].last==0||nodes[nodes[stack[1]].last].tag!=T_body))){
			ensure(T_head);
			if(depth==2&&tag!=T_head){int n=addnode(T_head);nodes[n].at=attrcount;push(n);}
		}else{if(tag==T_body||tag==T_frameset){ensure(tag);depth=2;}else ensure(tag);}
	}
	int n,up;
	switch(tag){
	case T_body:case T_head:if(depth>2){while(p<end&&*p!='>')p++;return p<end?p+1:p;}break;
	case T_li:shut(T_li,T_li,T_ul,T_ol);shut(T_p,T_p,T_li,T_li);break;
	case T_dt:case T_dd:shut(T_dt,T_dd,T_dl,T_dl);shut(T_p,T_p,T_dl,T_dl);break;
	case T_a:shut(T_a,T_a,T_a,T_a);break;
	case T_button:shut(T_button,T_button,T_form,T_form);break;
	case T_caption:case T_colgroup:case T_thead:case T_tbody:case T_tfoot:if(tabled())shuttable(2);break;
	case T_tr:
		if(!tabled())break;
		shuttable(1);
		if(opened(T_table)){n=addnode(T_tbody);nodes[n].at=attrcount;push(n);}
		break;
	case T_td:case T_th:
		if(!tabled())break;
		shuttable(0);
		if(opened(T_table)){n=addnode(T_tbody);nodes[n].at=attrcount;push(n);}
		if(depth&&sectional(nodes[stack[depth-1]].tag)){n=addnode(T_tr);nodes[n].at=attrcount;push(n);}
		break;
	default:
		if(isblock(tag)||tag==T_table){
			shut(T_p,T_p,T_button,T_button);
			up=nodes[stack[depth-1]].tag;
			if(tag>=T_h1&&tag<=T_h6&&up>=T_h1&&up<=T_h6)depth--;
		}
	}
	if(!(n=addnode(tag)))return end;
	p=tagattributes(p,end,n);
	switch(tag){
	case T_base:if(value(n,"href",scratch,sizeof(scratch))>0&&resolve(scratch,joined,sizeof(joined))==0)copystr(base,sizeof(base),joined);break;
	case T_meta:meta(n);break;
	case T_link:sheetlink(n);break;
	case T_img:addpicture(n);break;
	case T_input:addcontrol(n);break;
	case T_a:
		if(!nodes[n].id){struct attribute *a=attribute(n,"name");if(a)nodes[n].id=hash(a->value,a->n);}
		addlink(n,"href");break;
	case T_frame:case T_iframe:addlink(n,"src");break;
	case T_video:addpicture(n);addlink(n,"src");break;
	case T_audio:addlink(n,"src");break;
	case T_source:
		up=stack[depth-1];
		if(value(n,"type",scratch,sizeof(scratch))>0&&begins(scratch,len(scratch),"application/")&&!begins(scratch,len(scratch),"application/ogg"))break;
		if((nodes[up].tag==T_audio||nodes[up].tag==T_video)&&!nodes[up].item){addlink(n,"src");nodes[up].item=nodes[n].item;}
		break;
	case T_details:{
		int i=additem(K_FOLD,n);
		if(i>=0&&!restored(i))items[i].checked=!!attribute(n,"open");
		break;}
	case T_label:additem(K_LABEL,n);break;
	case T_form:newform(n);if(depth&&(opened(T_table)||opened(T_tr)||sectional(nodes[stack[depth-1]].tag)))return p;break;
	case T_button:{
		int i=openform<0||is(n,"type","button")||is(n,"type","reset")?-1:additem(K_SUBMIT,n);
		if(i<0)break;
		items[i].name=keepvalue(n,"name");items[i].value=keepvalue(n,"value");
		if(items[i].value<0)items[i].value=keep("",0);
		items[i].href=keepvalue(n,attribute(n,"aria-label")?"aria-label":"title");
		break;}
	}
	if(isvoid(tag))return p;
	const char *stop=tag==T_script?"</script":tag==T_style?"</style":tag==T_title?"</title":tag==T_select?"</select":tag==T_textarea?"</textarea":tag==T_svg?"</svg":tag==T_iframe?"</iframe":tag==T_xmp?"</xmp":tag==T_noembed?"</noembed":0;
	if(!stop){
		if(tag==T_template&&attribute(n,"shadowrootmode"))nodes[n].tag=T_div;
		push(n);
		return p;
	}
	if(tag==T_svg&&p[-1]=='>'&&p[-2]=='/')return p;
	int m=find(p,end-p,stop);
	const char *last=m<0?end:p+m;
	if(tag==T_style){
		struct sheet *t=addsheet(0,attribute(n,"media"));
		if(t){t->text=(char *)p;t->n=last-p;t->ready=1;}
	}else if(tag==T_title){if(!title[0])settitle(p,last);}
	else if(tag==T_select){push(n);select(n,p,last);depth--;}
	else if(tag==T_textarea)textarea(n,p,last);
	else if(tag==T_xmp){push(n);textnode(p,last);depth--;}
	while(last<end&&*last!='>')last++;
	return last<end?last+1:last;
}
static int formatting(uint t){
	switch(t){case T_a:case T_b:case T_big:case T_code:case T_font:case T_ins:case T_kbd:case T_mark:case T_nobr:case T_s:case T_strike:case T_strong:case T_tt:case T_u:case T_button:return 1;}
	return t==(hash("i",1)|1u<<31)||t==(hash("em",2)|1u<<31)||t==(hash("small",5)|1u<<31);
}
static void finish(uint tag){
	if(tag==T_body||tag==T_html)return;
	if(tag==T_form)openform=-1;
	if(tag==T_br){static const char none[]="";begin(tag,none,none);return;}
	int structural=tag==T_table||tag==T_tr||sectional(tag)||cellular(tag),i=depth-1,loose=!structural&&!isblock(tag)&&!formatting(tag);
	for(;i>0;i--){
		uint t=nodes[stack[i]].tag;
		if(t==tag)break;
		if(t==T_table||(!structural&&cellular(t))||(loose&&(isblock(t)||cellular(t)))){i=0;break;}
	}
	if(i>0)depth=i;
	else if(tag==T_p&&depth>2){int n=addnode(T_p);nodes[n].at=attrcount;}
}
static void markup(const char *p,const char *end){
	while(p<end&&!full){
		const char *from=p;
		while(p<end&&(*p!='<'||p+1==end||(!(lower(p[1])>='a'&&lower(p[1])<='z')&&p[1]!='/'&&p[1]!='!'&&p[1]!='?')))p++;
		if(p>from)textnode(from,p);
		if(p>=end)break;
		if(end-p>=4&&p[1]=='!'&&p[2]=='-'&&p[3]=='-'){int k=find(p+4,end-p-4,"-->");p=k<0?end:p+k+7;continue;}
		if(end-p>=9&&begins(p,9,"<![cdata[")){int k=find(p+9,end-p-9,"]]>");if(k<0)k=end-p-9;textnode(p+9,p+9+k);p=k+12>end-p?end:p+k+12;continue;}
		int closing=p+1<end&&p[1]=='/',n=0;
		const char *name=p+1+closing;
		while(name+n<end&&((lower(name[n])>='a'&&lower(name[n])<='z')||(n&&!blankchar(name[n])&&name[n]!='>'&&name[n]!='/')))n++;
		if(!n){while(p<end&&*p!='>')p++;if(p<end)p++;continue;}
		uint tag=tagid(name,n);
		if(!closing){p=begin(tag,name+n,end);continue;}
		for(p=name+n;p<end&&*p!='>';)p++;
		if(p<end)p++;
		finish(tag);
	}
}

static void forgetsheet(struct sheet *t){forgetcss(&t->css);if(t->url)free(t->text);free(t->url);}
static void build(struct entry *e,int preserve){
	struct item *swap=kept;int cap=keptcap,typed=len(e->type);
	kept=items;keptcap=itemcap;keptcount=itemcount;items=swap;itemcap=cap;keeping=preserve;
	nodecount=attrcount=classcount=lettercount=itemcount=formcount=optioncount=poolcount=placecount=depth=full=refresh=darkpage=0;
	openform=-1;title[0]=0;
	for(int i=0;i<sheetcount;i++){sheets[i].used=0;if(!sheets[i].url){forgetsheet(sheets+i);sheets[i]=(struct sheet){0};}}
	for(int i=0;i<picturecount;i++)pictures[i].spot=-1;
	copystr(base,sizeof(base),e->url);
	int at=find(e->type,typed,"charset=");
	latin=at<0?UTF8:charset(e->type+at+8,typed-at-8);
	const char *p=e->body,*end=p+e->n;
	if(e->n>2&&(uchar)p[0]==0xef&&(uchar)p[1]==0xbb&&(uchar)p[2]==0xbf)p+=3;
	addnode(T_text);push(0);
	if(begins(e->type,typed,"text/html")||begins(e->type,typed,"application/xhtml"))markup(p,end);
	else{ensure(T_div);push(addnode(T_pre));literal=1;textnode(p,end);literal=0;}
	for(int i=0;i<keptcount;i++)free(kept[i].text);
	keptcount=0;documentletters=lettercount;
}
static void indexrows(void){
	int rows=0;
	for(int i=0;i<runcount;i++)rows=most(rows,runs[i].row+1);
	for(int i=0;i<boxcount;i++)rows=most(rows,boxes[i].row+boxes[i].rows);
	linecount=most(rows,flow.row);
	if(grow(&rowstart,&rowcap,linecount+2,sizeof(int))<0||grow(&order,&ordercap,runcount+1,sizeof(int))<0){linecount=runcount=0;return;}
	for(int i=0;i<=linecount+1;i++)rowstart[i]=0;
	for(int i=0;i<runcount;i++)rowstart[clamp(runs[i].row,0,linecount-1)+2]++;
	for(int i=2;i<=linecount+1;i++)rowstart[i]+=rowstart[i-1];
	for(int i=0;i<runcount;i++)order[rowstart[clamp(runs[i].row,0,linecount-1)+1]++]=i;
	for(int i=0;i<itemcount;i++)items[i].line=-1;
	for(int i=0;i<runcount;i++){
		struct run *r=runs+i;
		if(r->kind==R_PICTURE)pictures[r->text].spot=r->row;
		if(!r->item)continue;
		struct item *t=items+r->item-1;
		if(r->kind==R_CONTROL){if(!r->text){t->line=r->row;t->col=r->col;t->width=r->n;}}
		else if(t->line<0){t->line=r->row;t->col=r->col;}
	}
}
static int imports(int place){
	struct sheet *t=sheets+places[place];char held[URLMAX],url[URLMAX];int added=0;
	const char *s=t->text,*end=s+t->n,*from;
	if(t->ready<1||t->n<8||(t->median&&!media(t->media,t->median)))return 0;
	copystr(held,sizeof(held),base);
	if(t->url)copystr(base,sizeof(base),t->url);
	for(;placecount<200;s++){
		gap(&s,end);
		if(end-s>1&&s[0]=='/'&&s[1]=='*'){int k=find(s+2,end-s-2,"*/");if(k<0)break;s+=k+3;continue;}
		const char *stop=statement(s,end);
		if(stop==end||*stop!=';'||*s!='@')break;
		if(begins(s,stop-s,"@import")){
			s+=7;
			int k=token(&s,stop,&from);
			if(begins(from,k,"url(")){from+=4;k-=5;}
			if(k>1&&(*from=='"'||*from=='\'')){from++;k-=2;}
			for(gap(&s,stop);begins(s,stop-s,"layer")||begins(s,stop-s,"supports(");gap(&s,stop)){const char *skip;token(&s,stop,&skip);}
			if(k>0&&k<URLMAX){
				copybytes(url,from,k);url[k]=0;
				struct sheet *new=resolve(url,joined,sizeof(joined))==0?addsheet(joined,0):0;
				if(new){
					new->media=s;new->median=stop-s;
					for(int i=placecount-1;i>place+added;i--){int q=places[i];places[i]=places[i-1];places[i-1]=q;}
					added++;
				}
			}
		}
		s=stop;
	}
	copystr(base,sizeof(base),held);
	return added;
}
static void hang(void){
	walls=0;
	for(int i=0;i<boxcount;i++){
		struct box *b=boxes+i;struct style *s=styles+b->node;struct picture *p=s->wall?pictures+s->wall-1:0;
		if(!p)continue;
		walls=1;p->paper=s->tone;p->whole|=s->tiles==(ACROSS|DOWN)||s->wallw==COVER;
		if(p->spot<0||b->row<p->spot)p->spot=b->row;
		if(!p->w)continue;
		int room=b->cols*cellw,rows=nodes[b->node].tag==T_body||nodes[b->node].tag==T_html?height-2:least(b->rows,1000),fit=(int)((float)rows*cellh*p->w/p->h);
		int wide=!s->wallw?p->w*cellw/8:s->wallw==COVER?most(room,fit):s->wallw==CONTAIN?least(room,fit):room*share(s->wallw)/100+(short)s->wallw*cellw/8;
		p->wide=clamp(wide,1,8000);p->high=clamp((int)((float)p->wide*p->h/p->w+.5f),1,16000);
		if((float)p->wide*p->high>6e6f)p->ready=-1;
	}
}
static void arrange(void){
	for(int i=0;i<BUCKETS;i++)buckets[i]=0;
	for(int i=0;i<ownedcount;i++)free(owned[i]);
	for(int i=0;i<variablecap;i++)variables[i].scope=0;
	piececount=scopecount=1;
	chaincount=ownedcount=variablecount=runcount=boxcount=cellboxcount=numbercount=holecount=wordlen=wordcols=anchored=opening=checking=canvas=lineboxes=fitted=full=0;
	scheme=darkpage;lettercount=documentletters;inner.declarationcount=0;
	if(!nodecount)return;
	for(int i=0;i<placecount;)if(!imports(i))i++;
	for(int i=0;i<placecount;i++){
		struct sheet *t=sheets+places[i];
		if(t->ready<1||(t->median&&!media(t->media,t->median)))continue;
		if(!t->css.width||t->css.width!=width||t->css.dark!=dark){
			int held=scheme;
			forgetcss(&t->css);scheme=0;
			stylesheet(&t->css,t->text,t->n);
			t->css.width=width;t->css.dark=dark;t->css.scheme=scheme;t->css.url=t->url;scheme|=held;
		}
		scheme|=t->css.scheme;
		addrules(&t->css);
	}
	cascadeall();
	if(full)return;
	int page_=nodes[0].child?nodes[0].child:0,body=0;
	for(int c=page_?nodes[page_].child:0;c;c=nodes[c].next)if(nodes[c].tag==T_body)body=c;
	canvas=page_&&styles[page_].flags&OWNPAPER?styles[page_].tone:body?styles[body].tone:0;
	int root=page_&&styles[page_].wall?page_:body&&styles[body].wall?body:0;
	if(root&&grow(&boxes,&boxcap,1,sizeof(*boxes))==0)boxes[boxcount++]=(struct box){.cols=width,.bg=canvas,.node=root};
	flow=(struct flow){.x=0,.w=width-1,.fresh=1};
	holder.x=holder.row=0;holder.w=flow.w;
	children(0);
	endline();
	for(int i=0;i<holecount;i++)flow.row=most(flow.row,holes[i].end);
	indexrows();
	if(root&&boxcount)boxes[0].rows=most(linecount,height);
	hang();
}
#endif
