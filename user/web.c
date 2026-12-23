#include "u.h"
#include "httpurl.h"

#define HOME "https://wiby.me/"
#define SEARCH "https://wiby.me/?q="
#define URLMAX 2048
#define BODYMAX (4*1024*1024)
#define CACHE 16
#define CACHEBYTES (8*1024*1024)
#define HISTORY 64
#define PICTURES 16
#define SHEETS 4
#define DEPTH 128
#define FIELDW 24

enum { BOLD=1, UNDER=2, PRE=4, HIDE=8, CENTER=16, RIGHT=32 };
enum { K_LINK, K_TEXT, K_CHECK, K_RADIO, K_SELECT, K_SUBMIT, K_HIDDEN };
enum { PAGE_LOAD, SHEET_LOAD, PICTURE_LOAD };

struct cell { uint cp; ushort item; uchar attr; };
struct line { int start,n,left; };
struct item { int kind,form,href,name,value,line,col,width,checked,options,count; char text[256]; };
struct form { int action,post; };
struct option { int label,value; };
struct picture { char *url; int line,col,rows,w,h,item,ready; };
struct sheet { char *url,*body; int n; };
struct rule { uint tag,id,class; uchar level,set,clear; signed char block; };
struct element { uint tag; uchar attr,block; int left,item,ordinal; };
struct entry { char *url,*body; int n,status,age; char type[64]; };
struct visit { char *url; int top; };
struct attribute { const char *name,*value; int nlen,vlen; };

static struct cell *cells;
static struct line *lines;
static struct item *items,*kept;
static struct form *forms;
static struct option *options;
static struct rule *rules;
static struct picture pictures[PICTURES];
static struct entry cache[CACHE],*page;
static struct visit visits[HISTORY];
static struct element stack[DEPTH];
static struct attribute attributes[24];
static char *pool;
static int cellcount,cellcap,linecount,linecap,itemcount,itemcap,keptcount,formcount,formcap;
static int optioncount,optioncap,rulecount,rulecap,poolcount,poolcap,picturecount,sheetcount;
static struct sheet sheets[SHEETS];
static int visitcount,visit=-1,clock,keptcap,keeping;
static int width=80,height=24,cellw=8,cellh=16,graphic,top,focus=-1,editing,quit,sized,full;
static int depth,attrcount,marker,blank,space,wordlen,tall,latin,refresh;
static uchar attr;
static int left,item,ordinal;
static struct cell word[256];
static char base[URLMAX],address[URLMAX],title[128],status[256],refreshurl[URLMAX],scratch[URLMAX],joined[URLMAX];
static char out[8192];
static int outn;

static struct { int active,fd,pid,kind,index,redirects,n,cap; char url[URLMAX],*buf; } job;
static int nextsheet,nextpicture,restore,refreshes;

static void copy(void *d,const void *s,int n){char *a=d;const char *b=s;while(n-->0)*a++=*b++;}
static int lower(int c){return c>='A'&&c<='Z'?c+32:c;}
static int blankchar(int c){return c==' '||c=='\n'||c=='\t'||c=='\r'||c=='\f';}
static int equal(const char *a,int n,const char *b){while(n&&*b&&*a==*b)a++,b++,n--;return !n&&!*b;}
static int same(const char *a,int n,const char *b){while(n&&*b&&lower((uchar)*a)==*b)a++,b++,n--;return !n&&!*b;}
static int begins(const char *a,int n,const char *b){while(*b&&n&&lower((uchar)*a)==*b)a++,b++,n--;return !*b;}
static int find(const char *s,int n,const char *t){for(int i=0;i<n;i++)if(begins(s+i,n-i,t))return i;return -1;}
static uint hash(const char *s,int n){uint h=2166136261u;while(n--)h=(h^lower((uchar)*s++))*16777619;return h;}
static int clampi(int v,int lo,int hi){return v<lo?lo:v>hi?hi:v;}
static void set(char *d,int cap,const char *s){int i=0;while(i<cap-1&&s[i]){d[i]=s[i];i++;}d[i]=0;}
static int append(char *d,int cap,const char *s){int n=len(d);if(n+len(s)>=cap)return -1;copy(d+n,s,len(s)+1);return 0;}
static int oom(void){full=1;return -1;}
static int grow(void *array,int *cap,int need,int size){
	void **p=array;
	if(need<=*cap)return 0;
	int next=*cap?*cap*2:64;
	while(next<need)next*=2;
	void *q=realloc(*p,next*size);
	if(!q)return oom();
	*p=q;*cap=next;return 0;
}
static int keep(const char *s,int n){
	if(grow(&pool,&poolcap,poolcount+n+1,1)<0)return 0;
	int at=poolcount;copy(pool+at,s,n);pool[at+n]=0;poolcount+=n+1;return at;
}

static void flush(void){send(1,out,outn);outn=0;}
static void emit(const char *s,int n){while(n--){if(outn==sizeof(out))flush();out[outn++]=*s++;}}
static void emits(const char *s){emit(s,len(s));}
static void emitn(int v){char t[12];int n=0;do t[n++]='0'+v%10;while(v/=10);while(n--)emit(t+n,1);}
static void emitcp(uint c){
	char b[4];int n=0;
	if(c<0x80)b[n++]=c;
	else if(c<0x800){b[n++]=0xc0|c>>6;b[n++]=0x80|(c&63);}
	else if(c<0x10000){b[n++]=0xe0|c>>12;b[n++]=0x80|(c>>6&63);b[n++]=0x80|(c&63);}
	else{b[n++]=0xf0|c>>18;b[n++]=0x80|(c>>12&63);b[n++]=0x80|(c>>6&63);b[n++]=0x80|(c&63);}
	emit(b,n);
}
static void moveto(int row,int col){emits("\033[");emitn(row+1);emits(";");emitn(col+1);emits("H");}

static const char entities[]="amp&lt<gt>quot\"apos'nbsp\240copy\251reg\256laquo\253raquo\273middot\267deg\260"
	"pound\243cent\242yen\245sect\247para\266times\327divide\367plusmn\261frac12\275frac14\274sup2\262"
	"eacute\351egrave\350ecirc\352euml\353agrave\340aacute\341acirc\342auml\344aring\345aelig\346ccedil\347"
	"iacute\355icirc\356iuml\357ntilde\361oacute\363ocirc\364ouml\366oslash\370szlig\337uacute\372ugrave\371"
	"ucirc\373uuml\374Eacute\311Agrave\300Auml\304Ouml\326Uuml\334Aring\305Ccedil\307iexcl\241iquest\277shy\255";
static const struct { const char *name; ushort cp; } wideentities[]={
	{"ndash",0x2013},{"mdash",0x2014},{"lsquo",0x2018},{"rsquo",0x2019},{"ldquo",0x201c},{"rdquo",0x201d},
	{"bull",0x2022},{"hellip",0x2026},{"trade",0x2122},{"euro",0x20ac},{"larr",0x2190},{"rarr",0x2192},
	{"uarr",0x2191},{"darr",0x2193},{"ensp",32},{"emsp",32},{"thinsp",32},{"minus",0x2212}
};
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
	while(s+n<end&&n<10&&((lower(s[n])>='a'&&lower(s[n])<='z')||(s[n]>='0'&&s[n]<='9')))n++;
	for(const char *e=entities;*e;){
		int k=0;while((e[k]>='a'&&e[k]<='z')||(e[k]>='A'&&e[k]<='Z')||(e[k]>='0'&&e[k]<='9'))k++;
		char name[12];copy(name,e,k);name[k]=0;
		if(equal(s,n,name)){*p=s+n+(s+n<end&&s[n]==';');return (uchar)e[k];}
		e+=k+1;
	}
	for(uint i=0;i<sizeof(wideentities)/sizeof(*wideentities);i++)if(equal(s,n,wideentities[i].name)){
		*p=s+n+(s+n<end&&s[n]==';');return wideentities[i].cp;
	}
	return 0;
}
static const ushort cp1252[32]={
	0x20ac,0xfffd,0x201a,0x192,0x201e,0x2026,0x2020,0x2021,0x2c6,0x2030,0x160,0x2039,0x152,0xfffd,0x17d,0xfffd,
	0xfffd,0x2018,0x2019,0x201c,0x201d,0x2022,0x2013,0x2014,0x2dc,0x2122,0x161,0x203a,0x153,0xfffd,0x17e,0x178
};
static uint single(uint c){return c>=0x80&&c<0xa0?cp1252[c-0x80]:c;}
static uint next(const char **p,const char *end,int markup){
	const char *s=*p;uint c=(uchar)*s;
	if(c=='&'&&markup){uint v=entity(p,end);if(v)return single(v);}
	*p=s+1;
	if(c<0x80)return c;
	int more=c>=0xf0&&c<0xf5?3:c>=0xe0?2:c>=0xc2?1:0;
	if(latin||!more||c>=0xf5||s+more>=end)return single(c);
	uint v=c&(63>>more);
	for(int i=1;i<=more;i++){if((s[i]&0xc0)!=0x80)return single(c);v=v<<6|(s[i]&63);}
	*p=s+more+1;return v;
}
static const char *plain(uint c){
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
	}
	return c==0xad||c==0xfeff||(c>=0x200b&&c<=0x200f)||(c>=0x2028&&c<=0x202e)||(c>=0xfe00&&c<=0xfe0f)?"":0;
}

static char *duplicate(const char *s){int n=len(s)+1;char *p=malloc(n);if(p)copy(p,s,n);return p;}
static struct line *current(void){return lines+linecount-1;}
static int room(void){int w=width-left-1;return w>8?w:8;}
static void openline(void){
	if(grow(&lines,&linecap,linecount+1,sizeof(*lines))<0)return;
	lines[linecount++]=(struct line){cellcount,0,left};
}
static void newline(void){
	struct line *l=current();
	int shift=attr&CENTER?(room()-l->n)/2:attr&RIGHT?room()-l->n:0,row=linecount-1;
	if(shift>0){
		l->left+=shift;
		for(int i=itemcount-1;i>=0&&items[i].line>=row;i--)if(items[i].line==row)items[i].col+=shift;
		for(int i=0;i<picturecount;i++)if(pictures[i].line==row)pictures[i].col+=shift;
	}
	for(int i=1;i<tall;i++)openline();
	tall=space=0;openline();
}
static void put1(uint cp,uchar a,int it){
	if(full||grow(&cells,&cellcap,cellcount+1,sizeof(*cells))<0)return;
	struct line *l=current();
	if(!l->n){
		if(blank&&linecount>1){for(int i=0;i<blank;i++)openline();l=current();}
		blank=0;l->left=left;l->start=cellcount;
	}
	cells[cellcount++]=(struct cell){cp,it+1,a};l->n++;
}
static void flushword(void){
	if(!wordlen)return;
	struct line *l=current();
	if(l->n&&l->n+space+wordlen>room()){newline();l=current();}
	if(space&&l->n){struct cell *p=cells+cellcount-1;int joinedlink=p->item==word[0].item;put1(' ',joinedlink?word[0].attr:0,joinedlink?word[0].item-1:-1);}
	space=0;
	for(int i=0;i<wordlen;i++){
		if(current()->n>=room())newline();
		put1(word[i].cp,word[i].attr,word[i].item-1);
	}
	wordlen=0;
}
static void letter(uint c){
	if(wordlen==256)flushword();
	word[wordlen++]=(struct cell){c,item+1,attr&(BOLD|UNDER)};
}
static void literal(const char *s){while(*s)letter((uchar)*s++);}
static void character(uint c){
	if(attr&HIDE)return;
	if(attr&PRE){
		if(c=='\r')return;
		if(c=='\n'){flushword();newline();return;}
		if(c=='\t'){do letter(' ');while((current()->n+wordlen)%8);return;}
		if(c==' '||c==0xa0){letter(' ');return;}
	}else if(c<128&&blankchar(c)){flushword();if(current()->n)space=1;return;}
	if(c==0xa0){letter(' ');return;}
	if(c<32||c==127)return;
	const char *s=plain(c);
	if(s)literal(s);
	else letter(c);
}
static void breakline(int margin){
	flushword();
	if(current()->n&&marker==cellcount)return;
	if(current()->n||tall)newline();
	if(margin>blank)blank=margin;
	space=0;
}

static struct attribute *attribute(const char *name){
	for(int i=0;i<attrcount;i++)if(same(attributes[i].name,attributes[i].nlen,name))return attributes+i;
	return 0;
}
static int utf8(char *d,uint c){
	int before=outn,n;char saved[4];
	if(outn+4>(int)sizeof(out)){flush();before=0;}
	copy(saved,out+before,4);
	emitcp(c);n=outn-before;copy(d,out+before,n);outn=before;copy(out+before,saved,4);
	return n;
}
static int value(const char *name,char *d,int cap){
	struct attribute *a=attribute(name);
	int n=0;d[0]=0;
	if(!a)return -1;
	for(const char *p=a->value,*end=p+a->vlen;p<end&&n<cap-5;)n+=utf8(d+n,next(&p,end,1));
	d[n]=0;return n;
}
static int number10(const char *name,int def){
	char t[16];int v=0;
	if(value(name,t,sizeof(t))<1)return def;
	for(char *p=t;*p>='0'&&*p<='9';p++)v=v*10+*p-'0';
	return v;
}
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
	return httpredirect(d,cap,base,clean);
}
static int link(const char *ref){return ref[0]=='#'?keep(ref,len(ref)):resolve(ref,joined,sizeof(joined))<0?-1:keep(joined,len(joined));}

static int additem(int kind){
	if(itemcount==65534||grow(&items,&itemcap,itemcount+1,sizeof(*items))<0)return -1;
	struct item *t=items+itemcount;
	*t=(struct item){.kind=kind,.form=formcount-1,.href=-1,.name=-1,.value=-1,.line=-1};
	return itemcount++;
}
static int restored(int i){
	if(!keeping||i>=keptcount||kept[i].kind!=items[i].kind)return 0;
	items[i].checked=kept[i].checked;copy(items[i].text,kept[i].text,sizeof(items[i].text));return 1;
}
static void anchor(int i,int w){
	flushword();
	if(current()->n&&current()->n+space+w>room())newline();
	if(space&&current()->n)put1(' ',0,-1);
	space=0;
	int start=current()->n;
	for(int k=0;k<w;k++)put1(' ',0,i);
	items[i].line=linecount-1;items[i].col=current()->left+start;items[i].width=w;
}
static void control(void){
	char type[16],text[256];
	value("type",type,sizeof(type));
	int kind=same(type,len(type),"checkbox")?K_CHECK:same(type,len(type),"radio")?K_RADIO:same(type,len(type),"hidden")?K_HIDDEN:
		same(type,len(type),"submit")||same(type,len(type),"image")||same(type,len(type),"button")||same(type,len(type),"reset")?K_SUBMIT:K_TEXT;
	int i=additem(kind);
	if(i<0)return;
	if(value("name",text,sizeof(text))>0)items[i].name=keep(text,len(text));
	int n=value("value",text,sizeof(text));
	if(kind==K_SUBMIT&&n<0)set(text,sizeof(text),"Submit");
	if(kind==K_CHECK||kind==K_RADIO){if(n<0)set(text,sizeof(text),"on");}
	items[i].value=keep(text,len(text));
	if(same(type,len(type),"button")||same(type,len(type),"reset"))items[i].form=-1;
	if(!restored(i)){set(items[i].text,sizeof(items[i].text),text);items[i].checked=!!attribute("checked");}
	if(kind==K_HIDDEN||(attr&HIDE))return;
	anchor(i,kind==K_TEXT?clampi(number10("size",FIELDW),4,room()-2)+2:kind==K_SUBMIT?clampi(len(text),1,room()-4)+4:3);
}
static void image(void){
	char alt[128];
	int picked=-1,w=0,h=0;
	if((attr&HIDE)||value("src",scratch,sizeof(scratch))<1||begins(scratch,len(scratch),"data:"))return;
	int named=value("alt",alt,sizeof(alt));
	if(resolve(scratch,joined,sizeof(joined))==0){
		for(int i=0;i<picturecount&&picked<0;i++)if(eq(pictures[i].url,joined))picked=i;
		if(picked<0&&picturecount<PICTURES&&number10("width",9)>4&&number10("height",9)>4){
			char *url=duplicate(joined);
			if(url){picked=picturecount++;pictures[picked]=(struct picture){.url=url,.line=-1,.item=-1};}
		}
	}
	if(picked>=0&&pictures[picked].ready&&pictures[picked].line<0){
		struct picture *p=pictures+picked;
		w=(p->w+cellw-1)/cellw;h=(p->h+cellh-1)/cellh;
		flushword();
		if(current()->n&&current()->n+w>room())newline();
		space=0;
		int at=current()->n;
		for(int k=0;k<w&&k<room();k++)put1(' ',0,item);
		p->line=linecount-1;p->col=current()->left+at;p->rows=h;p->item=item;
		if(h>tall)tall=h;
		return;
	}
	if(named<0)set(alt,sizeof(alt),"image");
	if(alt[0]){letter('[');for(const char *p=alt,*e=p+len(alt);p<e;)character(next(&p,e,0));letter(']');}
}

static const char blocks[]=" address article aside blockquote body center dd details dialog dir div dl dt fieldset figcaption figure footer form"
	" frameset h1 h2 h3 h4 h5 h6 header hr html legend li main menu nav noframes ol p pre section summary table tbody tfoot thead tr ul ";
static const char voids[]=" area base basefont br col embed frame hr img input link meta param source track wbr ";
static const char hidden[]=" head script style template title object audio video canvas svg map datalist noembed ";
static int listed(const char *list,const char *name,int n){
	for(const char *p=list;*p;p++)if(*p==' '){
		int i=0;while(i<n&&p[1+i]==lower((uchar)name[i]))i++;
		if(i==n&&p[1+n]==' ')return 1;
	}
	return 0;
}
static uint tagof(const char *s){return hash(s,len(s));}
static void pop(int to){
	int block=0;
	for(int i=to;i<depth;i++)block|=stack[i].block;
	if(block)breakline(0);
	depth=to;attr=stack[to].attr;left=stack[to].left;item=stack[to].item;ordinal=stack[to].ordinal;
}
static int within(const char *name,const char *stop,const char *stop2){
	uint want=tagof(name),a=tagof(stop),b=tagof(stop2);
	for(int i=depth-1;i>=0;i--){
		if(stack[i].tag==want)return i;
		if(stack[i].tag==a||stack[i].tag==b)return -1;
	}
	return -1;
}
static void closeopen(const char *name,const char *stop,const char *stop2){int i=within(name,stop,stop2);if(i>=0)pop(i);}

static void declare(struct rule *r,const char *s,int n){
	const char *end=s+n;
	while(s<end){
		const char *p=s,*v,*e;
		while(s<end&&*s!=';')s++;
		e=s;if(s<end)s++;
		while(p<e&&blankchar(*p))p++;
		for(v=p;v<e&&*v!=':';v++);
		if(v==e)continue;
		int k=v-p;while(k&&blankchar(p[k-1]))k--;
		for(v++;v<e&&blankchar(*v);v++);
		int m=e-v,on=0,off=0;
		while(m&&blankchar(v[m-1]))m--;
		if(same(p,k,"display")){
			if(begins(v,m,"none"))on=HIDE;
			else{off=HIDE;r->block=begins(v,m,"inline")?-1:begins(v,m,"block")||begins(v,m,"flex")||begins(v,m,"grid")||begins(v,m,"list-item")?1:0;}
		}else if(same(p,k,"visibility"))on=begins(v,m,"hidden")?HIDE:0;
		else if(same(p,k,"font-weight")){
			int heavy=begins(v,m,"bold")||(m>=3&&*v>='6'&&*v<='9');
			on=heavy?BOLD:0;off=heavy?0:BOLD;
		}else if(same(p,k,"text-decoration")){on=begins(v,m,"underline")?UNDER:0;off=begins(v,m,"none")?UNDER:0;}
		else if(same(p,k,"text-align")){
			off=CENTER|RIGHT;on=begins(v,m,"center")?CENTER:begins(v,m,"right")||begins(v,m,"end")?RIGHT:0;off&=~on;
		}else if(same(p,k,"white-space")){on=begins(v,m,"pre")?PRE:0;off=on?0:PRE;}
		r->set=(r->set&~off)|on;r->clear=(r->clear&~on)|off;
	}
}
static int selector(struct rule *r,const char *s,int n){
	*r=(struct rule){0};
	while(n&&blankchar(*s))s++,n--;
	while(n&&blankchar(s[n-1]))n--;
	if(!n)return -1;
	for(int i=0;i<n;){
		int kind=s[i]=='.'||s[i]=='#'?s[i++]:0,k=i;
		if(!kind&&s[i]=='*'){i++;continue;}
		while(i<n&&((lower(s[i])>='a'&&lower(s[i])<='z')||(s[i]>='0'&&s[i]<='9')||s[i]=='-'||s[i]=='_'))i++;
		if(i==k)return -1;
		uint *to=kind=='.'?&r->class:kind=='#'?&r->id:&r->tag;
		if(*to)return -1;
		*to=hash(s+k,i-k);
	}
	r->level=r->id?2:r->class?1:0;
	return 0;
}
static void stylesheet(const char *s,int n){
	const char *end=s+n;
	while(s<end){
		while(s<end&&(blankchar(*s)||*s=='}'))s++;
		if(end-s>1&&s[0]=='/'&&s[1]=='*'){int k=find(s+2,end-s-2,"*/");s=k<0?end:s+k+4;continue;}
		if(end-s>3&&s[0]=='<'&&s[1]=='!'){s+=4;continue;}
		const char *head=s;
		while(s<end&&*s!='{'&&*s!=';')s++;
		if(s==end)return;
		if(*head=='@'){
			int nest=0;
			do{nest+=*s=='{';nest-=*s=='}';s++;}while(s<end&&nest>0);
			continue;
		}
		if(*s==';'){s++;continue;}
		int heads=s-head;const char *body=++s;
		while(s<end&&*s!='}')s++;
		struct rule style={0},r;
		declare(&style,body,s-body);
		if(!style.set&&!style.clear&&!style.block)continue;
		for(int i=0,k=0;i<=heads;i++)if(i==heads||head[i]==','){
			if(selector(&r,head+k,i-k)==0&&grow(&rules,&rulecap,rulecount+1,sizeof(*rules))==0){
				r.set=style.set;r.clear=style.clear;r.block=style.block;rules[rulecount++]=r;
			}
			k=i+1;
		}
	}
}
static void applyrules(uint tag,uchar *a,int *block){
	uint classes[8],id=0;int n=0,hits[64],hit=0;
	struct attribute *c=attribute("class"),*d=attribute("id"),*style=attribute("style");
	if(d)id=hash(d->value,d->vlen);
	if(c)for(int i=0;i<c->vlen&&n<8;){
		while(i<c->vlen&&blankchar(c->value[i]))i++;
		int k=i;while(i<c->vlen&&!blankchar(c->value[i]))i++;
		if(i>k)classes[n++]=hash(c->value+k,i-k);
	}
	for(int i=0;i<rulecount&&hit<64;i++){
		struct rule *r=rules+i;
		if((r->tag&&r->tag!=tag)||(r->id&&r->id!=id))continue;
		if(r->class){int k=0;while(k<n&&classes[k]!=r->class)k++;if(k==n)continue;}
		hits[hit++]=i;
	}
	for(int level=0;level<3;level++)for(int i=0;i<hit;i++){
		struct rule *r=rules+hits[i];
		if(r->level!=level)continue;
		*a=(*a&~r->clear)|r->set;if(r->block)*block=r->block>0;
	}
	if(style){
		struct rule r={0};
		declare(&r,style->value,style->vlen);
		*a=(*a&~r.clear)|r.set;if(r.block)*block=r.block>0;
	}
}

static void meta(void){
	char kind[32];
	if(value("charset",kind,sizeof(kind))>0)latin=begins(kind,len(kind),"iso-8859")||begins(kind,len(kind),"windows-125");
	if(value("http-equiv",kind,sizeof(kind))<1||value("content",scratch,sizeof(scratch))<1)return;
	int n=len(scratch),at=find(scratch,n,"charset=");
	if(same(kind,len(kind),"content-type")&&at>=0)latin=begins(scratch+at+8,n-at-8,"iso-8859")||begins(scratch+at+8,n-at-8,"windows-125");
	at=find(scratch,n,"url=");
	if(same(kind,len(kind),"refresh")&&at>=0&&scratch[0]=='0'){
		char *u=scratch+at+4;
		if(*u=='\''||*u=='"'){u++;int e=len(u);if(e&&(u[e-1]=='\''||u[e-1]=='"'))u[e-1]=0;}
		if(resolve(u,refreshurl,sizeof(refreshurl))==0)refresh=1;
	}
}
static void sheetlink(void){
	char rel[32],media[32];
	if(value("rel",rel,sizeof(rel))<1||!begins(rel,len(rel),"stylesheet"))return;
	if(value("media",media,sizeof(media))>0&&find(media,len(media),"screen")<0&&find(media,len(media),"all")<0)return;
	if(value("href",scratch,sizeof(scratch))<1||resolve(scratch,joined,sizeof(joined))<0)return;
	int i=0;while(i<sheetcount&&!eq(sheets[i].url,joined))i++;
	if(i<sheetcount){if(sheets[i].body)stylesheet(sheets[i].body,sheets[i].n);return;}
	char *url=i<SHEETS?duplicate(joined):0;
	if(url)sheets[sheetcount++]=(struct sheet){url,0,0};
}
static void bookmark(void){
	struct attribute *a=attribute("id");
	if(!a)a=attribute("name");
	if(!a||visit<0)return;
	const char *f=visits[visit].url;
	while(*f&&*f!='#')f++;
	if(*f&&len(f+1)==a->vlen&&hash(f+1,a->vlen)==hash(a->value,a->vlen)&&restore==-1){
		flushword();restore=linecount-1+(current()->n?0:blank);
	}
}
static void begin(const char *name,int n){
	char text[256];
	uint tag=hash(name,n);
	int block=listed(blocks,name,n),empty=listed(voids,name,n);
	bookmark();
	if(same(name,n,"base")){if(value("href",text,sizeof(text))>0&&resolve(text,joined,sizeof(joined))==0)set(base,sizeof(base),joined);return;}
	if(same(name,n,"meta")){meta();return;}
	if(same(name,n,"link")){sheetlink();return;}
	if(block)closeopen("head","html","html");
	if(same(name,n,"li"))closeopen("li","ul","ol");
	else if(same(name,n,"dt")||same(name,n,"dd")){closeopen("dt","dl","table");closeopen("dd","dl","table");}
	else if(same(name,n,"tr"))closeopen("tr","table","table");
	else if(same(name,n,"td")||same(name,n,"th")){closeopen("td","tr","table");closeopen("th","tr","table");}
	else if(block)closeopen("p","td","table");
	uchar a=attr;
	if(listed(hidden,name,n)||attribute("hidden"))a|=HIDE;
	int heading=n==2&&lower(name[0])=='h'&&name[1]>='1'&&name[1]<='6';
	if(heading||same(name,n,"b")||same(name,n,"strong")||same(name,n,"th"))a|=BOLD;
	if(same(name,n,"pre")||same(name,n,"textarea")||same(name,n,"listing"))a|=PRE;
	if(same(name,n,"center"))a|=CENTER;
	if(same(name,n,"table"))a&=~(CENTER|RIGHT);
	if(same(name,n,"u")||same(name,n,"ins"))a|=UNDER;
	int href=-1;
	if(same(name,n,"a")&&value("href",scratch,sizeof(scratch))>0){a|=UNDER;href=link(scratch);}
	if(block&&value("align",text,sizeof(text))>0&&!same(name,n,"table"))a=(a&~(CENTER|RIGHT))|(begins(text,len(text),"center")?CENTER:begins(text,len(text),"right")?RIGHT:0);
	applyrules(tag,&a,&block);
	if(empty){
		if(a&HIDE)return;
		if(same(name,n,"br")){flushword();newline();}
		else if(same(name,n,"hr")){breakline(0);for(int i=0;i<room();i++)put1('-',0,-1);breakline(0);}
		else if(same(name,n,"img"))image();
		else if(same(name,n,"input"))control();
		else if(same(name,n,"frame")&&value("src",scratch,sizeof(scratch))>0){
			int i=additem(K_LINK);
			if(i<0)return;
			items[i].href=link(scratch);breakline(0);item=i;attr|=UNDER;
			literal("[frame: ");literal(value("name",text,sizeof(text))>0?text:scratch);letter(']');
			breakline(0);item=-1;attr&=~UNDER;
		}
		return;
	}
	if(depth==DEPTH-1)return;
	if(block){
		int margin=heading||same(name,n,"p")||same(name,n,"pre")||same(name,n,"blockquote")||same(name,n,"table")||
			same(name,n,"dl")||((same(name,n,"ul")||same(name,n,"ol"))&&within("ul","body","table")<0&&within("ol","body","table")<0);
		breakline(margin);
	}
	stack[depth]=(struct element){tag,attr,block,left,item,ordinal};depth++;
	attr=a;
	if(href>=0){int i=additem(K_LINK);if(i>=0){items[i].href=href;item=i;}}
	if(same(name,n,"form")&&grow(&forms,&formcap,formcount+1,sizeof(*forms))==0){
		value("action",scratch,sizeof(scratch));
		value("method",text,sizeof(text));
		int action=resolve(scratch,joined,sizeof(joined))<0?-1:keep(joined,len(joined));
		forms[formcount++]=(struct form){action,same(text,len(text),"post")};
	}
	if(same(name,n,"ul")||same(name,n,"ol")||same(name,n,"menu")||same(name,n,"dir")){left+=4;ordinal=same(name,n,"ol")?number10("start",1):0;}
	if(same(name,n,"blockquote")||same(name,n,"dd"))left+=4;
	if(left>width/2)left=width/2;
	if(same(name,n,"li")&&!(attr&HIDE)){
		int in=left,mark=stack[depth-1].ordinal;
		left=left>=4?left-4:0;
		if(mark){
			char t[12];int k=0,v=mark;
			do t[k++]='0'+v%10;while(v/=10);
			for(int i=k;i<2;i++)put1(' ',0,-1);
			while(k--)put1(t[k],0,-1);
			put1('.',0,-1);put1(' ',0,-1);
			stack[depth-1].ordinal++;
		}else{put1(' ',0,-1);put1(' ',0,-1);put1('*',0,-1);put1(' ',0,-1);}
		left=in;marker=cellcount;
	}
	if(same(name,n,"td")||same(name,n,"th")){flushword();if(current()->n){put1(' ',0,-1);space=1;}}
	if(same(name,n,"button")){
		int i=additem(K_SUBMIT);
		if(i>=0){
			items[i].name=value("name",text,sizeof(text))>0?keep(text,len(text)):-1;
			value("value",text,sizeof(text));items[i].value=keep(text,len(text));item=i;
			value("type",text,sizeof(text));
			if(same(text,len(text),"button")||same(text,len(text),"reset"))items[i].form=-1;
			letter('[');
		}
	}
	if(same(name,n,"iframe")&&value("src",scratch,sizeof(scratch))>0&&!(attr&HIDE)){
		int i=additem(K_LINK);
		if(i>=0){items[i].href=link(scratch);item=i;literal("[frame]");}
	}
}
static void finish(const char *name,int n){
	uint tag=hash(name,n),table=tagof("table");
	int i=depth-1;
	while(i>0&&stack[i].tag!=tag&&stack[i].tag!=table)i--;
	if(i<=0||stack[i].tag!=tag){if(same(name,n,"p"))breakline(1);return;}
	if(same(name,n,"button")&&item>=0)letter(']');
	pop(i);
	if((same(name,n,"p")||(n==2&&lower(name[0])=='h'))&&!blank)blank=1;
	if(same(name,n,"ul")||same(name,n,"ol")||same(name,n,"pre")||same(name,n,"table")||same(name,n,"blockquote")||same(name,n,"dl"))if(left==0&&!blank)blank=1;
}
static const char *tagattributes(const char *p,const char *end){
	attrcount=0;
	while(p<end&&*p!='>'){
		while(p<end&&(blankchar(*p)||*p=='/'))p++;
		const char *n=p;
		while(p<end&&!blankchar(*p)&&*p!='='&&*p!='>'&&*p!='/')p++;
		struct attribute a={n,"",p-n,0};
		while(p<end&&blankchar(*p))p++;
		if(p<end&&*p=='='){
			for(p++;p<end&&blankchar(*p);p++);
			char q=p<end&&(*p=='"'||*p=='\'')?*p++:0;
			a.value=p;
			while(p<end&&(q?*p!=q:!blankchar(*p)&&*p!='>'))p++;
			a.vlen=p-a.value;
			if(q&&p<end)p++;
		}
		if(a.nlen&&attrcount<24)attributes[attrcount++]=a;
		else if(!a.nlen&&p<end&&*p!='>')p++;
	}
	return p<end?p+1:p;
}
static void select(const char *p,const char *end){
	char text[128];
	int i=additem(K_SELECT),widest=1,chosen=0;
	if(i<0)return;
	if(value("name",text,sizeof(text))>0)items[i].name=keep(text,len(text));
	items[i].options=optioncount;
	while(p<end){
		int at=find(p,end-p,"<option");
		if(at<0)break;
		p=tagattributes(p+at+7,end);
		int n=0,has=value("value",scratch,sizeof(scratch));
		if(attribute("selected"))chosen=items[i].count;
		while(p<end&&blankchar(*p))p++;
		while(p<end&&*p!='<'&&n<(int)sizeof(text)-5){uint c=next(&p,end,1);n+=utf8(text+n,c<128&&blankchar(c)?' ':c);}
		while(n&&text[n-1]==' ')n--;
		text[n]=0;if(n>widest)widest=n;
		if(grow(&options,&optioncap,optioncount+1,sizeof(*options))<0)break;
		int label=keep(text,n);
		options[optioncount++]=(struct option){label,has<0?label:keep(scratch,has)};items[i].count++;
	}
	if(!restored(i))items[i].checked=chosen;
	if(!(attr&HIDE)&&items[i].count)anchor(i,clampi(widest,1,room()-4)+4);
}
static void textarea(const char *p,const char *end){
	char text[256];int n=0,i=additem(K_TEXT);
	if(i<0)return;
	if(value("name",text,sizeof(text))>0)items[i].name=keep(text,len(text));
	while(p<end&&n<(int)sizeof(text)-5)n+=utf8(text+n,next(&p,end,1));
	text[n]=0;
	if(!restored(i))set(items[i].text,sizeof(items[i].text),text);
	if(!(attr&HIDE))anchor(i,clampi(number10("cols",FIELDW),4,room()-2)+2);
}
static void markup(const char *p,const char *end){
	while(p<end&&!full){
		if(*p!='<'){character(next(&p,end,1));continue;}
		if(end-p>=4&&p[1]=='!'&&p[2]=='-'&&p[3]=='-'){int k=find(p+4,end-p-4,"-->");p=k<0?end:p+k+7;continue;}
		int closing=p+1<end&&p[1]=='/',n=0;
		const char *name=p+1+closing;
		while(name+n<end&&((lower(name[n])>='a'&&lower(name[n])<='z')||(n&&((name[n]>='0'&&name[n]<='9')||name[n]=='-'))))n++;
		if(!n){
			if(p+1<end&&(p[1]=='!'||p[1]=='?'||p[1]=='/')){while(p<end&&*p!='>')p++;if(p<end)p++;}
			else{character('<');p++;}
			continue;
		}
		p=tagattributes(name+n,end);
		if(closing){finish(name,n);continue;}
		static const char *const raw[]={"script","style","title","select","textarea",0};
		int k=0;while(raw[k]&&!same(name,n,raw[k]))k++;
		if(!raw[k]){begin(name,n);continue;}
		char stop[16]="</";append(stop,sizeof(stop),raw[k]);
		int m=find(p,end-p,stop);
		const char *last=m<0?end:p+m;
		if(k==1)stylesheet(p,last-p);
		else if(k==2&&!title[0]){int t=0;while(p<last&&t<(int)sizeof(title)-5){uint c=next(&p,last,1);const char *s=plain(c);if(s){for(;*s&&t<(int)sizeof(title)-5;s++)title[t++]=*s;}else t+=utf8(title+t,c<32?' ':c);}title[t]=0;}
		else if(k==3)select(p,last);
		else if(k==4)textarea(p,last);
		p=last;
	}
	flushword();
}

static void layout(int preserve){
	struct item *swap=kept;int cap=keptcap;
	if(!page)return;
	kept=items;keptcap=itemcap;keptcount=itemcount;items=swap;itemcap=cap;keeping=preserve;
	cellcount=linecount=itemcount=formcount=optioncount=poolcount=rulecount=0;
	depth=attr=marker=blank=space=wordlen=tall=left=ordinal=full=refresh=0;item=-1;title[0]=0;
	for(int i=0;i<picturecount;i++)pictures[i].line=-1;
	set(base,sizeof(base),page->url);
	int typed=len(page->type),html=begins(page->type,typed,"text/html")||begins(page->type,typed,"application/xhtml");
	latin=find(page->type,typed,"charset=iso-8859")>=0||find(page->type,typed,"charset=windows-125")>=0;
	openline();
	if(!linecount)return;
	stack[0]=(struct element){0,0,1,0,-1,0};depth=1;
	if(html)markup(page->body,page->body+page->n);
	else{
		attr=PRE;
		for(const char *p=page->body,*e=p+page->n;p<e&&!full;)character(next(&p,e,0));
		flushword();
	}
	if(linecount>1&&!current()->n)linecount--;
	if(focus>=itemcount){focus=-1;editing=0;}
	if(full)set(status,sizeof(status),"page truncated: out of memory");
}

static int view(void){return height>3?height-2:1;}
static void scroll(int to){top=clampi(to,0,linecount>view()?linecount-view():0);}
static void temporary(char *d,int cap,const char *suffix){
	char pid[12];int n=0,v=S(GETPID,0,0,0);char t[12];
	do t[n++]='0'+v%10;while(v/=10);
	for(int i=0;i<n;i++)pid[i]=t[n-1-i];
	pid[n]=0;d[0]=0;append(d,cap,"/tmp/web");append(d,cap,pid);append(d,cap,suffix);
}
static void picturefile(char *d,int cap,int i){char suffix[4]={'.','a'+i,0};temporary(d,cap,suffix);}
static struct entry *cached(const char *url){
	for(int i=0;i<CACHE;i++)if(cache[i].url&&eq(cache[i].url,url)){cache[i].age=++clock;return cache+i;}
	return 0;
}
static void drop(struct entry *e){free(e->url);free(e->body);*e=(struct entry){0};}
static struct entry *store(const char *url,char *body,int n,const char *type,int code){
	struct entry *slot=cached(url);
	if(slot&&slot!=page)drop(slot);
	for(;;){
		struct entry *old=0;int bytes=n;
		slot=0;
		for(int i=0;i<CACHE;i++){
			if(!cache[i].url){slot=cache+i;continue;}
			bytes+=cache[i].n;
			if(cache+i!=page&&(!old||cache[i].age<old->age))old=cache+i;
		}
		if((slot&&bytes<=CACHEBYTES)||!old)break;
		drop(old);
	}
	char *name=slot?duplicate(url):0;
	if(!name){free(body);return 0;}
	*slot=(struct entry){.url=name,.body=body,.n=n,.status=code,.age=++clock};
	set(slot->type,sizeof(slot->type),type);
	return slot;
}
static void leave(void){
	char path[48];
	for(int i=0;i<sheetcount;i++){free(sheets[i].url);free(sheets[i].body);}
	for(int i=0;i<picturecount;i++){if(pictures[i].ready){picturefile(path,sizeof(path),i);S(UNLINK,path,0,0);}free(pictures[i].url);}
	sheetcount=picturecount=nextsheet=nextpicture=0;focus=-1;editing=0;
}
static void escape(char *d,int cap,const char *s){
	for(;*s;s++)if(append(d,cap,*s=='<'?"&lt;":*s=='&'?"&amp;":*s=='"'?"&quot;":(char[]){*s,0})<0)return;
}
static void message(const char *heading,const char *detail){
	int cap=8192;char *body=malloc(cap),url[URLMAX];
	if(!body)return;
	set(body,cap,"<title>");append(body,cap,heading);append(body,cap,"</title><h1>");append(body,cap,heading);append(body,cap,"</h1><p>");
	escape(body,cap,detail);append(body,cap,"<p>");escape(body,cap,job.url);
	set(url,sizeof(url)-8,job.url);append(url,sizeof(url),"#error");
	leave();
	struct entry *e=store(url,body,len(body),"text/html",0);
	if(e){page=e;top=0;layout(0);}
}

static int spawn(void){
	int p[2];char errors[48];
	temporary(errors,sizeof(errors),".err");
	if(S(PIPE,p,0,0)<0)return -1;
	int pid=fork();
	if(!pid){
		int e=open(errors,WR|CREATE|TRUNC);
		if(e<0||dup(p[1],1)<0||dup(e,2)<0)exit(126);
		for(int i=3;i<32;i++)close(i);
		char *args[]={"/bin/httpget","-i","-n",job.url,0};
		exec(args[0],args,env);exit(127);
	}
	close(p[1]);
	if(pid<0){close(p[0]);return -1;}
	job.active=1;job.pid=pid;job.fd=p[0];job.n=0;return 0;
}
static void cancel(void){
	int rc;
	if(!job.active)return;
	close(job.fd);S(KILL,job.pid,15,0);wait(job.pid,&rc);job.active=0;
}
static int convert(struct entry *e,int index){
	char source[48],middle[48],target[48],text[16];int rc=1,f,ok=-1,used=0;
	temporary(source,sizeof(source),".src");temporary(middle,sizeof(middle),".ppm");picturefile(target,sizeof(target),index);
	f=open(source,WR|CREATE|TRUNC);
	if(f<0)return -1;
	int written=send(f,e->body,e->n);
	close(f);
	int pid=written<0?-1:fork();
	if(!pid){
		int null=open("/dev/null",WR);
		dup(null,1);dup(null,2);
		char *args[]={"/bin/img2ppm",source,middle,0};
		exec(args[0],args,env);exit(127);
	}
	if(pid>0)wait(pid,&rc);
	S(UNLINK,source,0,0);
	f=rc?-1:open(middle,RD);
	if(f<0)return -1;
	int size[3]={0,0,0};
	for(int i=-1;i<3;i++){
		used=0;
		while(used<(int)sizeof(text)-1&&read(f,text+used,1)==1&&!blankchar(text[used]))used++;
		text[used]=0;
		if(i>=0)size[i]=integer(text);
	}
	int w=size[0],h=size[1],o=open(target,WR|CREATE|TRUNC);
	uchar *row=w>0&&w<=2048?malloc(w*3):0;
	if(o>=0&&row&&h>0&&size[2]==255){
		static const uchar bayer[4][4]={{0,8,2,10},{12,4,14,6},{3,11,1,9},{15,7,13,5}};
		struct {uint magic;ushort w,h;} head={0x31474d49,w,h};
		ok=send(o,&head,sizeof(head));
		for(int y=0;y<h&&!ok;y++){
			for(used=0;used<w*3;){int k=read(f,row+used,w*3-used);if(k<=0){ok=-1;break;}used+=k;}
			for(int x=0;x<w;x++){
				int v[3];
				for(int k=0;k<3;k++)v[k]=(row[x*3+k]*5*16+255*bayer[y&3][x&3]+127)/(255*16);
				row[x]=v[0]*36+v[1]*6+v[2];
			}
			if(!ok)ok=send(o,row,w);
		}
	}
	free(row);close(f);if(o>=0)close(o);
	S(UNLINK,middle,0,0);
	if(ok){S(UNLINK,target,0,0);return -1;}
	pictures[index].w=w;pictures[index].h=h;pictures[index].ready=1;return 0;
}
static int readable(const char *type){
	static const char *const kinds[]={"text/","application/xhtml","application/json","application/xml","application/javascript",0};
	for(int i=0;kinds[i];i++)if(begins(type,len(type),kinds[i]))return 1;
	return !type[0];
}
static void navigate(const char *url,int push);
static void show_page(struct entry *e){
	char url[URLMAX];
	if(!readable(e->type)){
		int cap=len(e->url)+len(e->type)+256,picture=begins(e->type,len(e->type),"image/");char *body=malloc(cap);
		if(!body)return;
		set(body,cap,picture?"<title>image</title><img alt=\"unsupported image\" src=\"":"<title>file</title><p>Press s to save this file.<p>");
		if(picture){escape(body,cap,e->url);append(body,cap,"\">");}
		else append(body,cap,e->type);
		set(url,sizeof(url)-8,e->url);append(url,sizeof(url),"#view");
		e=store(url,body,len(body),"text/html",200);
		if(!e)return;
	}
	leave();page=e;
	const char *f=visits[visit].url;
	while(*f&&*f!='#')f++;
	restore=*f&&!visits[visit].top?-1:visits[visit].top;
	layout(0);scroll(restore<0?0:restore);
	if(refresh&&refreshes++<5){set(scratch,sizeof(scratch),refreshurl);navigate(scratch,1);}
}
static void deliver(struct entry *e){
	if(job.kind==PAGE_LOAD){if(e)show_page(e);return;}
	if(job.kind==SHEET_LOAD){
		struct sheet *t=sheets+job.index;
		if(e&&e->status==200&&(t->body=malloc(e->n+1))){copy(t->body,e->body,e->n);t->n=e->n;}
		if(nextsheet==sheetcount)layout(1);
	}else if(e&&e->status==200&&convert(e,job.index)==0)layout(1);
	scroll(top);
}
static void failed(const char *why){
	if(job.kind==PAGE_LOAD)message("Cannot open page",why);
	else deliver(0);
}
static void local(void){
	const char *path=job.url+16,*dot=0;struct stat st;int f,n=0,k;char *body;
	if(stat(path,&st)<0||st.type!=REG||st.size>BODYMAX||(f=open(path,RD))<0){failed("no such file");return;}
	body=malloc(st.size+1);
	while(body&&n<st.size&&(k=read(f,body+n,st.size-n))>0)n+=k;
	close(f);
	if(!body){failed("out of memory");return;}
	for(const char *p=path;*p;p++)if(*p=='.')dot=p;
	int html=dot&&(eq(dot,".html")||eq(dot,".htm")),image=dot&&(eq(dot,".png")||eq(dot,".jpg")||eq(dot,".jpeg")||eq(dot,".gif")||eq(dot,".ppm"));
	deliver(store(job.url,body,n,html?"text/html":image?"image/local":"text/plain",200));
}
static void load(int kind,int index,const char *url,int again){
	cancel();
	job.kind=kind;job.index=index;job.redirects=0;set(job.url,sizeof(job.url),url);
	for(char *p=job.url;*p;p++)if(*p=='#')*p=0;
	struct entry *e=again?0:cached(job.url);
	if(e){deliver(e);return;}
	if(begins(job.url,len(job.url),"file://localhost/")){local();return;}
	if(spawn()<0)failed("cannot start httpget");
}
static int headerfield(const char *name,char *d,int cap,int head){
	d[0]=0;
	for(int i=0;i<head;i++)if(job.buf[i]=='\n'&&begins(job.buf+i+1,head-i-1,name)){
		int k=i+1+len(name),n=0;
		while(k<head&&job.buf[k]==' ')k++;
		while(k<head&&job.buf[k]!='\r'&&n<cap-1)d[n++]=job.buf[k++];
		d[n]=0;return n;
	}
	return -1;
}
static void received(void){
	char type[64],errors[48],why[256];int rc=1,head,code;
	close(job.fd);wait(job.pid,&rc);job.active=0;
	head=find(job.buf,job.n,"\r\n\r\n");
	if(rc||head<12){
		temporary(errors,sizeof(errors),".err");
		int f=open(errors,RD),n=f<0?0:read(f,why,sizeof(why)-1);
		if(f>=0)close(f);
		why[n>0?n:0]=0;failed(why[0]?why:"no response");return;
	}
	code=(job.buf[9]-'0')*100+(job.buf[10]-'0')*10+job.buf[11]-'0';
	if((code==301||code==302||code==303||code==307||code==308)&&headerfield("location:",scratch,sizeof(scratch),head)>0){
		if(++job.redirects>5){failed("too many redirects");return;}
		set(base,sizeof(base),job.url);
		if(resolve(scratch,joined,sizeof(joined))<0){failed("invalid redirect");return;}
		if(begins(job.url,8,"https://")&&!begins(joined,8,"https://")){failed("refused a redirect from HTTPS to HTTP");return;}
		set(job.url,sizeof(job.url),joined);
		if(job.kind==PAGE_LOAD){free(visits[visit].url);visits[visit].url=duplicate(joined);}
		if(spawn()<0)failed("cannot start httpget");
		return;
	}
	headerfield("content-type:",type,sizeof(type),head);
	int n=job.n-head-4;char *body=malloc(n+1);
	if(!body){failed("out of memory");return;}
	copy(body,job.buf+head+4,n);
	deliver(store(job.url,body,n,type,code));
}
static void receive(void){
	if(grow(&job.buf,&job.cap,job.n+8192,1)<0||job.n>BODYMAX){full=0;cancel();failed("the response is too large");return;}
	int n=read(job.fd,job.buf+job.n,8192);
	if(n>0)job.n+=n;
	else received();
}
static void background(void){
	if(job.active||!page)return;
	if(nextsheet<sheetcount){int i=nextsheet++;load(SHEET_LOAD,i,sheets[i].url,0);}
	else if(graphic&&nextpicture<picturecount){int i=nextpicture++;load(PICTURE_LOAD,i,pictures[i].url,0);}
}
static void navigate(const char *url,int push){
	char *copyurl=duplicate(url);
	if(!copyurl)return;
	status[0]=0;
	if(visit>=0)visits[visit].top=top;
	if(push){
		while(visitcount>visit+1)free(visits[--visitcount].url);
		if(visitcount==HISTORY){free(visits[0].url);copy(visits,visits+1,(HISTORY-1)*sizeof(*visits));visitcount--;}
		visit=visitcount++;visits[visit]=(struct visit){copyurl,0};
	}else{free(visits[visit].url);visits[visit].url=copyurl;}
	set(address,sizeof(address),visits[visit].url);
	load(PAGE_LOAD,0,visits[visit].url,0);
}
static void travel(int by){
	int to=visit+by;
	if(to<0||to>=visitcount)return;
	visits[visit].top=top;visit=to;status[0]=0;
	load(PAGE_LOAD,0,visits[visit].url,0);
}
static void encode(char *d,int cap,const char *s){
	static const char digits[]="0123456789ABCDEF";
	for(;*s;s++){
		uchar c=*s;int l=lower(c);
		char t[4]={c,0,0,0};
		if(c==' ')t[0]='+';
		else if(!((l>='a'&&l<='z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c=='.'||c=='~')){t[0]='%';t[1]=digits[c>>4];t[2]=digits[c&15];}
		if(append(d,cap,t)<0)return;
	}
}
static void open_address(char *s){
	static char url[URLMAX];
	int dot=0,gap=0;
	while(*s==' ')s++;
	for(int n=len(s);n&&s[n-1]==' ';)s[--n]=0;
	if(!*s)return;
	for(char *p=s;*p;p++){dot|=*p=='.';gap|=*p==' ';}
	refreshes=0;url[0]=0;
	if(*s=='/')append(url,sizeof(url),"file://localhost");
	else if(find(s,len(s),"://")>0);
	else if(gap||!dot){append(url,sizeof(url),SEARCH);encode(url,sizeof(url),s);navigate(url,1);return;}
	else append(url,sizeof(url),"https://");
	append(url,sizeof(url),s);navigate(url,1);
}
static void submit(int by){
	static char url[URLMAX];
	int f=items[by].form,first=1;
	if(f<0||f>=formcount||forms[f].action<0)return;
	if(forms[f].post){set(status,sizeof(status),"this form needs POST, which is not supported");return;}
	set(url,sizeof(url),pool+forms[f].action);
	for(char *p=url;*p;p++)if(*p=='?'||*p=='#')*p=0;
	for(int i=0;i<itemcount;i++){
		struct item *t=items+i;
		if(t->form!=f||t->name<0||t->kind==K_LINK||(t->kind==K_SUBMIT&&i!=by)||((t->kind==K_CHECK||t->kind==K_RADIO)&&!t->checked)||(t->kind==K_SELECT&&!t->count))continue;
		append(url,sizeof(url),first?"?":"&");first=0;
		encode(url,sizeof(url),pool+t->name);append(url,sizeof(url),"=");
		encode(url,sizeof(url),t->kind==K_TEXT||t->kind==K_HIDDEN?t->text:t->kind==K_SELECT?pool+options[t->options+t->checked].value:pool+t->value);
	}
	refreshes=0;navigate(url,1);
}
static void activate(int i){
	struct item *t=items+i;
	focus=i;editing=0;status[0]=0;
	switch(t->kind){
	case K_LINK:
		if(t->href<0){set(status,sizeof(status),"unsupported link");return;}
		refreshes=0;
		if(pool[t->href]=='#'){
			set(scratch,sizeof(scratch),visits[visit].url);
			for(char *p=scratch;*p;p++)if(*p=='#')*p=0;
			append(scratch,sizeof(scratch),pool+t->href);navigate(scratch,1);return;
		}
		set(scratch,sizeof(scratch),pool+t->href);navigate(scratch,1);return;
	case K_TEXT:editing=1;return;
	case K_CHECK:t->checked^=1;return;
	case K_RADIO:
		for(int k=0;k<itemcount;k++)if(items[k].kind==K_RADIO&&items[k].form==t->form&&items[k].name>=0&&t->name>=0&&eq(pool+items[k].name,pool+t->name))items[k].checked=0;
		t->checked=1;return;
	case K_SELECT:t->checked=(t->checked+1)%t->count;return;
	case K_SUBMIT:submit(i);
	}
}
static void save(void){
	char name[64]="page.html";int n=0;
	if(visit<0)return;
	set(scratch,sizeof(scratch),visits[visit].url);
	for(char *p=scratch;*p;p++)if(*p=='#'||*p=='?')*p=0;
	struct entry *e=cached(scratch);
	for(char *p=scratch+8;*p;p++){if(*p=='/')n=0;else if(n<63&&*p>32)name[n++]=*p;}
	if(n)name[n]=0;
	int f=e?open(name,WR|CREATE|EXCL):-1,bad=f<0||send(f,e->body,e->n);
	if(f>=0)close(f);
	set(status,sizeof(status),bad?"cannot save ":"saved ");append(status,sizeof(status),name);
}

#define INVERT 64
static struct cell screen[1024];
static void place(int col,const char *s,int n,uchar a){for(;n-->0&&*s;s++,col++)if(col>=0&&col<width&&col<1024)screen[col]=(struct cell){(uchar)*s,screen[col].item,a};}
static void paintrow(int row,int cols){
	uchar now=0;
	moveto(row,0);
	while(cols&&screen[cols-1].cp==' '&&!screen[cols-1].attr)cols--;
	for(int i=0;i<cols;i++){
		uchar a=screen[i].attr,on=a&~now,off=now&~a;
		if(off&BOLD)emits("\033[22m");
		if(off&UNDER)emits("\033[24m");
		if(off&INVERT)emits("\033[27m");
		if(on&BOLD)emits("\033[1m");
		if(on&UNDER)emits("\033[4m");
		if(on&INVERT)emits("\033[7m");
		now=a;emitcp(screen[i].cp);
	}
	if(now)emits("\033[m");
	emits("\033[K");
}
static void drawitem(struct item *t,int focused){
	char text[260];int n,w=t->width-2;uchar a=focused?INVERT:0;
	set(text,sizeof(text),t->kind==K_CHECK?t->checked?"[x]":"[ ]":t->kind==K_RADIO?t->checked?"(*)":"( )":"[");
	if(t->kind==K_TEXT){
		n=len(t->text);
		append(text,sizeof(text),t->text+(n>w-1?n-w+1:0));
		while(len(text)<w+1)append(text,sizeof(text),"_");
		append(text,sizeof(text),"]");
	}else if(t->kind==K_SELECT||t->kind==K_SUBMIT){
		const char *s=pool+(t->kind==K_SELECT?options[t->options+t->checked].label:t->value);
		set(text,sizeof(text),t->kind==K_SELECT?"<":"[");append(text,sizeof(text)," ");
		n=len(text);set(text+n,clampi(t->width-3,1,(int)sizeof(text)-n-4),s);
		while(len(text)<t->width-2)append(text,sizeof(text)," ");
		append(text,sizeof(text),t->kind==K_SELECT?" >":" ]");
	}
	place(t->col,text,t->width,a);
}
static void clearrow(uchar a){for(int i=0;i<width&&i<1024;i++)screen[i]=(struct cell){' ',0,a};}
static void draw(void){
	char path[48];
	if(graphic)emits("\033]noimage\007");
	clearrow(INVERT);
	place(0," <  >  Reload  Home  ",21,INVERT);
	const char *shown=editing==2||visit<0?address:visits[visit].url;
	int n=len(shown),room=width-23,skip=editing==2&&n>room?n-room:0;
	place(21,shown+skip,room,INVERT);
	paintrow(0,width);
	for(int r=0;r<view();r++){
		int row=top+r;
		clearrow(0);
		if(row<linecount){
			struct line *l=lines+row;
			for(int i=0;i<l->n&&l->left+i<width&&l->left+i<1024;i++){
				struct cell c=cells[l->start+i];
				if(focus>=0&&c.item==focus+1)c.attr|=INVERT;
				screen[l->left+i]=c;
			}
			for(int i=0;i<itemcount;i++)if(items[i].line==row&&items[i].kind!=K_LINK)drawitem(items+i,i==focus);
		}
		paintrow(r+1,width);
	}
	clearrow(0);
	char line[256]="";
	if(job.active){append(line,sizeof(line),"loading ");set(scratch,200,job.url);append(line,sizeof(line),scratch);}
	else if(status[0])append(line,sizeof(line),status);
	else if(focus>=0&&items[focus].kind==K_LINK&&items[focus].href>=0){set(scratch,200,pool+items[focus].href);append(line,sizeof(line),scratch);}
	else append(line,sizeof(line),title);
	place(0,line,width-1,0);
	paintrow(height-1,width);
	for(int i=0;graphic&&i<picturecount;i++){
		struct picture *p=pictures+i;
		int first=p->line-top;
		if(!p->ready||p->line<0||first>=view()||first+p->rows<=0)continue;
		int above=first<0?-first*cellh:0,at=first<0?0:first,rows=(view()-at)*cellh;
		if(rows>p->h-above)rows=p->h-above;
		if(rows<=0)continue;
		picturefile(path,sizeof(path),i);
		moveto(at+1,p->col);emits("\033]image;");emitn(above);emits(";");emitn(rows);emits(";");emits(path);emits("\007");
	}
	if(editing==2)moveto(0,clampi(21+n-skip,0,width-1));
	else if(editing&&focus>=0)moveto(clampi(items[focus].line-top+1,0,height-1),items[focus].col+1+clampi(len(items[focus].text),0,items[focus].width-3));
	else moveto(height-1,width-1);
	flush();
}

static int itemline(int i){
	if(items[i].line>=0)return items[i].line;
	for(int r=0;r<linecount;r++)for(int k=0;k<lines[r].n;k++)if(cells[lines[r].start+k].item==i+1)return r;
	for(int k=0;k<picturecount;k++)if(pictures[k].item==i&&pictures[k].line>=0)return pictures[k].line;
	return -1;
}
static void step(int by){
	int i=focus,line;
	editing=0;status[0]=0;
	if(i<0&&itemcount){
		i=by>0?-1:itemcount;
		if(by>0)while(i+1<itemcount&&((line=itemline(i+1))<top))i++;
	}
	for(i+=by;i>=0&&i<itemcount;i+=by)if(items[i].kind!=K_HIDDEN&&(line=itemline(i))>=0){
		focus=i;
		if(line<top||line>=top+view())scroll(line-view()/2);
		return;
	}
	focus=-1;
}
static void click(int col,int row){
	status[0]=0;
	if(row==0){
		if(col<4)travel(-1);
		else if(col<7)travel(1);
		else if(col<14&&visit>=0)load(PAGE_LOAD,0,visits[visit].url,1);
		else if(col>=15&&col<20)navigate(HOME,1);
		else if(col>=21){if(visit>=0)set(address,sizeof(address),visits[visit].url);editing=2;focus=-1;}
		return;
	}
	int line=top+row-1,hit=-1;
	editing=0;focus=-1;
	if(row>view()||line>=linecount)return;
	struct line *l=lines+line;
	if(col>=l->left&&col<l->left+l->n)hit=cells[l->start+col-l->left].item-1;
	for(int i=0;i<picturecount;i++){
		struct picture *p=pictures+i;
		if(p->line>=0&&p->item>=0&&line>=p->line&&line<p->line+p->rows&&col>=p->col&&col<p->col+(p->w+cellw-1)/cellw)hit=p->item;
	}
	if(hit>=0)activate(hit);
}
static void edit(int c){
	char *s=editing==2?address:items[focus].text;int cap=editing==2?(int)sizeof(address):(int)sizeof(items[0].text),n=len(s);
	if(c==27){editing=0;return;}
	if(c==21){s[0]=0;return;}
	if(c==8||c==127){while(n&&(s[n-1]&0xc0)==0x80)n--;if(n)n--;s[n]=0;return;}
	if(c=='\n'||c=='\r'){
		int which=editing;
		editing=0;
		if(which==2)open_address(address);
		else submit(focus);
		return;
	}
	if(c=='\t'){step(1);return;}
	if(c>=32&&n<cap-1){s[n]=c;s[n+1]=0;}
}
static void key(int c){
	if(editing){edit(c);return;}
	switch(c){
	case 'q':case 17:quit=1;break;
	case KEY_DOWN:case 'j':scroll(top+1);break;
	case KEY_UP:case 'k':scroll(top-1);break;
	case KEY_PGDN:case ' ':scroll(top+view()-1);break;
	case KEY_PGUP:scroll(top-view()+1);break;
	case KEY_HOME:scroll(0);break;
	case KEY_END:scroll(linecount);break;
	case KEY_LEFT:case 'b':case 8:case 127:travel(-1);break;
	case KEY_RIGHT:case 'f':travel(1);break;
	case '\t':case 'n':step(1);break;
	case 'p':step(-1);break;
	case '\n':case '\r':if(focus>=0)activate(focus);break;
	case 'g':address[0]=0;editing=2;break;
	case 'e':if(visit>=0)set(address,sizeof(address),visits[visit].url);editing=2;break;
	case 'h':navigate(HOME,1);break;
	case 'r':if(visit>=0)load(PAGE_LOAD,0,visits[visit].url,1);break;
	case 's':save();break;
	case 27:cancel();status[0]=0;focus=-1;break;
	}
}
static void resize(int rows,int cols){
	int wide=clampi(cols,20,1023),tallest=clampi(rows,4,500);
	sized=1;
	if(wide==width&&tallest==height)return;
	width=wide;height=tallest;layout(1);scroll(top);
}
static void sequence(const uchar *s,int n,int f){
	int v[3]={0,0,0},k=0,mouse=n&&s[0]=='<';
	for(int i=mouse;i<n;i++){
		if(s[i]>='0'&&s[i]<='9'&&v[k]<10000)v[k]=v[k]*10+s[i]-'0';
		else if(s[i]==';'&&k<2)k++;
	}
	if(mouse){
		if(v[0]==64||v[0]==65)scroll(top+(v[0]==64?-3:3));
		else if(v[0]==0&&f=='M')click(v[1]-1,v[2]-1);
	}else if(f=='t'&&v[0]==8)resize(v[1],v[2]);
	else if(f=='t'&&v[0]==6&&v[1]>0&&v[2]>0){cellh=v[1];cellw=v[2];graphic=1;}
	else if(f>='A'&&f<='D')key(f=='A'?KEY_UP:f=='B'?KEY_DOWN:f=='C'?KEY_RIGHT:KEY_LEFT);
	else if(f=='~')key(v[0]==5?KEY_PGUP:v[0]==6?KEY_PGDN:v[0]==1?KEY_HOME:v[0]==4?KEY_END:0);
}
static void feed(void){
	static uchar in[512];static int n;
	int got=read(0,in+n,sizeof(in)-n),i=0;
	if(got<=0){quit=1;return;}
	n+=got;
	while(i<n){
		if(in[i]!=27||(i+1==n&&got==1)){key(in[i++]);continue;}
		if(i+1==n)break;
		if(in[i+1]!='['){key(in[i++]);continue;}
		int k=i+2;
		while(k<n&&(in[k]<0x40||in[k]>0x7e))k++;
		if(k==n&&n-i<64)break;
		if(k<n)sequence(in+i+2,k-i-2,in[k]);
		i=k<n?k+1:n;
	}
	copy(in,in+i,n-i);n-=i;
}
static void dump(void){
	for(int r=0;r<linecount;r++){
		clearrow(0);
		int last=lines[r].left+lines[r].n;
		for(int i=0;i<lines[r].n;i++)screen[clampi(lines[r].left+i,0,1023)]=cells[lines[r].start+i];
		for(int i=0;i<itemcount;i++)if(items[i].line==r)drawitem(items+i,0);
		while(last>0&&screen[last-1].cp==' ')last--;
		for(int i=0;i<last;i++)emitcp(screen[i].cp);
		emits("\n");
	}
	flush();
}
static int usage(void){put(2,"usage: web [-d [-w columns]] [URL]\n");return 2;}
int main(int ac,char **av){
	int dumping=0,i=1;char errors[48];
	for(;i<ac&&av[i][0]=='-';i++){
		if(eq(av[i],"-d"))dumping=1;
		else if(eq(av[i],"-w")&&i+1<ac)width=clampi(integer(av[++i]),20,1023);
		else return usage();
	}
	if(i+1<ac)return usage();
	if(!dumping){
		emits("\033[?9001h\033[?1000h\033[?1006h\033[2J\033[18t\033[16t");flush();
		for(int t=0;t<50&&!(sized&&graphic);t++){
			if(S(READY,0,RD,0)>0)feed();
			else S(SLEEP,1,0,0);
		}
	}
	set(address,sizeof(address),i<ac?av[i]:HOME);
	open_address(address);
	while(!quit&&!(dumping&&!job.active&&nextsheet==sheetcount)){
		background();
		if(!dumping)draw();
		struct mxpollfd fd[2]={{dumping?-1:0,MPOLLIN,0},{job.active?job.fd:-1,MPOLLIN,0}};
		if(!job.active&&!dumping&&(nextsheet<sheetcount||(graphic&&nextpicture<picturecount)))continue;
		if(S(POLL,fd,2,-1)<0)continue;
		if(fd[0].revents)feed();
		if(job.active&&fd[1].revents)receive();
	}
	if(dumping)dump();
	else{emits("\033[m\033[?1006l\033[?1000l\033[?9001l\033[2J\033[H");flush();}
	cancel();leave();
	temporary(errors,sizeof(errors),".err");S(UNLINK,errors,0,0);
	return dumping&&page&&!page->status;
}
