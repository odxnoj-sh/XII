#include "u.h"
#include "../ports/kcc-version.h"


#define SOURCE_MAX 262144
#define IMAGE_MAX (2*1024*1024)
#define NAME_MAX 63
#define FUN_MAX 2048
#define VAR_MAX 256
#define ARG_MAX 16
#define ARG_ANY (ARG_MAX+1)
#define LOCAL_MAX 4096
#define ARRAY_MAX 262144
#define LOOP_MAX 16
#define BREAK_MAX 256
#define CASE_MAX 256
#define BASE 0x40000000u
#define HEADER 116
#define GLOBAL_MAX 2048
#define DATA_MAX (1024*1024)
#define FIXUP_MAX 32768

enum { END=256, ID, NUM, STR, EQ, NE, LE, GE, AND, OR, SHL, SHR, ARROW, INC, DEC, A_ADD, A_SUB, A_MUL, A_DIV, A_MOD, A_AND, A_OR, A_XOR, A_SHL, A_SHR, ELLIPSIS };
static char *source;
static uchar *image;
static int pos, begin, end, tok, ip=HEADER, depth, functions, variables, locals;
typedef unsigned long long wideuint;
static wideuint ppdivide(wideuint,wideuint,wideuint*);
static wideuint value;
static int numtype;
struct function { char name[NAME_MAX+1]; int addr, argc, mask, ret, ftype, param[ARG_MAX], internal, hidden; };
struct variable { char name[NAME_MAX+1]; int offset, type, internal, hidden, static_index; };
static struct function fn[FUN_MAX];
static int deforder[FUN_MAX], defend[FUN_MAX], ndefs;
static struct variable var[VAR_MAX+GLOBAL_MAX];
static int globals, ndata;
static uchar *data, *object;

static struct {int at, kind, target;} fixups[FIXUP_MAX];
static int nfixups;
enum { R_CALL=1, R_GLOBAL, R_CODE, R_FNADDR, R_DGLOBAL, R_DFNADDR, R_DCODE };
static struct loop {int cont,n,breaks[BREAK_MAX];} loops[LOOP_MAX];
static int loopdepth;


enum { K_VOID, K_INT, K_PTR, K_ARRAY, K_STRUCT, K_UNION, K_ENUM, K_FUNC, K_BITFIELD, K_FLOAT };
enum { TY_VOID=1, TY_INT, TY_UINT, TY_CHAR, TY_UCHAR, TY_SHORT, TY_USHORT, TY_LONG, TY_ULONG, TY_SCHAR, TY_BOOL, TY_LLONG, TY_ULLONG, TY_FLOAT, TY_DOUBLE };
#define TYPES 2048
#define MEMBERS 4096
#define ALIASES 1024
#define CONSTS 2048
struct type { int kind, size, align, uns, base, count, complete, qual, origin, variadic, bitoff, scope; char tag[NAME_MAX+1]; };
struct member { int owner, type, offset; char name[NAME_MAX+1]; };
static struct type types[TYPES];
static int typeparams[TYPES][ARG_MAX];
static struct member members[MEMBERS];
static struct {char name[NAME_MAX+1];int type;} aliases[ALIASES];
static struct {char name[NAME_MAX+1];uint value;} constants[CONSTS];
static int ntypes=16,nmembers,naliases,nconstants,currentret=TY_INT;
static int ghash[GLOBAL_MAX],gbytes[GLOBAL_MAX],gstate[GLOBAL_MAX];
#define LV 1
#define ZERO 2
#define RVADDR 4
#define ET(t) ((t)<<3)
#define TYPE(e) ((e)>>3)


static void fail(const char *msg)
{
    int line=1;
    for(int i=0;i<begin;i++) if(source[i]=='\n') line++;
    put(2,"kcc: line "); number(2,line); put(2,": "); put(2,msg); put(2,"\n");
    exit(1);
}
static void failname(const char *msg,const char *s)
{
    char b[128];int n=0;
    while(*msg&&n<100)b[n++]=*msg++;
    if(n<127)b[n++]=' ';
    while(*s&&n<126)b[n++]=*s++;
    b[n]=0;fail(b);
}
static void enter(void){ if(++depth>64) fail("syntax nesting limit"); }
static void leave(void){ depth--; }
static int digit(int c){return c>='0'&&c<='9';}
static int hexdigit(int c){if(digit(c))return c-'0';if(c>='a'&&c<='f')return c-'a'+10;if(c>='A'&&c<='F')return c-'A'+10;return -1;}
static int escapeat(int *p){
    int c=(uchar)source[(*p)++];
    if(c=='a')return 7;if(c=='b')return 8;if(c=='f')return 12;if(c=='n')return 10;if(c=='r')return 13;if(c=='t')return 9;if(c=='v')return 11;
    if(c=='\\'||c=='\''||c=='"'||c=='?')return c;
    if(c>='0'&&c<='7'){int n=c-'0';for(int i=1;i<3&&source[*p]>='0'&&source[*p]<='7';i++)n=n*8+source[(*p)++]-'0';if(n>255)fail("octal escape out of byte range");return n;}
    if(c=='x'){int n=0,d=hexdigit(source[*p]);if(d<0)fail("empty hex escape");while((d=hexdigit(source[*p]))>=0){if(n>(255-d)/16)fail("hex escape out of byte range");n=n*16+d;(*p)++;}return n;}
    fail("unsupported escape");return 0;
}
static int stringbyte(int *i){int c=(uchar)source[*i];if(c=='\\'){int j=*i+1;c=escapeat(&j);*i=j-1;}return c;}
static int alpha(int c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_';}
static int space(int c){return c==' '||c=='\t'||c=='\r'||c=='\n';}



#define BIGWORDS 128
struct big {uint w[BIGWORDS];int n;};
static void bigtrim(struct big*a){while(a->n&&!a->w[a->n-1])a->n--;}
static void bigset(struct big*a,uint x){a->n=x?1:0;a->w[0]=x;}
static void bigmul(struct big*a,uint m,uint d){wideuint c=d;for(int i=0;i<a->n;i++){wideuint v=(wideuint)a->w[i]*m+c;a->w[i]=(uint)v;c=v>>32;}if(c){if(a->n==BIGWORDS)fail("floating literal precision limit");a->w[a->n++]=(uint)c;}}
static int bigbits(const struct big*a){if(!a->n)return 0;uint x=a->w[a->n-1];int z=0;while(x){z++;x>>=1;}return (a->n-1)*32+z;}
static int bigcmp(const struct big*a,const struct big*b){if(a->n!=b->n)return a->n>b->n?1:-1;for(int i=a->n;i>0;i--)if(a->w[i-1]!=b->w[i-1])return a->w[i-1]>b->w[i-1]?1:-1;return 0;}
static void bigshift(struct big*a,int k){if(k<0||k>=BIGWORDS*32)fail("floating exponent limit");if(!a->n||!k)return;int words=k/32,bits=k%32;if(a->n+words+(bits!=0)>BIGWORDS)fail("floating precision limit");if(words){for(int i=a->n-1;i>=0;i--)a->w[i+words]=a->w[i];for(int i=0;i<words;i++)a->w[i]=0;a->n+=words;}if(bits){uint c=0;for(int i=0;i<a->n;i++){uint x=a->w[i];a->w[i]=(x<<bits)|c;c=x>>(32-bits);}if(c)a->w[a->n++]=c;}}
static void bigsub(struct big*a,const struct big*b){uint borrow=0;for(int i=0;i<a->n;i++){wideuint d=(i<b->n?b->w[i]:0)+(wideuint)borrow;uint x=a->w[i];a->w[i]=x-(uint)d;borrow=(wideuint)x<d;}if(borrow)fail("floating rounding invariant");bigtrim(a);}
static wideuint bigquot(struct big*a,const struct big*b){wideuint q=0;int k=bigbits(a)-bigbits(b);if(k>63)fail("floating rounding quotient limit");for(;k>=0;k--){struct big t=*b;bigshift(&t,k);if(bigcmp(a,&t)>=0){bigsub(a,&t);q|=1ull<<k;}}return q;}
static wideuint floatround(struct big n,struct big d,int single){
    if(!n.n)return 0;int p=single?24:53,emin=single?-126:-1022,emax=single?127:1023,bias=single?127:1023;
    int e=bigbits(&n)-bigbits(&d);struct big t;
    if(e>=0){t=d;bigshift(&t,e);if(bigcmp(&n,&t)<0)e--;}
    else{t=n;bigshift(&t,-e);if(bigcmp(&t,&d)<0)e--;}
    if(e>emax)fail("floating literal overflow");if(e<emin-p-1)return 0;
    int sub=e<emin,actual=sub?emin:e,scale=p-1-actual;
    if(scale>=0)bigshift(&n,scale);else bigshift(&d,-scale);
    wideuint q=bigquot(&n,&d);bigshift(&n,1);int cmp=bigcmp(&n,&d);if(cmp>0||(cmp==0&&(q&1)))q++;
    if(q==(1ull<<p)){q>>=1;actual++;sub=0;}
    if(actual>emax)fail("floating literal overflow");
    if(sub&&q<(1ull<<(p-1)))return q;
    return ((wideuint)(actual+bias)<<(p-1))|(q&((1ull<<(p-1))-1));
}
static int isfloatliteral(int start){int hex=source[start]=='0'&&(source[start+1]=='x'||source[start+1]=='X');int i=start+(hex?2:0);while(hex?hexdigit(source[i])>=0:digit(source[i]))i++;return source[i]=='.'||(hex?(source[i]=='p'||source[i]=='P'):(source[i]=='e'||source[i]=='E'));}
static void floatliteral(int start){
    int i=start,hex=source[i]=='0'&&(source[i+1]=='x'||source[i+1]=='X'),base=hex?16:10;if(hex)i+=2;
    struct big n={0},d={0};bigset(&d,1);int frac=0,point=0,nd=0,significant=0;
    for(;;){int x=hexdigit(source[i]);if(x>=0&&x<base){if(++nd>256)fail("floating literal digit limit");bigmul(&n,base,x);if(n.n)significant++;if(point)frac++;i++;}else if(source[i]=='.'&&!point){point=1;i++;}else break;}
    if(!nd)fail("invalid floating literal");int e=0,neg=0;
    if(hex?(source[i]=='p'||source[i]=='P'):(source[i]=='e'||source[i]=='E')){i++;if(source[i]=='+'||source[i]=='-')neg=source[i++]=='-';if(!digit(source[i]))fail("invalid floating exponent");while(digit(source[i])){if(e<20000)e=e*10+source[i]-'0';i++;}if(e>20000)e=20000;if(neg)e=-e;}
    else if(hex)fail("hex floating literal requires p exponent");
    int single=source[i]=='f'||source[i]=='F';if(single)i++;else if(source[i]=='l'||source[i]=='L')fail("long double unsupported");if(alpha(source[i])||digit(source[i])||source[i]=='.')fail("invalid floating suffix");
    pos=i;numtype=single?TY_FLOAT:TY_DOUBLE;tok=NUM;if(!n.n){value=0;return;}
    if(hex){e-=4*frac;int top=bigbits(&n)+e;if(top>1100)fail("floating literal overflow");if(top<-1200){value=0;return;}if(e>=0)bigshift(&n,e);else bigshift(&d,-e);}
    else{e-=frac;int top=significant+e;if(top>310)fail("floating literal overflow");if(top<-350){value=0;return;}if(e>=0){for(int j=0;j<e;j++)bigmul(&n,10,0);}else for(int j=0;j< -e;j++)bigmul(&d,10,0);}
    value=floatround(n,d,single);
}

static void next(void)
{
    for(;;){
        while(space(source[pos])) pos++;
        begin=pos;
        if(source[pos]=='/'&&source[pos+1]=='/'){
            while(source[pos]&&source[pos]!='\n')pos++;
        }else if(source[pos]=='/'&&source[pos+1]=='*'){
            pos+=2;
            while(source[pos]&&!(source[pos]=='*'&&source[pos+1]=='/'))pos++;
            if(!source[pos])fail("unterminated comment");
            pos+=2;
        }else break;
    }
    begin=pos; int c=(uchar)source[pos];
    if(!c){tok=END;end=pos;return;}
    pos++;
    if(alpha(c)){
        while(alpha(source[pos])||digit(source[pos]))pos++;
        if(pos-begin>NAME_MAX)fail("identifier too long");
        tok=ID;
    }else if((digit(c)||(c=='.'&&digit(source[pos])))&&isfloatliteral(begin)){floatliteral(begin);
    }else if(digit(c)){
        value=c-'0';int base=10;
        if(c=='0'){base=8;if(source[pos]=='x'||source[pos]=='X'){base=16;pos++;if(hexdigit(source[pos])<0)fail("invalid hex literal");}}
        wideuint cap=ppdivide(~0ull,base,0),last=~0ull-cap*base;
        int d;while((d=hexdigit(source[pos]))>=0&&d<base){pos++;if(value>cap||(value==cap&&(wideuint)d>last))fail("integer literal out of range");value=value*base+d;}
        int uns=0,lng=0;while(source[pos]=='u'||source[pos]=='U'||source[pos]=='l'||source[pos]=='L'){int ch=source[pos++];if(ch=='u'||ch=='U'){if(uns)fail("duplicate unsigned suffix");uns=1;}else{if(lng)fail("duplicate long suffix");lng=1;if(source[pos]==ch){lng=2;pos++;}}}
        if(alpha(source[pos])||digit(source[pos]))fail("unsupported number literal");
        if(lng==2||value>0xffffffffull||(!uns&&base==10&&value>0x7fffffffull)){if(!uns&&(value>>63)){if(base==10)fail("decimal integer exceeds signed range");uns=1;}numtype=uns?TY_ULLONG:TY_LLONG;}
        else {if(value>0x7fffffffu)uns=1;numtype=lng?(uns?TY_ULONG:TY_LONG):(uns?TY_UINT:TY_INT);}tok=NUM;

    }else if(c=='\''){
        c=(uchar)source[pos++];if(!c||c=='\n'||c=='\'')fail("invalid character literal");
        if(c=='\\')c=escapeat(&pos);
        if(source[pos]!='\'')fail("expected closing quote");
        pos++;value=c;numtype=TY_INT;tok=NUM;
    }else if(c=='"'){
        while(source[pos]&&source[pos]!='"'){
            if(source[pos]=='\n')fail("newline in string");
            if(source[pos]=='\\'){
                pos++;
                if(!source[pos]||source[pos]=='\n')fail("unterminated string");
            }
            pos++;
        }
        if(!source[pos])fail("unterminated string");
        pos++;tok=STR;
    }else{
        int d=source[pos];tok=c;
        if(c=='.'&&d=='.'&&source[pos+1]=='.'){tok=ELLIPSIS;pos++;}
        if(c=='='&&d=='=')tok=EQ;
        if(c=='!'&&d=='=')tok=NE;
        if(c=='<'&&d=='=')tok=LE;
        if(c=='>'&&d=='=')tok=GE;
        if(c=='&'&&d=='&')tok=AND;
        if(c=='|'&&d=='|')tok=OR;
        if(c=='<'&&d=='<')tok=SHL;
        if(c=='>'&&d=='>')tok=SHR;
        if(c=='-'&&d=='>')tok=ARROW;
        if(c=='+'&&d=='+')tok=INC;
        if(c=='-'&&d=='-')tok=DEC;
        if(d=='='){if(c=='+')tok=A_ADD;if(c=='-')tok=A_SUB;if(c=='*')tok=A_MUL;if(c=='/')tok=A_DIV;if(c=='%')tok=A_MOD;if(c=='&')tok=A_AND;if(c=='|')tok=A_OR;if(c=='^')tok=A_XOR;}
        if((tok==SHL||tok==SHR)&&source[pos+1]=='='){tok=tok==SHL?A_SHL:A_SHR;pos++;}
        if(tok!=c)pos++;
    }
    end=pos;
}
static int word(const char *s)
{
    int n=len(s);if(tok!=ID||end-begin!=n)return 0;
    for(int i=0;i<n;i++)if(source[begin+i]!=s[i])return 0;
    return 1;
}
static int accept(int t){if(tok!=t)return 0;next();return 1;}
static void need(int t){if(!accept(t))fail("unexpected token");}
static int keyword(const char *s){if(!word(s))return 0;next();return 1;}
static void name(char *s)
{
    if(tok!=ID||word("int")||word("void")||word("if")||word("else")||word("while")||word("return")||word("for")||word("break")||word("continue")||word("char")||word("static")||word("extern")||word("do")||word("sizeof")||word("struct")||word("union")||word("enum")||word("typedef")||word("unsigned")||word("signed")||word("short")||word("long")||word("const")||word("volatile")||word("switch")||word("case")||word("default")||word("goto")||word("float")||word("double")||word("auto")||word("register")||word("_Bool")||word("_Complex")||word("restrict")||word("inline")||word("_Alignof")||word("_Static_assert"))fail("expected identifier");
    int n=end-begin;for(int i=0;i<n;i++)s[i]=source[begin+i];s[n]=0;next();
}
static void byte(int n){if(ip>=IMAGE_MAX)fail("executable too large");image[ip++]=(uchar)n;}
static void set32(int p,uint n){for(int i=0;i<4;i++)image[p+i]=(uchar)(n>>(8*i));}
static void set16(int p,uint n){image[p]=(uchar)n;image[p+1]=(uchar)(n>>8);}
static void dword(uint n){for(int i=0;i<4;i++)byte(n>>(8*i));}
static void imm(int reg,uint n){byte(0xb8+reg);dword(n);}
static int jump(int cc){if(cc){byte(0x0f);byte(cc);}else byte(0xe9);int p=ip;dword(0);return p;}
static void patch(int p,int target){set32(p,(uint)(target-p-4));}
static void call(int target){byte(0xe8);dword((uint)(target-ip-4));}
static void reloc(int at,int kind,int target)
{
    if(nfixups==FIXUP_MAX)fail("relocation limit");
    fixups[nfixups].at=at;fixups[nfixups].kind=kind;fixups[nfixups++].target=target;
}
static void callfn(int f){byte(0xe8);reloc(ip,R_CALL,f);dword(0);}
static void absref(int kind,int target){reloc(ip,kind,target);dword(0);}
static void test(void){byte(0x85);byte(0xc0);}
static void boolean(int cc){byte(0x0f);byte(cc);byte(0xc0);byte(0x0f);byte(0xb6);byte(0xc0);}
static void trap(void){byte(0xcd);byte(0x80);}
static void epilogue(void){byte(0xc9);byte(0xc3);}
static int scopebase,inbody,taglevel;
static int findlocal(const char *s){for(int i=variables;i>0;i--)if(eq(var[i-1].name,s))return i-1;return -1;}
static int findglobal(const char*s){for(int i=0;i<globals;i++)if(!var[VAR_MAX+i].hidden&&eq(var[VAR_MAX+i].name,s))return i;return -1;}
static int findvar(const char*s){int i=findlocal(s);if(i>=0)return i;i=findglobal(s);return i<0?-1:VAR_MAX+i;}
static int findfn(const char *s){for(int i=0;i<functions;i++)if(!fn[i].hidden&&eq(fn[i].name,s))return i;return -1;}
static void copyname(char *d,const char*s){while((*d++=*s++));}
static int alignup(int n,int a){return (n+a-1)&~(a-1);}
static int newtype(int k,int size,int align,int uns,int base,int count,int complete){
    if(ntypes==TYPES)fail("type limit");int t=ntypes++;
    types[t]=(struct type){.kind=k,.size=size,.align=align,.uns=uns,.base=base,.count=count,.complete=complete};return t;
}
static void inittypes(void){
    types[TY_VOID]=(struct type){.kind=K_VOID,.align=1};
    for(int i=TY_INT;i<=TY_SCHAR;i++)types[i]=(struct type){.kind=K_INT,.size=i==TY_CHAR||i==TY_UCHAR||i==TY_SCHAR?1:i==TY_SHORT||i==TY_USHORT?2:4,.uns=i==TY_UINT||i==TY_UCHAR||i==TY_USHORT||i==TY_ULONG,.complete=1};
    types[TY_BOOL]=(struct type){.kind=K_INT,.size=1,.align=1,.uns=1,.complete=1};
    types[TY_LLONG]=(struct type){.kind=K_INT,.size=8,.align=4,.complete=1};
    types[TY_ULLONG]=(struct type){.kind=K_INT,.size=8,.align=4,.uns=1,.complete=1};
    types[TY_FLOAT]=(struct type){.kind=K_FLOAT,.size=4,.align=4,.complete=1};types[TY_DOUBLE]=(struct type){.kind=K_FLOAT,.size=8,.align=4,.complete=1};
    for(int i=TY_INT;i<=TY_SCHAR;i++)types[i].align=types[i].size;
}
static int unqual(int t){return types[t].origin?types[t].origin:t;}
static int qualify(int t,int q);
static int arraytype(int t,int n);
static int scalar(int t);
static int aggregate(int t);
static int functiontype(int ret,int n,int*args,int variadic){
    ret=unqual(ret);if((!scalar(ret)&&!aggregate(ret)&&ret!=TY_VOID)||n>ARG_MAX)fail("unsupported function return type");
    for(int i=16;i<ntypes;i++)if(!types[i].qual&&types[i].kind==K_FUNC&&types[i].base==ret&&types[i].count==n&&types[i].variadic==variadic){int same=1;for(int j=0;j<n;j++)if(typeparams[i][j]!=unqual(args[j]))same=0;if(same)return i;}
    int t=newtype(K_FUNC,0,1,0,ret,n,0);types[t].variadic=variadic;for(int j=0;j<n;j++)typeparams[t][j]=unqual(args[j]);return t;
}
static int pointer(int t){for(int i=16;i<ntypes;i++)if(!types[i].qual&&types[i].kind==K_PTR&&types[i].base==t)return i;return newtype(K_PTR,4,4,1,t,0,1);}
static int arraytype(int t,int n){if(!types[t].complete||n<0||n>ARRAY_MAX||(n&&types[t].size>DATA_MAX/n))fail("invalid array type or length");for(int i=16;i<ntypes;i++)if(!types[i].qual&&types[i].kind==K_ARRAY&&types[i].base==t&&types[i].count==n)return i;return newtype(K_ARRAY,types[t].size*n,types[t].align,0,t,n,n!=0);}
static int qualify(int t,int q){if(!q)return t;q|=types[t].qual;t=unqual(t);if((q&4)&&(types[t].kind!=K_PTR||types[types[t].base].kind==K_FUNC))fail("restrict requires object pointer");if(types[t].kind==K_FUNC)fail("function cannot be qualified");if(types[t].kind==K_ARRAY)return arraytype(qualify(types[t].base,q),types[t].count);
    for(int i=16;i<ntypes;i++)if(types[i].origin==t&&types[i].qual==q)return i;
    int i=newtype(0,0,0,0,0,0,0);types[i]=types[t];types[i].origin=t;types[i].qual=q;return i;}
static int bitfield(int t){return types[t].kind==K_BITFIELD;}
static int bitfieldtype(int base,int width,int off){int q=types[base].qual;base=unqual(base);for(int i=16;i<ntypes;i++)if(!types[i].qual&&bitfield(i)&&types[i].base==base&&types[i].count==width&&types[i].bitoff==off)return qualify(i,q);
    int t=newtype(K_BITFIELD,types[base].size,types[base].align,types[base].uns,base,width,1);types[t].bitoff=off;return qualify(t,q);}
static int integer_type(int t){return types[t].kind==K_INT||types[t].kind==K_ENUM||bitfield(t);}
static int ptr(int t){return types[t].kind==K_PTR;}
static int wide(int t){return integer_type(t)&&types[t].size==8;}
static int floating(int t){return types[t].kind==K_FLOAT;}
static int twoword(int t){return (wide(t)||floating(t))&&types[t].size==8;}
static int numeric(int t){return integer_type(t)||floating(t);}
static int aggregate(int t){return types[t].kind==K_STRUCT||types[t].kind==K_UNION;}
static int scalar(int t){return numeric(t)||ptr(t);}
static int sizeof_type(int t){if(bitfield(t))fail("sizeof bit-field");if(!types[t].complete||!types[t].size)fail("incomplete type");return types[t].size;}
static int promote(int t){if(bitfield(t))return types[t].count<32?TY_INT:types[t].base;return integer_type(t)&&(types[t].size<4||types[t].kind==K_ENUM)?TY_INT:unqual(t);}
static int common(int a,int b){a=promote(a);b=promote(b);if(a==TY_DOUBLE||b==TY_DOUBLE)return TY_DOUBLE;if(a==TY_FLOAT||b==TY_FLOAT)return TY_FLOAT;if(a==TY_ULLONG||b==TY_ULLONG)return TY_ULLONG;if(a==TY_LLONG||b==TY_LLONG)return TY_LLONG;if(a==TY_ULONG||b==TY_ULONG)return TY_ULONG;if(a==TY_UINT||b==TY_UINT)return a==TY_LONG||b==TY_LONG?TY_ULONG:TY_UINT;if(a==TY_LONG||b==TY_LONG)return TY_LONG;return TY_INT;}
static int unspecified(int t){return types[t].kind==K_FUNC&&types[t].variadic&&!types[t].count;}
static int ptrcompat(int a,int b){a=unqual(a);b=unqual(b);if(a==b)return 1;if(!ptr(a)||!ptr(b))return 0;int x=types[a].base,y=types[b].base;
    if(types[y].qual&~types[x].qual)return 0;x=unqual(x);y=unqual(y);
    return x==y||x==TY_VOID||y==TY_VOID||(types[x].base==types[y].base&&types[x].kind==types[y].kind&&(unspecified(x)||unspecified(y)));}
static void compatible(int dst,int src){int t=TYPE(src);if((unqual(dst)==TY_BOOL||(bitfield(dst)&&types[dst].base==TY_BOOL))&&scalar(t))return;if(numeric(dst)&&numeric(t))return;if(ptr(dst)&&((ptr(t)&&ptrcompat(dst,t))||(src&ZERO)))return;if(unqual(dst)==unqual(t)&&aggregate(dst))return;fail("incompatible types");}
static int modifiable(int t,int depth){if(depth>64)fail("type nesting limit");if(types[t].qual&1)return 0;t=unqual(t);if(types[t].kind==K_ARRAY)return modifiable(types[t].base,depth+1);if(aggregate(t))for(int i=0;i<nmembers;i++)if(members[i].owner==t&&!modifiable(members[i].type,depth+1))return 0;return 1;}
static uint mix(uint h,uint n){return (h^n)*16777619u;}
static uint hashname(uint h,const char*s){for(;*s;s++)h=mix(h,(uchar)*s);return mix(h,0);}
static uint typehash(int t,int indirect,int nesting){
    if(nesting>64)fail("type nesting limit");int qual=types[t].qual;t=unqual(t);struct type*q=types+t;uint h=mix(mix(2166136261u,q->kind),qual);
    if(q->kind==K_INT||q->kind==K_VOID||q->kind==K_FLOAT)return mix(h,t);
    if(q->kind==K_PTR)return mix(h,typehash(q->base,1,nesting+1));
    if(q->kind==K_FUNC){h=mix(mix(h,q->count),typehash(q->base,0,nesting+1));if(q->variadic)h=mix(h,0x56415247u);for(int i=0;i<q->count;i++)h=mix(h,typehash(typeparams[t][i],0,nesting+1));return h;}
    if(q->kind==K_ARRAY)return mix(mix(h,q->count),typehash(q->base,0,nesting+1));
    if(q->kind==K_BITFIELD)return mix(mix(mix(h,q->count),q->bitoff),typehash(q->base,0,nesting+1));
    h=hashname(h,q->tag);if(indirect&&q->tag[0])return h;
    h=mix(h,q->size);for(int i=0;i<nmembers;i++)if(members[i].owner==t){h=hashname(h,members[i].name);h=mix(h,members[i].offset);h=mix(h,typehash(members[i].type,0,nesting+1));}return h;
}
static uint globalhash(int t){return types[t].kind==K_ARRAY?mix(typehash(types[t].base,0,0),0x41525259u):typehash(t,0,0);}
static int signature(int ret,int n,int *args,int variadic){uint h=mix(typehash(ret,0,0),n);if(variadic)h=mix(h,0x56415247u);for(int i=0;i<n;i++)h=mix(h,typehash(unqual(args[i]),0,0));return h?h:1;}
static int aliaslookup(void){for(int i=0;i<naliases;i++)if(word(aliases[i].name))return aliases[i].type;return 0;}
static int aliasname(const char*s){for(int i=0;i<naliases;i++)if(eq(aliases[i].name,s))return 1;return 0;}
static int constlookup(const char*s,uint*v){for(int i=0;i<nconstants;i++)if(eq(s,constants[i].name)){*v=constants[i].value;return 1;}return 0;}
static void newalias(char*s,int t){for(int i=0;i<naliases;i++)if(eq(s,aliases[i].name))fail("duplicate typedef");uint v;if(findvar(s)>=0||findfn(s)>=0||constlookup(s,&v)||naliases==ALIASES)fail("conflicting typedef or limit");copyname(aliases[naliases].name,s);aliases[naliases++].type=t;}
static int typeword(void){return word("const")||word("volatile")||word("restrict")|| word("int")||word("void")||word("char")||word("short")||word("long")||word("float")||word("double")||word("_Bool")||word("signed")||word("unsigned")||word("struct")||word("union")||word("enum")||aliaslookup();}
static int decltype(void),declarator(int,char*,int);
static int parse_decl(int,char*,int,char (*)[NAME_MAX+1]);
static uint offsetofexpr(void);
static int sizeofoperand(int align);
struct cval {wideuint v;int t;};
static wideuint cnormalize(wideuint n,int t){int z=types[t].size;if(unqual(t)==TY_BOOL)return !!n;if(z<8){int bits=z*8;wideuint mask=(1ull<<bits)-1;n&=mask;if(!types[t].uns&&(n&(1ull<<(bits-1))))n|=~mask;}return n;}
static double cdouble(struct cval a){if(unqual(a.t)==TY_FLOAT){union{uint u;float f;}v;v.u=(uint)a.v;return v.f;}if(unqual(a.t)==TY_DOUBLE){union{wideuint u;double f;}v;v.u=a.v;return v.f;}return types[a.t].uns?(double)a.v:(double)(long long)a.v;}
static struct cval cfloat(double x,int t){if(unqual(t)==TY_FLOAT){union{uint u;float f;}v;volatile float f=(float)x;v.f=f;return (struct cval){v.u,t};}union{wideuint u;double f;}v;volatile double f=x;v.f=f;return (struct cval){v.u,t};}
static int ctruth(struct cval a){return floating(a.t)?cdouble(a)!=0:a.v!=0;}
static struct cval cconvert(struct cval a,int t,int eval){if(floating(t)){if(unqual(t)==TY_FLOAT&&integer_type(a.t)){union{uint u;float f;}v;volatile float f=types[a.t].uns?(float)a.v:(float)(long long)a.v;v.f=f;return (struct cval){v.u,t};}return cfloat(cdouble(a),t);}if(unqual(t)==TY_BOOL)return (struct cval){ctruth(a),t};if(floating(a.t)){double x=cdouble(a);int bits=types[t].size*8;double limit=1;for(int i=0;i<bits-(types[t].uns?0:1);i++)limit*=2;if(!(x<limit&&x>(types[t].uns?-1.0:-limit-1.0))&&!( !types[t].uns&&x==-limit)){if(eval)fail("floating constant conversion out of range");x=0;}if(types[t].uns){if(x<0)x=0;a.v=(wideuint)x;}else a.v=(wideuint)(long long)x;}return (struct cval){cnormalize(a.v,t),t};}
static struct cval constexpr_eval(int min,int eval);
static int precedence(int op){switch(op){case OR:return 1;case AND:return 2;case '|':return 3;case '^':return 4;case '&':return 5;case EQ:case NE:return 6;case '<':case '>':case LE:case GE:return 7;case SHL:case SHR:return 8;case '+':case '-':return 9;case '*':case '/':case '%':return 10;default:return 0;}}
static struct cval cprefix(int eval){enter();struct cval a;
    if(tok==NUM){a=(struct cval){floating(numtype)?value:cnormalize(value,numtype),numtype};next();}
    else if(tok=='+'||tok=='-'||tok=='~'||tok=='!'){int op=tok;next();a=cprefix(eval);a.t=promote(a.t);if(floating(a.t)){if(op=='~')fail("invalid floating complement");if(op=='-')a.v^=unqual(a.t)==TY_FLOAT?0x80000000ull:0x8000000000000000ull;else if(op=='!')a=(struct cval){!ctruth(a),TY_INT};leave();return a;}int bits=types[a.t].size*8;wideuint min=cnormalize(1ull<<(bits-1),a.t);if(op=='-'){if(eval&&!types[a.t].uns&&a.v==min)fail("signed constant overflow");a.v=cnormalize(0ull-a.v,a.t);}else if(op=='~')a.v=cnormalize(~a.v,a.t);else if(op=='!'){a.v=!a.v;a.t=TY_INT;}}
    else if(word("sizeof")||word("_Alignof")){int align=word("_Alignof");next();a=(struct cval){sizeofoperand(align),TY_UINT};}
    else if(keyword("__builtin_offsetof"))a=(struct cval){offsetofexpr(),TY_UINT};
    else if(accept('(')){if(typeword()){char d[NAME_MAX+1];int t=declarator(decltype(),d,1);if(*d||(!numeric(t)&&!ptr(t)))fail("invalid numeric constant cast");need(')');
        struct cval x=cprefix(eval);
        if(ptr(t)){
            if(!scalar(x.t))fail("pointer constant cast requires scalar");
            a=(struct cval){cnormalize(x.v,unqual(t)),unqual(t)};
        }else if(ptr(x.t)){
            if(!integer_type(t))fail("unsupported pointer constant conversion");
            a=(struct cval){cnormalize(x.v,unqual(t)),unqual(t)};
        }else a=cconvert(x,unqual(t),eval);}else{a=constexpr_eval(1,eval);need(')');}}
    else{char namebuf[NAME_MAX+1];uint n;name(namebuf);if(findvar(namebuf)>=0||!constlookup(namebuf,&n))fail("integer constant required");a=(struct cval){cnormalize(n,TY_INT),TY_INT};}leave();return a;}
static wideuint magnitude(wideuint n){return n>>63?0ull-n:n;}
static struct cval constexpr_eval(int min,int eval){enter();struct cval a=cprefix(eval);int prec;while((prec=precedence(tok))>=min){int op=tok;next();int active=eval&&!(op==AND&&!ctruth(a))&&!(op==OR&&ctruth(a));struct cval b=constexpr_eval(prec+1,active);int t=op==SHL||op==SHR?promote(a.t):common(a.t,b.t);if(floating(a.t)||floating(b.t)){if(op==OR||op==AND){a=(struct cval){op==OR?(ctruth(a)||ctruth(b)):(ctruth(a)&&ctruth(b)),TY_INT};continue;}if(op=='%'||op==SHL||op==SHR||op=='&'||op=='|'||op=='^')fail("integer constant operands required");double x=cdouble(cconvert(a,t,eval)),y=cdouble(cconvert(b,t,eval)),v=0;if(op==EQ||op==NE||op=='<'||op=='>'||op==LE||op==GE){a=(struct cval){op==EQ?x==y:op==NE?x!=y:op=='<'?x<y:op=='>'?x>y:op==LE?x<=y:x>=y,TY_INT};continue;}if(op=='/') {if(!y){if(eval)fail("floating constant division by zero");y=1;}v=x/y;}else if(op=='+')v=x+y;else if(op=='-')v=x-y;else if(op=='*')v=x*y;else fail("invalid floating constant operation");a=cfloat(v,t);continue;}int uns=types[t].uns,bits=types[t].size*8;wideuint x=cnormalize(a.v,t),y=cnormalize(b.v,t),v=0,sign=1ull<<(bits-1),cap=sign-1;
        if(op==OR||op==AND){v=op==OR?(a.v||b.v):(a.v&&b.v);t=TY_INT;}
        else if(op==EQ||op==NE||op=='<'||op=='>'||op==LE||op==GE){int lt=uns?x<y:(long long)x<(long long)y;v=op==EQ?x==y:op==NE?x!=y:op=='<'?lt:op==LE?lt||x==y:op=='>'?!lt&&x!=y:!lt;t=TY_INT;}
        else if(op==SHL||op==SHR){y=b.v;if(y>=(wideuint)bits){if(eval)fail("invalid constant shift");y=0;}if(eval&&op==SHL&&!uns&&((x>>63)||x>(cap>>y)))fail("signed constant shift overflow");v=op==SHL?x<<y:uns?x>>y:(wideuint)((long long)x>>y);}
        else if(op=='/'||op=='%'){if(!y||(!uns&&x==cnormalize(sign,t)&&y==~0ull)){if(eval)fail("invalid constant division");y=1;}wideuint rem,q;if(uns)q=ppdivide(x,y,&rem);else{q=ppdivide(magnitude(x),magnitude(y),&rem);if((x^y)>>63)q=0ull-q;if(x>>63)rem=0ull-rem;}v=op=='/'?q:rem;}
        else if(op=='&'||op=='|'||op=='^')v=op=='&'?x&y:op=='|'?x|y:x^y;
        else if(op=='+'){v=x+y;if(eval&&!uns&&((~(x^y)&(x^v))&sign))fail("signed constant overflow");}
        else if(op=='-'){v=x-y;if(eval&&!uns&&(((x^y)&(x^v))&sign))fail("signed constant overflow");}
        else if(op=='*'){v=x*y;if(eval&&!uns){wideuint ax=magnitude(x),ay=magnitude(y),lim=(x^y)>>63?sign:cap;if(ay&&ax>ppdivide(lim,ay,0))fail("signed constant overflow");}}
        a=(struct cval){cnormalize(v,t),t};}
    if(min==1&&accept('?')){struct cval b=constexpr_eval(1,eval&&ctruth(a));need(':');struct cval c=constexpr_eval(1,eval&&!ctruth(a));int t=common(b.t,c.t);a=cconvert(ctruth(a)?b:c,t,eval);}
    leave();return a;}
static uint constint(void){struct cval c=constexpr_eval(1,1);wideuint v=c.v;if(!integer_type(c.t)||(v>0xffffffffull&&(types[c.t].uns||v<0xffffffff80000000ull)))fail("32-bit integer constant required");return (uint)v;}
static void staticassertion(void){need('(');struct cval c=constexpr_eval(1,1);if(!integer_type(c.t))fail("static assertion requires integer constant");wideuint n=c.v;need(',');if(tok!=STR)fail("expected static assertion message");while(tok==STR)next();need(')');need(';');if(!n)fail("static assertion failed");}
static uint offsetofexpr(void){need('(');char dummy[NAME_MAX+1];int t=declarator(decltype(),dummy,1);if(*dummy||!aggregate(t))fail("offsetof requires aggregate type");need(',');uint off=0;for(;;){if(!aggregate(t)||!types[t].complete)fail("invalid offsetof member");char field[NAME_MAX+1];name(field);int owner=unqual(t),i;for(i=0;i<nmembers;i++)if(members[i].owner==owner&&eq(members[i].name,field))break;if(i==nmembers||bitfield(members[i].type))fail("invalid offsetof member");off+=members[i].offset;t=members[i].type;while(accept('[')){if(types[t].kind!=K_ARRAY)fail("invalid offsetof subscript");uint n=constint();need(']');t=types[t].base;uint z=sizeof_type(t);if(n>(0xffffffffu-off)/z)fail("offsetof overflow");off+=n*z;}if(!accept('.'))break;}need(')');return off;}
static int quals(void){int q=0;while(word("const")||word("volatile")||word("restrict")){q|=word("const")?1:word("volatile")?2:4;next();}return q;}
static void completevariants(int t){for(int i=16;i<ntypes;i++)if(types[i].origin==t){types[i].size=types[t].size;types[i].align=types[t].align;types[i].complete=types[t].complete;}}
static int tagtype(int kind){
    char tag[NAME_MAX+1]="";if(tok==ID)name(tag);
    int t=0;if(*tag)for(int i=ntypes-1;i>=16;i--)if(!types[i].origin&&(types[i].kind==K_STRUCT||types[i].kind==K_UNION||types[i].kind==K_ENUM)&&eq(types[i].tag,tag)){if((tok=='{'||tok==';')&&types[i].scope!=taglevel)break;if(types[i].kind!=kind)fail("conflicting tag kind");t=i;break;}
    if(!t){if(!*tag&&tok!='{')fail("expected tag or definition");t=newtype(kind,0,1,0,0,0,0);types[t].scope=taglevel;copyname(types[t].tag,tag);}
    if(!accept('{'))return t;
    if(types[t].complete)fail("duplicate tag definition");
    if(kind==K_ENUM){uint n=0;do{char s[NAME_MAX+1];name(s);uint dummy;if(constlookup(s,&dummy)||aliasname(s)||findvar(s)>=0||findfn(s)>=0||nconstants==CONSTS)fail("duplicate enumerator or limit");if(accept('='))n=constint();copyname(constants[nconstants].name,s);constants[nconstants++].value=n++;if(!accept(','))break;if(tok=='}')break;}while(1);need('}');types[t].size=types[t].align=4;types[t].complete=1;completevariants(t);return t;}
    int size=0,a=1,fields=0,flex=0,bitend=0;
    while(tok!='}'){
        if(tok==END)fail("missing aggregate }");if(keyword("_Static_assert")){staticassertion();continue;}int base=decltype();
        do{char s[NAME_MAX+1]="";int mt=tok==':'?base:declarator(base,s,0),ma=types[mt].align,ms,off;
            if(flex)fail("flexible array must be last");
            if(accept(':')){int bt=unqual(mt);if(bt!=TY_INT&&bt!=TY_UINT&&bt!=TY_BOOL&&bt!=TY_CHAR&&bt!=TY_UCHAR&&bt!=TY_SCHAR&&bt!=TY_SHORT&&bt!=TY_USHORT&&bt!=TY_LONG&&bt!=TY_ULONG)fail("invalid bit-field type");
                ms=sizeof_type(mt);int bits=ms*8;uint width=constint();if(width>(uint)(bt==TY_BOOL?1:bits)||(!width&&*s))fail("invalid bit-field width");
                if(kind==K_STRUCT){if(!width||bitend%bits+(int)width>bits)bitend=alignup(bitend,bits);if(bitend>DATA_MAX*8-(int)width)fail("aggregate too large");off=bitend/bits*ms;int shift=bitend%bits;bitend+=width;size=(bitend+7)/8;if(!*s)continue;mt=bitfieldtype(mt,width,shift);}
                else{off=0;if(!width)continue;if((int)((width+7)/8)>size)size=(width+7)/8;if(!*s)continue;mt=bitfieldtype(mt,width,0);}
            }else{
                if(types[mt].kind==K_ARRAY&&!types[mt].complete){if(kind!=K_STRUCT||!fields)fail("invalid flexible array member");flex=1;ms=0;}else ms=sizeof_type(mt);
                off=kind==K_STRUCT?alignup(size,ma):0;if(off>DATA_MAX-ms)fail("aggregate too large");if(off+ms>size)size=off+ms;bitend=size*8;
            }
            if(nmembers==MEMBERS)fail("member limit");for(int i=0;i<nmembers;i++)if(members[i].owner==t&&eq(members[i].name,s))fail("duplicate member");
            members[nmembers]=(struct member){.owner=t,.type=mt,.offset=off};copyname(members[nmembers++].name,s);fields++;if(ma>a)a=ma;
        }while(accept(','));need(';');
    }need('}');if(!fields)fail("empty aggregate");types[t].size=alignup(size,a);types[t].align=a;types[t].complete=1;completevariants(t);return t;
}
static int decltype_impl(void);
static int decltype(void){enter();int t=decltype_impl();leave();return t;}
static int decltype_impl(void){
    int q=quals(),t=0;if(keyword("struct"))t=tagtype(K_STRUCT);else if(keyword("union"))t=tagtype(K_UNION);else if(keyword("enum"))t=tagtype(K_ENUM);else {t=aliaslookup();if(t)next();}if(t){q|=quals();return qualify(t,q);}
    int sign=0,width=0,base=0,seen=0;
    for(;;){q|=quals();if(word("signed")||word("unsigned")){if(sign)fail("duplicate signedness");sign=word("unsigned")?2:1;next();}
        else if(word("short")||word("long")){if(word("short")){if(width)fail("conflicting integer width");width=1;}else{if(width==1||width==3)fail("conflicting integer width");width=width==2?3:2;}next();}
        else if(word("int")||word("char")||word("void")||word("_Bool")||word("float")||word("double")){if(base)fail("duplicate base type");base=word("int")?1:word("char")?2:word("void")?3:word("_Bool")?4:word("float")?5:6;next();}
        else break;seen=1;}
    if(!seen)fail("expected type declaration");if(base==3){if(sign||width)fail("invalid void type");return qualify(TY_VOID,q);}
    if(base==4){if(sign||width)fail("invalid _Bool type");return qualify(TY_BOOL,q);}
    if(base==5||base==6){if(sign||width)fail("long double or invalid floating type unsupported");return qualify(base==5?TY_FLOAT:TY_DOUBLE,q);}
    if(base==2){if(width)fail("invalid char type");return qualify(sign==2?TY_UCHAR:sign==1?TY_SCHAR:TY_CHAR,q);}
    return qualify(width==3?(sign==2?TY_ULLONG:TY_LLONG):width==1?(sign==2?TY_USHORT:TY_SHORT):width==2?(sign==2?TY_ULONG:TY_LONG):sign==2?TY_UINT:TY_INT,q);
}

enum { D_PTR=1,D_ARRAY,D_FUNC };
struct dnode {int kind,n,variadic,params[ARG_MAX];char names[ARG_MAX][NAME_MAX+1];};
static struct dnode declnodes[96];static int ndecnodes;static int rawparams[ARG_MAX];
static int dnew(int k,int *ops,int *n){if(ndecnodes==96||*n==32)fail("declarator nesting limit");int i=ndecnodes++;declnodes[i].kind=k;declnodes[i].n=declnodes[i].variadic=0;ops[(*n)++]=i;return i;}
static void declops(char*s,int abstract,int*ops,int*n){
    enter();int np=0,pq[32];while(accept('*')){if(np==32)fail("pointer nesting limit");pq[np++]=quals();}
    if(tok=='('){int save=pos,b=begin,en=end,nt=numtype;wideuint v=value;next();if(abstract&&(typeword()||tok==')')){pos=save;begin=b;end=en;tok='(';value=v;numtype=nt;*s=0;}else{declops(s,abstract,ops,n);need(')');}}
    else if(tok==ID)name(s);else if(!abstract)fail("expected declarator name");else *s=0;
    for(;;){if(accept('[')){int i=dnew(D_ARRAY,ops,n);int absent=tok==']';uint count=absent?0:constint();if((!absent&&!count)||count>ARRAY_MAX)fail("invalid array length");declnodes[i].n=count;need(']');}
        else if(accept('(')){int i=dnew(D_FUNC,ops,n);struct dnode*q=declnodes+i;int argc=0;if(tok==')')q->variadic=1;else do{if(accept(ELLIPSIS)){if(!argc)fail("variadic function requires named parameter type");q->variadic=1;break;}int b=decltype();if(b==TY_VOID&&argc==0&&tok==')')break;if(argc==ARG_MAX)fail("too many parameters");int pt=parse_decl(b,q->names[argc],1,0);if(types[pt].kind==K_ARRAY)pt=pointer(types[pt].base);if(types[pt].kind==K_FUNC)pt=pointer(pt);if(!scalar(pt)&&!(aggregate(pt)&&types[pt].complete))fail("unsupported parameter type");q->params[argc++]=pt;}while(accept(','));q->n=argc;need(')');}
        else break;}
    while(np--){int i=dnew(D_PTR,ops,n);declnodes[i].n=pq[np];}leave();
}
static int parse_decl(int base,char*s,int abstract,char (*names)[NAME_MAX+1]){
    int old=ndecnodes,ops[32],n=0;declops(s,abstract,ops,&n);int t=base;
    for(int i=n-1;i>=0;i--){struct dnode*q=declnodes+ops[i];if(q->kind==D_PTR)t=qualify(pointer(t),q->n);else if(q->kind==D_ARRAY)t=arraytype(t,q->n);else t=functiontype(t,q->n,q->params,q->variadic);}
    if(names&&types[t].kind==K_FUNC){for(int i=0;i<types[t].count;i++){names[i][0]=0;rawparams[i]=typeparams[t][i];}if(n&&declnodes[ops[0]].kind==D_FUNC){struct dnode*q=declnodes+ops[0];for(int i=0;i<q->n;i++){copyname(names[i],q->names[i]);rawparams[i]=q->params[i];}}}
    ndecnodes=old;return t;
}
static int declarator(int base,char*s,int abstract){return parse_decl(base,s,abstract,0);}
static void addvar(const char*s,int offset,int t){if(variables==VAR_MAX||findlocal(s)>=scopebase||aliasname(s))fail("duplicate variable or variable limit");copyname(var[variables].name,s);var[variables].offset=offset;var[variables].type=t;var[variables++].static_index=-1;}
static void addrvar(int v){if(v>=VAR_MAX||var[v].static_index>=0){byte(0xb8);absref(R_GLOBAL,v>=VAR_MAX?v-VAR_MAX:var[v].static_index);}else{byte(0x8d);byte(0x85);dword(var[v].offset);}}
static int expr(void), assign(void), commaexpr(void), unary(void),postfix_tail(int);
static void initializer(int,int,int),localzero(int,int);
static uint bitmask(int t){int n=types[t].count;return n==32?0xffffffffu:(1u<<n)-1;}
static void shiftreg(int op,int n){if(n){imm(1,n);byte(0xd3);byte(op);}}
static void narrow(int t){if(bitfield(t)){if(types[t].base==TY_BOOL){test();boolean(0x95);}else{int n=32-types[t].count;shiftreg(0xe0,n);shiftreg(types[t].uns?0xe8:0xf8,n);}return;}if(unqual(t)==TY_BOOL){test();boolean(0x95);return;}int size=types[t].size;if(size==1||size==2){byte(0x0f);byte(size==1?(types[t].uns?0xb6:0xbe):(types[t].uns?0xb7:0xbf));byte(0xc0);}}
static void extend(int t){if(!twoword(t)){if(types[t].uns||ptr(t)||floating(t)){byte(0x31);byte(0xd2);}else byte(0x99);}}
static void testval(int t){if(floating(t)){byte(0x81);byte(twoword(t)?0xe2:0xe0);dword(0x7fffffffu);}if(twoword(t)){byte(0x09);byte(0xd0);}test();}
static void pushvalue(int t){extend(t);byte(0x52);byte(0x50);}
static void stackop(int op,int group,int off){byte(op);byte(0x84|(group<<3));byte(0x24);dword(off);}
static void pushimm(uint x){byte(0x68);dword(x);}
static void xconstant(uint hi,int op){pushimm(hi);pushimm(0);stackop(0xdc,op,0);byte(0x83);byte(0xc4);byte(8);}
static void xload(int t,int off){if(floating(t)){stackop(twoword(t)?0xdd:0xd9,0,off);return;}
    stackop(0xdf,5,off);
    if(wide(t)&&types[t].uns){stackop(0x81,7,off+4);dword(0);int skip=jump(0x89);xconstant(0x43f00000u,0);patch(skip,ip);}}
static void xstore(int t,int off){stackop(twoword(t)?0xdd:0xd9,3,off);}
static void xconvert(int dst,int src){
    pushvalue(src);xload(src,0);
    if(floating(dst)){xstore(dst,0);byte(0x58);byte(0x5a);return;}
    int adjust=wide(dst)&&types[dst].uns;
    if(adjust){imm(1,0);stackop(0x81,7,twoword(src)?4:0);dword(twoword(src)?0x43e00000u:0x5f000000u);int skip=jump(0x82);stackop(0x81,7,twoword(src)?4:0);dword(0x80000000u);int negative=jump(0x83);xconstant(0x43e00000u,4);imm(1,1);patch(skip,ip);patch(negative,ip);}

    byte(0x83);byte(0xec);byte(8);stackop(0xd9,7,0);byte(0x0f);stackop(0xb7,0,0);
    byte(0x81);byte(0xc8);dword(0xc00);byte(0x66);stackop(0x89,0,2);stackop(0xd9,5,2);stackop(0xdf,7,8);stackop(0xd9,5,0);
    byte(0x83);byte(0xc4);byte(8);byte(0x58);byte(0x5a);
    if(adjust){byte(0x85);byte(0xc9);int skip=jump(0x84);byte(0x81);byte(0xca);dword(0x80000000u);patch(skip,ip);}narrow(dst);
}
static void convert(int dst,int src){if(unqual(dst)==TY_BOOL||(bitfield(dst)&&types[dst].base==TY_BOOL)){testval(src);boolean(0x95);return;}if(floating(dst)||floating(src)){if(!numeric(dst)||!numeric(src))fail("invalid pointer/floating conversion");if(unqual(dst)!=unqual(src))xconvert(dst,src);return;}if(wide(dst)){extend(src);return;}narrow(dst);}
static int rval(int e){int t=TYPE(e);if(types[t].kind==K_ARRAY)return ET(pointer(types[t].base));if(types[t].kind==K_FUNC)return ET(pointer(t));if(e&(LV|RVADDR)){if(!scalar(t))fail("scalar value required");if(bitfield(t)){int z=types[t].size;if(z==4){byte(0x8b);byte(0x00);}else{byte(0x0f);byte(z==1?0xb6:0xb7);byte(0x00);}shiftreg(0xe8,types[t].bitoff);if(types[t].base==TY_BOOL){byte(0x81);byte(0xe0);dword(1);}else narrow(t);return ET(promote(t));}int z=sizeof_type(t);if(z==8){byte(0x8b);byte(0x50);byte(4);byte(0x8b);byte(0x00);}else if(z==4){byte(0x8b);byte(0x00);}else{byte(0x0f);byte(z==1?(types[t].uns?0xb6:0xbe):(types[t].uns?0xb7:0xbf));byte(0x00);}}return ET(unqual(t))|(e&ZERO);}
static int val(int e){e=rval(e);if(!scalar(TYPE(e)))fail("scalar value required");return e;}
static void store(int t){narrow(t);byte(0x59);if(bitfield(t)){
    uint mask=bitmask(t);int off=types[t].bitoff,z=types[t].size;

    byte(0x52);byte(0x53);byte(0x51);byte(0x89);byte(0xc2);
    byte(0x81);byte(0xe0);dword(mask);shiftreg(0xe0,off);byte(0x59);
    if(z==4){byte(0x8b);byte(0x19);}else{byte(0x0f);byte(z==1?0xb6:0xb7);byte(0x19);}
    byte(0x81);byte(0xe3);dword(~(mask<<off));byte(0x09);byte(0xc3);
    if(z==2)byte(0x66);byte(z==1?0x88:0x89);byte(0x19);
    byte(0x89);byte(0xd0);byte(0x5b);byte(0x5a);return;}
    if(twoword(t)){byte(0x89);byte(0x01);byte(0x89);byte(0x51);byte(4);return;}if(types[t].size==2)byte(0x66);byte(types[t].size==1?0x88:0x89);byte(0x01);}
static void copyaggregate(int t){
    byte(0x59);byte(0x56);byte(0x57);byte(0x89);byte(0xc6);byte(0x89);byte(0xcf);byte(0x89);byte(0xc8);imm(1,sizeof_type(t));byte(0xfc);byte(0xf3);byte(0xa4);byte(0x5f);byte(0x5e);
}
static void addimm(int n){if(n){byte(0x05);dword(n);}}
static void scale(int n){if(n!=1){byte(0x69);byte(0xc0);dword(n);}}
static int membertype(int t){if(!aggregate(t)||!types[t].complete)fail("member requires complete aggregate");int q=types[t].qual;t=unqual(t);char s[NAME_MAX+1];name(s);for(int i=0;i<nmembers;i++)if(members[i].owner==t&&eq(s,members[i].name)){addimm(members[i].offset);return qualify(members[i].type,q);}fail("unknown member");return 0;}
static void puts_code(void){
    if(tok!=STR)fail("puts requires a string literal");int j=jump(0),p=ip;
    int stopped=0;do{for(int i=begin+1;i<end-1;i++){int c=stringbyte(&i);if(!c)stopped=1;if(!stopped)byte(c);}next();}while(tok==STR);byte('\n');int n=ip-p;patch(j,ip);need(')');
    imm(3,1);byte(0xb9);absref(R_CODE,p);imm(2,n);int again=ip;imm(0,WRITE);trap();test();int bad=jump(0x8e);byte(0x01);byte(0xc1);byte(0x29);byte(0xc2);patch(jump(0x85),again);imm(0,0);int done=jump(0);patch(bad,ip);imm(0,0xffffffffu);patch(done,ip);
}


static int tempslot(int t){int z=sizeof_type(t);locals=alignup(locals+z,types[t].align);if(locals>LOCAL_MAX*4)fail("local stack limit");return -locals;}
static void stackaddr(int off){byte(0x8d);byte(0x84);byte(0x24);dword(off);}
static void stackput(int off){byte(0x89);byte(0x84);byte(0x24);dword(off);}
static void frameaddr(int off){byte(0x8d);byte(0x85);dword(off);}
static int argbytes(int t){return aggregate(t)?alignup(sizeof_type(t),4):twoword(t)?8:4;}
static void stackaggregate(int off,int t){
    byte(0x56);byte(0x57);byte(0x89);byte(0xc6);
    byte(0x8d);byte(0xbc);byte(0x24);dword(off+8);
    imm(1,sizeof_type(t));byte(0xfc);byte(0xf3);byte(0xa4);

    int padding=argbytes(t)-sizeof_type(t);if(padding){imm(0,0);imm(1,padding);byte(0xf3);byte(0xaa);}
    byte(0x5f);byte(0x5e);
}
static int arguments(int t,int f,int indirect){
    int ret=types[t].base,argc=types[t].count,variadic=types[t].variadic,n=0,total=0;
    byte(0x81);byte(0xec);int alloc=ip;dword(0);
    int temp=0;if(aggregate(ret)){temp=tempslot(ret);frameaddr(temp);stackput(0);total=4;}
    if(tok!=')')do{
        if(n>=ARG_MAX||(!variadic&&n>=argc))fail("too many arguments");
        int e=assign(),at=n<argc?typeparams[t][n]:TYPE(e);
        if(n>=argc){e=val(e);at=unqual(TYPE(e))==TY_FLOAT?TY_DOUBLE:promote(TYPE(e));if(!scalar(at))fail("unsupported variadic argument");}
        else if(!aggregate(at))e=val(e);
        compatible(at,e);int z=argbytes(at);if(z>4096-total)fail("argument storage limit");
        if(aggregate(at))stackaggregate(total,at);else{convert(at,TYPE(e));stackput(total);if(twoword(at)){byte(0x89);byte(0x94);byte(0x24);dword(total+4);}}total+=z;n++;
    }while(accept(','));
    need(')');if(n<argc||(!variadic&&n!=argc))fail("wrong number of arguments");set32(alloc,total);
    if(indirect){byte(0x8b);byte(0x84);byte(0x24);dword(total);byte(0xff);byte(0xd0);}else callfn(f);
    if(total||indirect){byte(0x81);byte(0xc4);dword(total+4*indirect);}
    if(temp){frameaddr(temp);return ET(ret)|RVADDR;}return ET(ret);
}
static int primary(void){
    if(tok==NUM){int e=ET(numtype)|(!value&&integer_type(numtype)?ZERO:0);imm(0,(uint)value);if(twoword(numtype))imm(2,(uint)(value>>32));next();return e;}
    if(tok==STR){int j=jump(0),p=ip,n=0;do{for(int i=begin+1;i<end-1;i++){int c=stringbyte(&i);byte(c);n++;}next();}while(tok==STR);byte(0);patch(j,ip);byte(0xb8);absref(R_CODE,p);return ET(arraytype(TY_CHAR,n+1))|LV;}
    if(accept('(')){int e=commaexpr();need(')');return e;}
    char s[NAME_MAX+1];name(s);
    if(tok!='('||findvar(s)>=0){int v=findvar(s);if(v>=0){addrvar(v);return ET(var[v].type)|LV;}int f=findfn(s);if(f>=0){byte(0xb8);absref(R_FNADDR,f);return ET(fn[f].ftype);}uint n;if(constlookup(s,&n)){imm(0,n);return ET(TY_INT)|(n?0:ZERO);}fail("unknown variable");}
    need('(');



    if(eq(s,"__mx_setjmp_save")){
        int t=TYPE(val(assign()));if(!ptr(t))fail("setjmp requires buffer pointer");need(')');
        byte(0x8d);byte(0x4d);byte(8);
        byte(0x89);byte(0x08);
        byte(0x8b);byte(0x4d);byte(0);byte(0x89);byte(0x48);byte(4);
        byte(0x89);byte(0x58);byte(8);byte(0x89);byte(0x70);byte(12);
        byte(0x89);byte(0x78);byte(16);
        byte(0x8b);byte(0x4d);byte(4);byte(0x89);byte(0x48);byte(20);
        imm(0,0);return ET(TY_INT);
    }
    if(eq(s,"__mx_longjmp_restore")){
        int t=TYPE(val(assign()));if(!ptr(t))fail("longjmp requires buffer pointer");byte(0x50);need(',');
        t=TYPE(val(assign()));if(!integer_type(t))fail("longjmp requires integer");convert(TY_INT,t);need(')');byte(0x59);
        test();int nonzero=jump(0x85);imm(0,1);patch(nonzero,ip);
        byte(0x8b);byte(0x59);byte(8);byte(0x8b);byte(0x71);byte(12);
        byte(0x8b);byte(0x79);byte(16);byte(0x8b);byte(0x69);byte(4);
        byte(0x8b);byte(0x51);byte(20);byte(0x8b);byte(0x21);
        byte(0x52);byte(0xc3);return ET(TY_VOID);
    }
    if(eq(s,"__mx_syscall")){
        byte(0x53);
        for(int i=0;i<4;i++){int t=TYPE(val(assign()));if(!integer_type(t)&&!ptr(t))fail("syscall requires word arguments");if(twoword(t))fail("syscall argument too wide");byte(0x50);if(i<3)need(',');}
        need(')');byte(0x5a);byte(0x59);byte(0x5b);byte(0x58);trap();byte(0x5b);return ET(TY_INT);
    }if(findfn(s)<0&&eq(s,"puts")){byte(0x53);puts_code();byte(0x5b);return ET(TY_INT);}
    if(findfn(s)<0&&eq(s,"putchar")){byte(0x53);if(!integer_type(TYPE(val(assign()))))fail("putchar requires integer");need(')');byte(0x50);byte(0x89);byte(0xe1);imm(0,WRITE);imm(3,1);imm(2,1);trap();byte(0x59);byte(0x83);byte(0xf8);byte(1);int bad=jump(0x85);byte(0x0f);byte(0xb6);byte(0xc1);int done=jump(0);patch(bad,ip);imm(0,0xffffffffu);patch(done,ip);byte(0x5b);return ET(TY_INT);}
    int f=findfn(s);if(f<0)fail("function must be declared before use");return arguments(fn[f].ftype,f,0);
}
static const uchar widecode[]={
    0x55,0x89,0xe5,0x81,0xec,0x48,0x00,0x00,0x00,0x8d,0x85,0xfc,0xff,0xff,0xff,0x50,
    0xb8,0x00,0x00,0x00,0x00,0x59,0x89,0x01,0x8d,0x85,0xf8,0xff,0xff,0xff,0x50,0xb8,
    0x00,0x00,0x00,0x00,0x59,0x89,0x01,0x8d,0x85,0x0c,0x00,0x00,0x00,0x8b,0x00,0x50,
    0xb8,0x01,0x00,0x00,0x00,0x59,0x39,0xc1,0x0f,0x94,0xc0,0x0f,0xb6,0xc0,0x85,0xc0,
    0x0f,0x84,0x5f,0x00,0x00,0x00,0x8d,0x85,0xfc,0xff,0xff,0xff,0x50,0x8d,0x85,0x1c,
    0x00,0x00,0x00,0x8b,0x00,0x50,0x8d,0x85,0x14,0x00,0x00,0x00,0x8b,0x00,0x59,0x01,
    0xc8,0x59,0x89,0x01,0x8d,0x85,0xf8,0xff,0xff,0xff,0x50,0x8d,0x85,0x20,0x00,0x00,
    0x00,0x8b,0x00,0x50,0x8d,0x85,0x18,0x00,0x00,0x00,0x8b,0x00,0x59,0x01,0xc8,0x50,
    0x8d,0x85,0xfc,0xff,0xff,0xff,0x8b,0x00,0x50,0x8d,0x85,0x1c,0x00,0x00,0x00,0x8b,
    0x00,0x59,0x39,0xc1,0x0f,0x92,0xc0,0x0f,0xb6,0xc0,0x59,0x01,0xc8,0x59,0x89,0x01,
    0xe9,0x39,0x0f,0x00,0x00,0x8d,0x85,0x0c,0x00,0x00,0x00,0x8b,0x00,0x50,0xb8,0x02,
    0x00,0x00,0x00,0x59,0x39,0xc1,0x0f,0x94,0xc0,0x0f,0xb6,0xc0,0x85,0xc0,0x0f,0x84,
    0x65,0x00,0x00,0x00,0x8d,0x85,0xfc,0xff,0xff,0xff,0x50,0x8d,0x85,0x1c,0x00,0x00,
    0x00,0x8b,0x00,0x50,0x8d,0x85,0x14,0x00,0x00,0x00,0x8b,0x00,0x59,0x29,0xc1,0x89,
    0xc8,0x59,0x89,0x01,0x8d,0x85,0xf8,0xff,0xff,0xff,0x50,0x8d,0x85,0x20,0x00,0x00,
    0x00,0x8b,0x00,0x50,0x8d,0x85,0x18,0x00,0x00,0x00,0x8b,0x00,0x59,0x29,0xc1,0x89,
    0xc8,0x50,0x8d,0x85,0x1c,0x00,0x00,0x00,0x8b,0x00,0x50,0x8d,0x85,0x14,0x00,0x00,
    0x00,0x8b,0x00,0x59,0x39,0xc1,0x0f,0x92,0xc0,0x0f,0xb6,0xc0,0x59,0x29,0xc1,0x89,
    0xc8,0x59,0x89,0x01,0xe9,0xb5,0x0e,0x00,0x00,0x8d,0x85,0x0c,0x00,0x00,0x00,0x8b,
    0x00,0x50,0xb8,0x03,0x00,0x00,0x00,0x59,0x39,0xc1,0x0f,0x94,0xc0,0x0f,0xb6,0xc0,
    0x85,0xc0,0x0f,0x84,0x45,0x01,0x00,0x00,0x8d,0x85,0x14,0x00,0x00,0x00,0x8b,0x00,
    0x85,0xc0,0x0f,0x85,0x15,0x00,0x00,0x00,0x8d,0x85,0x18,0x00,0x00,0x00,0x8b,0x00,
    0x85,0xc0,0x0f,0x95,0xc0,0x0f,0xb6,0xc0,0xe9,0x05,0x00,0x00,0x00,0xb8,0x01,0x00,
    0x00,0x00,0x85,0xc0,0x0f,0x84,0x0e,0x01,0x00,0x00,0x8d,0x85,0x14,0x00,0x00,0x00,
    0x8b,0x00,0x50,0xb8,0x01,0x00,0x00,0x00,0x59,0x21,0xc8,0x85,0xc0,0x0f,0x84,0x60,
    0x00,0x00,0x00,0x8d,0x85,0xf4,0xff,0xff,0xff,0x50,0x8d,0x85,0xfc,0xff,0xff,0xff,
    0x8b,0x00,0x59,0x89,0x01,0x8d,0x85,0xfc,0xff,0xff,0xff,0x50,0x8b,0x00,0x50,0x8d,
    0x85,0x1c,0x00,0x00,0x00,0x8b,0x00,0x59,0x01,0xc8,0x59,0x89,0x01,0x8d,0x85,0xf8,
    0xff,0xff,0xff,0x50,0x8b,0x00,0x50,0x8d,0x85,0x20,0x00,0x00,0x00,0x8b,0x00,0x50,
    0x8d,0x85,0xfc,0xff,0xff,0xff,0x8b,0x00,0x50,0x8d,0x85,0xf4,0xff,0xff,0xff,0x8b,
    0x00,0x59,0x39,0xc1,0x0f,0x92,0xc0,0x0f,0xb6,0xc0,0x59,0x01,0xc8,0x59,0x01,0xc8,
    0x59,0x89,0x01,0x8d,0x85,0x14,0x00,0x00,0x00,0x50,0x8d,0x85,0x14,0x00,0x00,0x00,
    0x8b,0x00,0x50,0xb8,0x01,0x00,0x00,0x00,0x59,0x91,0xd3,0xe8,0x50,0x8d,0x85,0x18,
    0x00,0x00,0x00,0x8b,0x00,0x50,0xb8,0x1f,0x00,0x00,0x00,0x59,0x91,0xd3,0xe0,0x59,
    0x09,0xc8,0x59,0x89,0x01,0x8d,0x85,0x18,0x00,0x00,0x00,0x50,0x8b,0x00,0x50,0xb8,
    0x01,0x00,0x00,0x00,0x59,0x91,0xd3,0xe8,0x59,0x89,0x01,0x8d,0x85,0x20,0x00,0x00,
    0x00,0x50,0x8d,0x85,0x20,0x00,0x00,0x00,0x8b,0x00,0x50,0xb8,0x01,0x00,0x00,0x00,
    0x59,0x91,0xd3,0xe0,0x50,0x8d,0x85,0x1c,0x00,0x00,0x00,0x8b,0x00,0x50,0xb8,0x1f,
    0x00,0x00,0x00,0x59,0x91,0xd3,0xe8,0x59,0x09,0xc8,0x59,0x89,0x01,0x8d,0x85,0x1c,
    0x00,0x00,0x00,0x50,0x8b,0x00,0x50,0xb8,0x01,0x00,0x00,0x00,0x59,0x91,0xd3,0xe0,
    0x59,0x89,0x01,0xe9,0xc0,0xfe,0xff,0xff,0xe9,0x51,0x0d,0x00,0x00,0x8d,0x85,0x0c,
    0x00,0x00,0x00,0x8b,0x00,0x50,0xb8,0x04,0x00,0x00,0x00,0x59,0x39,0xc1,0x0f,0x94,
    0xc0,0x0f,0xb6,0xc0,0x85,0xc0,0x0f,0x85,0x24,0x00,0x00,0x00,0x8d,0x85,0x0c,0x00,
    0x00,0x00,0x8b,0x00,0x50,0xb8,0x05,0x00,0x00,0x00,0x59,0x39,0xc1,0x0f,0x94,0xc0,
    0x0f,0xb6,0xc0,0x85,0xc0,0x0f,0x95,0xc0,0x0f,0xb6,0xc0,0xe9,0x05,0x00,0x00,0x00,
    0xb8,0x01,0x00,0x00,0x00,0x85,0xc0,0x0f,0x84,0xd2,0x05,0x00,0x00,0x8d,0x85,0xf0,
    0xff,0xff,0xff,0x50,0xb8,0x00,0x00,0x00,0x00,0x59,0x89,0x01,0x8d,0x85,0xec,0xff,
    0xff,0xff,0x50,0xb8,0x00,0x00,0x00,0x00,0x59,0x89,0x01,0x8d,0x85,0xe8,0xff,0xff,
    0xff,0x50,0xb8,0x00,0x00,0x00,0x00,0x59,0x89,0x01,0x8d,0x85,0xe4,0xff,0xff,0xff,
    0x50,0xb8,0x00,0x00,0x00,0x00,0x59,0x89,0x01,0x8d,0x85,0xe0,0xff,0xff,0xff,0x50,
    0x8d,0x85,0x10,0x00,0x00,0x00,0x8b,0x00,0x85,0xc0,0x0f,0x94,0xc0,0x0f,0xb6,0xc0,
    0x85,0xc0,0x0f,0x84,0x1f,0x00,0x00,0x00,0x8d,0x85,0x20,0x00,0x00,0x00,0x8b,0x00,
    0x50,0xb8,0x1f,0x00,0x00,0x00,0x59,0x91,0xd3,0xe8,0x85,0xc0,0x0f,0x95,0xc0,0x0f,
    0xb6,0xc0,0xe9,0x05,0x00,0x00,0x00,0xb8,0x00,0x00,0x00,0x00,0x59,0x89,0x01,0x8d,
    0x85,0xdc,0xff,0xff,0xff,0x50,0x8d,0x85,0x10,0x00,0x00,0x00,0x8b,0x00,0x85,0xc0,
    0x0f,0x94,0xc0,0x0f,0xb6,0xc0,0x85,0xc0,0x0f,0x84,0x1f,0x00,0x00,0x00,0x8d,0x85,
    0x18,0x00,0x00,0x00,0x8b,0x00,0x50,0xb8,0x1f,0x00,0x00,0x00,0x59,0x91,0xd3,0xe8,
    0x85,0xc0,0x0f,0x95,0xc0,0x0f,0xb6,0xc0,0xe9,0x05,0x00,0x00,0x00,0xb8,0x00,0x00,
    0x00,0x00,0x59,0x89,0x01,0x8d,0x85,0xe0,0xff,0xff,0xff,0x8b,0x00,0x85,0xc0,0x0f,
    0x84,0x4c,0x00,0x00,0x00,0x8d,0x85,0x1c,0x00,0x00,0x00,0x50,0xb8,0x00,0x00,0x00,
    0x00,0x50,0x8d,0x85,0x1c,0x00,0x00,0x00,0x8b,0x00,0x59,0x29,0xc1,0x89,0xc8,0x59,
    0x89,0x01,0x8d,0x85,0x20,0x00,0x00,0x00,0x50,0x8d,0x85,0x20,0x00,0x00,0x00,0x8b,
    0x00,0xf7,0xd0,0x50,0x8d,0x85,0x1c,0x00,0x00,0x00,0x8b,0x00,0x50,0xb8,0x00,0x00,
    0x00,0x00,0x59,0x39,0xc1,0x0f,0x94,0xc0,0x0f,0xb6,0xc0,0x59,0x01,0xc8,0x59,0x89,
    0x01,0x8d,0x85,0xdc,0xff,0xff,0xff,0x8b,0x00,0x85,0xc0,0x0f,0x84,0x4c,0x00,0x00,
    0x00,0x8d,0x85,0x14,0x00,0x00,0x00,0x50,0xb8,0x00,0x00,0x00,0x00,0x50,0x8d,0x85,
    0x14,0x00,0x00,0x00,0x8b,0x00,0x59,0x29,0xc1,0x89,0xc8,0x59,0x89,0x01,0x8d,0x85,
    0x18,0x00,0x00,0x00,0x50,0x8d,0x85,0x18,0x00,0x00,0x00,0x8b,0x00,0xf7,0xd0,0x50,
    0x8d,0x85,0x14,0x00,0x00,0x00,0x8b,0x00,0x50,0xb8,0x00,0x00,0x00,0x00,0x59,0x39,
    0xc1,0x0f,0x94,0xc0,0x0f,0xb6,0xc0,0x59,0x01,0xc8,0x59,0x89,0x01,0x8d,0x85,0x14,
    0x00,0x00,0x00,0x8b,0x00,0x85,0xc0,0x0f,0x85,0x15,0x00,0x00,0x00,0x8d,0x85,0x18,
    0x00,0x00,0x00,0x8b,0x00,0x85,0xc0,0x0f,0x95,0xc0,0x0f,0xb6,0xc0,0xe9,0x05,0x00,
    0x00,0x00,0xb8,0x01,0x00,0x00,0x00,0x85,0xc0,0x0f,0x94,0xc0,0x0f,0xb6,0xc0,0x85,
    0xc0,0x0f,0x84,0x56,0x00,0x00,0x00,0x8d,0x85,0x08,0x00,0x00,0x00,0x8b,0x00,0x50,
    0xb8,0x00,0x00,0x00,0x00,0x69,0xc0,0x04,0x00,0x00,0x00,0x59,0x01,0xc8,0x50,0xb8,
    0x01,0x00,0x00,0x00,0x50,0x8d,0x85,0x14,0x00,0x00,0x00,0x8b,0x00,0x59,0x91,0x31,
    0xd2,0xf7,0xf1,0x59,0x89,0x01,0x8d,0x85,0x08,0x00,0x00,0x00,0x8b,0x00,0x50,0xb8,
    0x01,0x00,0x00,0x00,0x69,0xc0,0x04,0x00,0x00,0x00,0x59,0x01,0xc8,0x50,0xb8,0x00,
    0x00,0x00,0x00,0x59,0x89,0x01,0xb8,0x00,0x00,0x00,0x00,0xc9,0xc3,0x8d,0x85,0xd8,
    0xff,0xff,0xff,0x50,0xb8,0x00,0x00,0x00,0x00,0x59,0x89,0x01,0x8d,0x85,0xd8,0xff,
    0xff,0xff,0x8b,0x00,0x50,0xb8,0x40,0x00,0x00,0x00,0x59,0x39,0xc1,0x0f,0x9c,0xc0,
    0x0f,0xb6,0xc0,0x85,0xc0,0x0f,0x84,0x59,0x02,0x00,0x00,0xe9,0x1a,0x00,0x00,0x00,
    0x8d,0x85,0xd8,0xff,0xff,0xff,0x50,0x8b,0x00,0x89,0xc2,0x05,0x01,0x00,0x00,0x00,
    0x59,0x89,0x01,0x89,0xd0,0xe9,0xc2,0xff,0xff,0xff,0x8d,0x85,0xd4,0xff,0xff,0xff,
    0x50,0x8d,0x85,0xe4,0xff,0xff,0xff,0x8b,0x00,0x50,0xb8,0x1f,0x00,0x00,0x00,0x59,
    0x91,0xd3,0xe8,0x59,0x89,0x01,0x8d,0x85,0xe4,0xff,0xff,0xff,0x50,0x8d,0x85,0xe4,
    0xff,0xff,0xff,0x8b,0x00,0x50,0xb8,0x01,0x00,0x00,0x00,0x59,0x91,0xd3,0xe0,0x50,
    0x8d,0x85,0xe8,0xff,0xff,0xff,0x8b,0x00,0x50,0xb8,0x1f,0x00,0x00,0x00,0x59,0x91,
    0xd3,0xe8,0x59,0x09,0xc8,0x59,0x89,0x01,0x8d,0x85,0xe8,0xff,0xff,0xff,0x50,0x8d,
    0x85,0xe8,0xff,0xff,0xff,0x8b,0x00,0x50,0xb8,0x01,0x00,0x00,0x00,0x59,0x91,0xd3,
    0xe0,0x50,0x8d,0x85,0x20,0x00,0x00,0x00,0x8b,0x00,0x50,0xb8,0x1f,0x00,0x00,0x00,
    0x59,0x91,0xd3,0xe8,0x59,0x09,0xc8,0x59,0x89,0x01,0x8d,0x85,0x20,0x00,0x00,0x00,
    0x50,0x8d,0x85,0x20,0x00,0x00,0x00,0x8b,0x00,0x50,0xb8,0x01,0x00,0x00,0x00,0x59,
    0x91,0xd3,0xe0,0x50,0x8d,0x85,0x1c,0x00,0x00,0x00,0x8b,0x00,0x50,0xb8,0x1f,0x00,
    0x00,0x00,0x59,0x91,0xd3,0xe8,0x59,0x09,0xc8,0x59,0x89,0x01,0x8d,0x85,0x1c,0x00,
    0x00,0x00,0x50,0x8b,0x00,0x50,0xb8,0x01,0x00,0x00,0x00,0x59,0x91,0xd3,0xe0,0x59,
    0x89,0x01,0x8d,0x85,0xec,0xff,0xff,0xff,0x50,0x8d,0x85,0xec,0xff,0xff,0xff,0x8b,
    0x00,0x50,0xb8,0x01,0x00,0x00,0x00,0x59,0x91,0xd3,0xe0,0x50,0x8d,0x85,0xf0,0xff,
    0xff,0xff,0x8b,0x00,0x50,0xb8,0x1f,0x00,0x00,0x00,0x59,0x91,0xd3,0xe8,0x59,0x09,
    0xc8,0x59,0x89,0x01,0x8d,0x85,0xf0,0xff,0xff,0xff,0x50,0x8b,0x00,0x50,0xb8,0x01,
    0x00,0x00,0x00,0x59,0x91,0xd3,0xe0,0x59,0x89,0x01,0x8d,0x85,0xd4,0xff,0xff,0xff,
    0x8b,0x00,0x85,0xc0,0x0f,0x85,0x27,0x00,0x00,0x00,0x8d,0x85,0xe4,0xff,0xff,0xff,
    0x8b,0x00,0x50,0x8d,0x85,0x18,0x00,0x00,0x00,0x8b,0x00,0x59,0x39,0xc1,0x0f,0x97,
    0xc0,0x0f,0xb6,0xc0,0x85,0xc0,0x0f,0x95,0xc0,0x0f,0xb6,0xc0,0xe9,0x05,0x00,0x00,
    0x00,0xb8,0x01,0x00,0x00,0x00,0x85,0xc0,0x0f,0x85,0x5b,0x00,0x00,0x00,0x8d,0x85,
    0xe4,0xff,0xff,0xff,0x8b,0x00,0x50,0x8d,0x85,0x18,0x00,0x00,0x00,0x8b,0x00,0x59,
    0x39,0xc1,0x0f,0x94,0xc0,0x0f,0xb6,0xc0,0x85,0xc0,0x0f,0x84,0x27,0x00,0x00,0x00,
    0x8d,0x85,0xe8,0xff,0xff,0xff,0x8b,0x00,0x50,0x8d,0x85,0x14,0x00,0x00,0x00,0x8b,
    0x00,0x59,0x39,0xc1,0x0f,0x93,0xc0,0x0f,0xb6,0xc0,0x85,0xc0,0x0f,0x95,0xc0,0x0f,
    0xb6,0xc0,0xe9,0x05,0x00,0x00,0x00,0xb8,0x00,0x00,0x00,0x00,0x85,0xc0,0x0f,0x95,
    0xc0,0x0f,0xb6,0xc0,0xe9,0x05,0x00,0x00,0x00,0xb8,0x01,0x00,0x00,0x00,0x85,0xc0,
    0x0f,0x84,0x79,0x00,0x00,0x00,0x8d,0x85,0xd0,0xff,0xff,0xff,0x50,0x8d,0x85,0xe8,
    0xff,0xff,0xff,0x8b,0x00,0x59,0x89,0x01,0x8d,0x85,0xe8,0xff,0xff,0xff,0x50,0x8b,
    0x00,0x50,0x8d,0x85,0x14,0x00,0x00,0x00,0x8b,0x00,0x59,0x29,0xc1,0x89,0xc8,0x59,
    0x89,0x01,0x8d,0x85,0xe4,0xff,0xff,0xff,0x50,0x8b,0x00,0x50,0x8d,0x85,0x18,0x00,
    0x00,0x00,0x8b,0x00,0x50,0x8d,0x85,0xd0,0xff,0xff,0xff,0x8b,0x00,0x50,0x8d,0x85,
    0x14,0x00,0x00,0x00,0x8b,0x00,0x59,0x39,0xc1,0x0f,0x92,0xc0,0x0f,0xb6,0xc0,0x59,
    0x01,0xc8,0x59,0x29,0xc1,0x89,0xc8,0x59,0x89,0x01,0x8d,0x85,0xf0,0xff,0xff,0xff,
    0x50,0x8b,0x00,0x50,0xb8,0x01,0x00,0x00,0x00,0x59,0x09,0xc8,0x59,0x89,0x01,0xe9,
    0xac,0xfd,0xff,0xff,0x8d,0x85,0x0c,0x00,0x00,0x00,0x8b,0x00,0x50,0xb8,0x04,0x00,
    0x00,0x00,0x59,0x39,0xc1,0x0f,0x94,0xc0,0x0f,0xb6,0xc0,0x85,0xc0,0x0f,0x84,0x97,
    0x00,0x00,0x00,0x8d,0x85,0xfc,0xff,0xff,0xff,0x50,0x8d,0x85,0xf0,0xff,0xff,0xff,
    0x8b,0x00,0x59,0x89,0x01,0x8d,0x85,0xf8,0xff,0xff,0xff,0x50,0x8d,0x85,0xec,0xff,
    0xff,0xff,0x8b,0x00,0x59,0x89,0x01,0x8d,0x85,0xe0,0xff,0xff,0xff,0x8b,0x00,0x50,
    0x8d,0x85,0xdc,0xff,0xff,0xff,0x8b,0x00,0x59,0x39,0xc1,0x0f,0x95,0xc0,0x0f,0xb6,
    0xc0,0x85,0xc0,0x0f,0x84,0x4c,0x00,0x00,0x00,0x8d,0x85,0xfc,0xff,0xff,0xff,0x50,
    0xb8,0x00,0x00,0x00,0x00,0x50,0x8d,0x85,0xfc,0xff,0xff,0xff,0x8b,0x00,0x59,0x29,
    0xc1,0x89,0xc8,0x59,0x89,0x01,0x8d,0x85,0xf8,0xff,0xff,0xff,0x50,0x8d,0x85,0xf8,
    0xff,0xff,0xff,0x8b,0x00,0xf7,0xd0,0x50,0x8d,0x85,0xfc,0xff,0xff,0xff,0x8b,0x00,
    0x50,0xb8,0x00,0x00,0x00,0x00,0x59,0x39,0xc1,0x0f,0x94,0xc0,0x0f,0xb6,0xc0,0x59,
    0x01,0xc8,0x59,0x89,0x01,0xe9,0x80,0x00,0x00,0x00,0x8d,0x85,0xfc,0xff,0xff,0xff,
    0x50,0x8d,0x85,0xe8,0xff,0xff,0xff,0x8b,0x00,0x59,0x89,0x01,0x8d,0x85,0xf8,0xff,
    0xff,0xff,0x50,0x8d,0x85,0xe4,0xff,0xff,0xff,0x8b,0x00,0x59,0x89,0x01,0x8d,0x85,
    0xe0,0xff,0xff,0xff,0x8b,0x00,0x85,0xc0,0x0f,0x84,0x4c,0x00,0x00,0x00,0x8d,0x85,
    0xfc,0xff,0xff,0xff,0x50,0xb8,0x00,0x00,0x00,0x00,0x50,0x8d,0x85,0xfc,0xff,0xff,
    0xff,0x8b,0x00,0x59,0x29,0xc1,0x89,0xc8,0x59,0x89,0x01,0x8d,0x85,0xf8,0xff,0xff,
    0xff,0x50,0x8d,0x85,0xf8,0xff,0xff,0xff,0x8b,0x00,0xf7,0xd0,0x50,0x8d,0x85,0xfc,
    0xff,0xff,0xff,0x8b,0x00,0x50,0xb8,0x00,0x00,0x00,0x00,0x59,0x39,0xc1,0x0f,0x94,
    0xc0,0x0f,0xb6,0xc0,0x59,0x01,0xc8,0x59,0x89,0x01,0xe9,0x2f,0x07,0x00,0x00,0x8d,
    0x85,0x0c,0x00,0x00,0x00,0x8b,0x00,0x50,0xb8,0x06,0x00,0x00,0x00,0x59,0x39,0xc1,
    0x0f,0x94,0xc0,0x0f,0xb6,0xc0,0x85,0xc0,0x0f,0x84,0x41,0x00,0x00,0x00,0x8d,0x85,
    0xfc,0xff,0xff,0xff,0x50,0x8d,0x85,0x1c,0x00,0x00,0x00,0x8b,0x00,0x50,0x8d,0x85,
    0x14,0x00,0x00,0x00,0x8b,0x00,0x59,0x21,0xc8,0x59,0x89,0x01,0x8d,0x85,0xf8,0xff,
    0xff,0xff,0x50,0x8d,0x85,0x20,0x00,0x00,0x00,0x8b,0x00,0x50,0x8d,0x85,0x18,0x00,
    0x00,0x00,0x8b,0x00,0x59,0x21,0xc8,0x59,0x89,0x01,0xe9,0xcf,0x06,0x00,0x00,0x8d,
    0x85,0x0c,0x00,0x00,0x00,0x8b,0x00,0x50,0xb8,0x07,0x00,0x00,0x00,0x59,0x39,0xc1,
    0x0f,0x94,0xc0,0x0f,0xb6,0xc0,0x85,0xc0,0x0f,0x84,0x41,0x00,0x00,0x00,0x8d,0x85,
    0xfc,0xff,0xff,0xff,0x50,0x8d,0x85,0x1c,0x00,0x00,0x00,0x8b,0x00,0x50,0x8d,0x85,
    0x14,0x00,0x00,0x00,0x8b,0x00,0x59,0x09,0xc8,0x59,0x89,0x01,0x8d,0x85,0xf8,0xff,
    0xff,0xff,0x50,0x8d,0x85,0x20,0x00,0x00,0x00,0x8b,0x00,0x50,0x8d,0x85,0x18,0x00,
    0x00,0x00,0x8b,0x00,0x59,0x09,0xc8,0x59,0x89,0x01,0xe9,0x6f,0x06,0x00,0x00,0x8d,
    0x85,0x0c,0x00,0x00,0x00,0x8b,0x00,0x50,0xb8,0x08,0x00,0x00,0x00,0x59,0x39,0xc1,
    0x0f,0x94,0xc0,0x0f,0xb6,0xc0,0x85,0xc0,0x0f,0x84,0x41,0x00,0x00,0x00,0x8d,0x85,
    0xfc,0xff,0xff,0xff,0x50,0x8d,0x85,0x1c,0x00,0x00,0x00,0x8b,0x00,0x50,0x8d,0x85,
    0x14,0x00,0x00,0x00,0x8b,0x00,0x59,0x31,0xc8,0x59,0x89,0x01,0x8d,0x85,0xf8,0xff,
    0xff,0xff,0x50,0x8d,0x85,0x20,0x00,0x00,0x00,0x8b,0x00,0x50,0x8d,0x85,0x18,0x00,
    0x00,0x00,0x8b,0x00,0x59,0x31,0xc8,0x59,0x89,0x01,0xe9,0x0f,0x06,0x00,0x00,0x8d,
    0x85,0x0c,0x00,0x00,0x00,0x8b,0x00,0x50,0xb8,0x09,0x00,0x00,0x00,0x59,0x39,0xc1,
    0x0f,0x94,0xc0,0x0f,0xb6,0xc0,0x85,0xc0,0x0f,0x85,0x24,0x00,0x00,0x00,0x8d,0x85,
    0x0c,0x00,0x00,0x00,0x8b,0x00,0x50,0xb8,0x0a,0x00,0x00,0x00,0x59,0x39,0xc1,0x0f,
    0x94,0xc0,0x0f,0xb6,0xc0,0x85,0xc0,0x0f,0x95,0xc0,0x0f,0xb6,0xc0,0xe9,0x05,0x00,
    0x00,0x00,0xb8,0x01,0x00,0x00,0x00,0x85,0xc0,0x0f,0x84,0xc8,0x02,0x00,0x00,0x8d,
    0x85,0xcc,0xff,0xff,0xff,0x50,0x8d,0x85,0x14,0x00,0x00,0x00,0x8b,0x00,0x50,0xb8,
    0x3f,0x00,0x00,0x00,0x59,0x21,0xc8,0x59,0x89,0x01,0x8d,0x85,0xcc,0xff,0xff,0xff,
    0x8b,0x00,0x85,0xc0,0x0f,0x94,0xc0,0x0f,0xb6,0xc0,0x85,0xc0,0x0f,0x84,0x29,0x00,
    0x00,0x00,0x8d,0x85,0xfc,0xff,0xff,0xff,0x50,0x8d,0x85,0x1c,0x00,0x00,0x00,0x8b,
    0x00,0x59,0x89,0x01,0x8d,0x85,0xf8,0xff,0xff,0xff,0x50,0x8d,0x85,0x20,0x00,0x00,
    0x00,0x8b,0x00,0x59,0x89,0x01,0xe9,0x67,0x02,0x00,0x00,0x8d,0x85,0x0c,0x00,0x00,
    0x00,0x8b,0x00,0x50,0xb8,0x09,0x00,0x00,0x00,0x59,0x39,0xc1,0x0f,0x94,0xc0,0x0f,
    0xb6,0xc0,0x85,0xc0,0x0f,0x84,0xb5,0x00,0x00,0x00,0x8d,0x85,0xcc,0xff,0xff,0xff,
    0x8b,0x00,0x50,0xb8,0x20,0x00,0x00,0x00,0x59,0x39,0xc1,0x0f,0x92,0xc0,0x0f,0xb6,
    0xc0,0x85,0xc0,0x0f,0x84,0x67,0x00,0x00,0x00,0x8d,0x85,0xf8,0xff,0xff,0xff,0x50,
    0x8d,0x85,0x20,0x00,0x00,0x00,0x8b,0x00,0x50,0x8d,0x85,0xcc,0xff,0xff,0xff,0x8b,
    0x00,0x59,0x91,0xd3,0xe0,0x50,0x8d,0x85,0x1c,0x00,0x00,0x00,0x8b,0x00,0x50,0xb8,
    0x20,0x00,0x00,0x00,0x50,0x8d,0x85,0xcc,0xff,0xff,0xff,0x8b,0x00,0x59,0x29,0xc1,
    0x89,0xc8,0x59,0x91,0xd3,0xe8,0x59,0x09,0xc8,0x59,0x89,0x01,0x8d,0x85,0xfc,0xff,
    0xff,0xff,0x50,0x8d,0x85,0x1c,0x00,0x00,0x00,0x8b,0x00,0x50,0x8d,0x85,0xcc,0xff,
    0xff,0xff,0x8b,0x00,0x59,0x91,0xd3,0xe0,0x59,0x89,0x01,0xe9,0x2a,0x00,0x00,0x00,
    0x8d,0x85,0xf8,0xff,0xff,0xff,0x50,0x8d,0x85,0x1c,0x00,0x00,0x00,0x8b,0x00,0x50,
    0x8d,0x85,0xcc,0xff,0xff,0xff,0x8b,0x00,0x50,0xb8,0x20,0x00,0x00,0x00,0x59,0x29,
    0xc1,0x89,0xc8,0x59,0x91,0xd3,0xe0,0x59,0x89,0x01,0xe9,0x93,0x01,0x00,0x00,0x8d,
    0x85,0xc8,0xff,0xff,0xff,0x50,0x8d,0x85,0x10,0x00,0x00,0x00,0x8b,0x00,0x85,0xc0,
    0x0f,0x94,0xc0,0x0f,0xb6,0xc0,0x85,0xc0,0x0f,0x84,0x1f,0x00,0x00,0x00,0x8d,0x85,
    0x20,0x00,0x00,0x00,0x8b,0x00,0x50,0xb8,0x1f,0x00,0x00,0x00,0x59,0x91,0xd3,0xe8,
    0x85,0xc0,0x0f,0x95,0xc0,0x0f,0xb6,0xc0,0xe9,0x05,0x00,0x00,0x00,0xb8,0x00,0x00,
    0x00,0x00,0x85,0xc0,0x0f,0x84,0x0a,0x00,0x00,0x00,0xb8,0xff,0xff,0xff,0xff,0xe9,
    0x05,0x00,0x00,0x00,0xb8,0x00,0x00,0x00,0x00,0x59,0x89,0x01,0x8d,0x85,0xcc,0xff,
    0xff,0xff,0x8b,0x00,0x50,0xb8,0x20,0x00,0x00,0x00,0x59,0x39,0xc1,0x0f,0x92,0xc0,
    0x0f,0xb6,0xc0,0x85,0xc0,0x0f,0x84,0x8b,0x00,0x00,0x00,0x8d,0x85,0xfc,0xff,0xff,
    0xff,0x50,0x8d,0x85,0x1c,0x00,0x00,0x00,0x8b,0x00,0x50,0x8d,0x85,0xcc,0xff,0xff,
    0xff,0x8b,0x00,0x59,0x91,0xd3,0xe8,0x50,0x8d,0x85,0x20,0x00,0x00,0x00,0x8b,0x00,
    0x50,0xb8,0x20,0x00,0x00,0x00,0x50,0x8d,0x85,0xcc,0xff,0xff,0xff,0x8b,0x00,0x59,
    0x29,0xc1,0x89,0xc8,0x59,0x91,0xd3,0xe0,0x59,0x09,0xc8,0x59,0x89,0x01,0x8d,0x85,
    0xf8,0xff,0xff,0xff,0x50,0x8d,0x85,0x20,0x00,0x00,0x00,0x8b,0x00,0x50,0x8d,0x85,
    0xcc,0xff,0xff,0xff,0x8b,0x00,0x59,0x91,0xd3,0xe8,0x50,0x8d,0x85,0xc8,0xff,0xff,
    0xff,0x8b,0x00,0x50,0xb8,0x20,0x00,0x00,0x00,0x50,0x8d,0x85,0xcc,0xff,0xff,0xff,
    0x8b,0x00,0x59,0x29,0xc1,0x89,0xc8,0x59,0x91,0xd3,0xe0,0x59,0x09,0xc8,0x59,0x89,
    0x01,0xe9,0x8c,0x00,0x00,0x00,0x8d,0x85,0xfc,0xff,0xff,0xff,0x50,0x8d,0x85,0xcc,
    0xff,0xff,0xff,0x8b,0x00,0x50,0xb8,0x20,0x00,0x00,0x00,0x59,0x39,0xc1,0x0f,0x94,
    0xc0,0x0f,0xb6,0xc0,0x85,0xc0,0x0f,0x84,0x0d,0x00,0x00,0x00,0x8d,0x85,0x20,0x00,
    0x00,0x00,0x8b,0x00,0xe9,0x44,0x00,0x00,0x00,0x8d,0x85,0x20,0x00,0x00,0x00,0x8b,
    0x00,0x50,0x8d,0x85,0xcc,0xff,0xff,0xff,0x8b,0x00,0x50,0xb8,0x20,0x00,0x00,0x00,
    0x59,0x29,0xc1,0x89,0xc8,0x59,0x91,0xd3,0xe8,0x50,0x8d,0x85,0xc8,0xff,0xff,0xff,
    0x8b,0x00,0x50,0xb8,0x40,0x00,0x00,0x00,0x50,0x8d,0x85,0xcc,0xff,0xff,0xff,0x8b,
    0x00,0x59,0x29,0xc1,0x89,0xc8,0x59,0x91,0xd3,0xe0,0x59,0x09,0xc8,0x59,0x89,0x01,
    0x8d,0x85,0xf8,0xff,0xff,0xff,0x50,0x8d,0x85,0xc8,0xff,0xff,0xff,0x8b,0x00,0x59,
    0x89,0x01,0xe9,0xf7,0x02,0x00,0x00,0x8d,0x85,0xc4,0xff,0xff,0xff,0x50,0x8d,0x85,
    0x1c,0x00,0x00,0x00,0x8b,0x00,0x50,0x8d,0x85,0x14,0x00,0x00,0x00,0x8b,0x00,0x59,
    0x39,0xc1,0x0f,0x94,0xc0,0x0f,0xb6,0xc0,0x85,0xc0,0x0f,0x84,0x27,0x00,0x00,0x00,
    0x8d,0x85,0x20,0x00,0x00,0x00,0x8b,0x00,0x50,0x8d,0x85,0x18,0x00,0x00,0x00,0x8b,
    0x00,0x59,0x39,0xc1,0x0f,0x94,0xc0,0x0f,0xb6,0xc0,0x85,0xc0,0x0f,0x95,0xc0,0x0f,
    0xb6,0xc0,0xe9,0x05,0x00,0x00,0x00,0xb8,0x00,0x00,0x00,0x00,0x59,0x89,0x01,0x8d,
    0x85,0xc0,0xff,0xff,0xff,0x50,0x8d,0x85,0x10,0x00,0x00,0x00,0x8b,0x00,0x85,0xc0,
    0x0f,0x84,0x0d,0x00,0x00,0x00,0x8d,0x85,0x20,0x00,0x00,0x00,0x8b,0x00,0xe9,0x11,
    0x00,0x00,0x00,0x8d,0x85,0x20,0x00,0x00,0x00,0x8b,0x00,0x50,0xb8,0x00,0x00,0x00,
    0x80,0x59,0x31,0xc8,0x59,0x89,0x01,0x8d,0x85,0xbc,0xff,0xff,0xff,0x50,0x8d,0x85,
    0x10,0x00,0x00,0x00,0x8b,0x00,0x85,0xc0,0x0f,0x84,0x0d,0x00,0x00,0x00,0x8d,0x85,
    0x18,0x00,0x00,0x00,0x8b,0x00,0xe9,0x11,0x00,0x00,0x00,0x8d,0x85,0x18,0x00,0x00,
    0x00,0x8b,0x00,0x50,0xb8,0x00,0x00,0x00,0x80,0x59,0x31,0xc8,0x59,0x89,0x01,0x8d,
    0x85,0xb8,0xff,0xff,0xff,0x50,0x8d,0x85,0xc0,0xff,0xff,0xff,0x8b,0x00,0x50,0x8d,
    0x85,0xbc,0xff,0xff,0xff,0x8b,0x00,0x59,0x39,0xc1,0x0f,0x92,0xc0,0x0f,0xb6,0xc0,
    0x85,0xc0,0x0f,0x85,0x5b,0x00,0x00,0x00,0x8d,0x85,0xc0,0xff,0xff,0xff,0x8b,0x00,
    0x50,0x8d,0x85,0xbc,0xff,0xff,0xff,0x8b,0x00,0x59,0x39,0xc1,0x0f,0x94,0xc0,0x0f,
    0xb6,0xc0,0x85,0xc0,0x0f,0x84,0x27,0x00,0x00,0x00,0x8d,0x85,0x1c,0x00,0x00,0x00,
    0x8b,0x00,0x50,0x8d,0x85,0x14,0x00,0x00,0x00,0x8b,0x00,0x59,0x39,0xc1,0x0f,0x92,
    0xc0,0x0f,0xb6,0xc0,0x85,0xc0,0x0f,0x95,0xc0,0x0f,0xb6,0xc0,0xe9,0x05,0x00,0x00,
    0x00,0xb8,0x00,0x00,0x00,0x00,0x85,0xc0,0x0f,0x95,0xc0,0x0f,0xb6,0xc0,0xe9,0x05,
    0x00,0x00,0x00,0xb8,0x01,0x00,0x00,0x00,0x59,0x89,0x01,0x8d,0x85,0x0c,0x00,0x00,
    0x00,0x8b,0x00,0x50,0xb8,0x0b,0x00,0x00,0x00,0x59,0x39,0xc1,0x0f,0x94,0xc0,0x0f,
    0xb6,0xc0,0x85,0xc0,0x0f,0x84,0x17,0x00,0x00,0x00,0x8d,0x85,0xfc,0xff,0xff,0xff,
    0x50,0x8d,0x85,0xc4,0xff,0xff,0xff,0x8b,0x00,0x59,0x89,0x01,0xe9,0x6d,0x01,0x00,
    0x00,0x8d,0x85,0x0c,0x00,0x00,0x00,0x8b,0x00,0x50,0xb8,0x0c,0x00,0x00,0x00,0x59,
    0x39,0xc1,0x0f,0x94,0xc0,0x0f,0xb6,0xc0,0x85,0xc0,0x0f,0x84,0x1f,0x00,0x00,0x00,
    0x8d,0x85,0xfc,0xff,0xff,0xff,0x50,0x8d,0x85,0xc4,0xff,0xff,0xff,0x8b,0x00,0x85,
    0xc0,0x0f,0x94,0xc0,0x0f,0xb6,0xc0,0x59,0x89,0x01,0xe9,0x2f,0x01,0x00,0x00,0x8d,
    0x85,0x0c,0x00,0x00,0x00,0x8b,0x00,0x50,0xb8,0x0d,0x00,0x00,0x00,0x59,0x39,0xc1,
    0x0f,0x94,0xc0,0x0f,0xb6,0xc0,0x85,0xc0,0x0f,0x84,0x17,0x00,0x00,0x00,0x8d,0x85,
    0xfc,0xff,0xff,0xff,0x50,0x8d,0x85,0xb8,0xff,0xff,0xff,0x8b,0x00,0x59,0x89,0x01,
    0xe9,0xf9,0x00,0x00,0x00,0x8d,0x85,0x0c,0x00,0x00,0x00,0x8b,0x00,0x50,0xb8,0x0e,
    0x00,0x00,0x00,0x59,0x39,0xc1,0x0f,0x94,0xc0,0x0f,0xb6,0xc0,0x85,0xc0,0x0f,0x84,
    0x39,0x00,0x00,0x00,0x8d,0x85,0xfc,0xff,0xff,0xff,0x50,0x8d,0x85,0xb8,0xff,0xff,
    0xff,0x8b,0x00,0x85,0xc0,0x0f,0x85,0x15,0x00,0x00,0x00,0x8d,0x85,0xc4,0xff,0xff,
    0xff,0x8b,0x00,0x85,0xc0,0x0f,0x95,0xc0,0x0f,0xb6,0xc0,0xe9,0x05,0x00,0x00,0x00,
    0xb8,0x01,0x00,0x00,0x00,0x59,0x89,0x01,0xe9,0xa1,0x00,0x00,0x00,0x8d,0x85,0x0c,
    0x00,0x00,0x00,0x8b,0x00,0x50,0xb8,0x0f,0x00,0x00,0x00,0x59,0x39,0xc1,0x0f,0x94,
    0xc0,0x0f,0xb6,0xc0,0x85,0xc0,0x0f,0x84,0x49,0x00,0x00,0x00,0x8d,0x85,0xfc,0xff,
    0xff,0xff,0x50,0x8d,0x85,0xb8,0xff,0xff,0xff,0x8b,0x00,0x85,0xc0,0x0f,0x94,0xc0,
    0x0f,0xb6,0xc0,0x85,0xc0,0x0f,0x84,0x1d,0x00,0x00,0x00,0x8d,0x85,0xc4,0xff,0xff,
    0xff,0x8b,0x00,0x85,0xc0,0x0f,0x94,0xc0,0x0f,0xb6,0xc0,0x85,0xc0,0x0f,0x95,0xc0,
    0x0f,0xb6,0xc0,0xe9,0x05,0x00,0x00,0x00,0xb8,0x00,0x00,0x00,0x00,0x59,0x89,0x01,
    0xe9,0x39,0x00,0x00,0x00,0x8d,0x85,0x0c,0x00,0x00,0x00,0x8b,0x00,0x50,0xb8,0x10,
    0x00,0x00,0x00,0x59,0x39,0xc1,0x0f,0x94,0xc0,0x0f,0xb6,0xc0,0x85,0xc0,0x0f,0x84,
    0x1a,0x00,0x00,0x00,0x8d,0x85,0xfc,0xff,0xff,0xff,0x50,0x8d,0x85,0xb8,0xff,0xff,
    0xff,0x8b,0x00,0x85,0xc0,0x0f,0x94,0xc0,0x0f,0xb6,0xc0,0x59,0x89,0x01,0x8d,0x85,
    0x08,0x00,0x00,0x00,0x8b,0x00,0x50,0xb8,0x00,0x00,0x00,0x00,0x69,0xc0,0x04,0x00,
    0x00,0x00,0x59,0x01,0xc8,0x50,0x8d,0x85,0xfc,0xff,0xff,0xff,0x8b,0x00,0x59,0x89,
    0x01,0x8d,0x85,0x08,0x00,0x00,0x00,0x8b,0x00,0x50,0xb8,0x01,0x00,0x00,0x00,0x69,
    0xc0,0x04,0x00,0x00,0x00,0x59,0x01,0xc8,0x50,0x8d,0x85,0xf8,0xff,0xff,0xff,0x8b,
    0x00,0x59,0x89,0x01,0xb8,0x00,0x00,0x00,0x00,0xc9,0xc3,
};



static int hiddenfn(const char*,int,int);
static int widefn=-1;
static void emitwide(void){
    if(widefn<0)return;
    int used=0;
    for(int i=0;i<nfixups;i++)if(fixups[i].kind==R_CALL&&fixups[i].target==widefn){used=1;break;}
    if(!used)return;
    deforder[ndefs++]=widefn;fn[widefn].addr=ip;
    for(uint i=0;i<sizeof(widecode);i++)byte(widecode[i]);
    defend[widefn]=ip;
}
static void widebinary(int op,int l,int r,int uns){
    (void)l;extend(r);
    if(op=='*'){


        byte(0x59);
        byte(0x0f);byte(0xaf);byte(0xd1);
        byte(0x87);byte(0x14);byte(0x24);
        byte(0x0f);byte(0xaf);byte(0xd0);
        byte(0x01);byte(0x14);byte(0x24);
        byte(0xf7);byte(0xe1);
        byte(0x59);byte(0x01);byte(0xca);
        return;
    }
    if(op=='+'||op=='&'||op=='|'||op=='^'){
        int lo=op=='+'?0x01:op=='&'?0x21:op=='|'?0x09:0x31;
        byte(0x59);byte(lo);byte(0xc8);
        byte(0x59);byte(op=='+'?0x11:lo);byte(0xca);
        return;
    }
    if(op==SHL||op==SHR){
        byte(0x89);byte(0xc1);byte(0x58);byte(0x5a);
        byte(0xf6);byte(0xc1);byte(32);
        int small=jump(0x84);
        if(op==SHL){byte(0x89);byte(0xc2);byte(0x31);byte(0xc0);}
        else{byte(0x89);byte(0xd0);if(uns){byte(0x31);byte(0xd2);}else byte(0x99);}
        patch(small,ip);
        byte(0x0f);byte(op==SHL?0xa5:0xad);byte(op==SHL?0xc2:0xd0);
        byte(0xd3);byte(op==SHL?0xe0:uns?0xea:0xfa);
        return;
    }
    byte(0x52);byte(0x50);
    stackaddr(8);imm(1,uns);byte(0x51);
    int code=op=='+'?1:op=='-'?2:op=='*'?3:op=='/'?4:op=='%'?5:op=='&'?6:op=='|'?7:op=='^'?8:op==SHL?9:op==SHR?10:op==EQ?11:op==NE?12:op=='<'?13:op==LE?14:op=='>'?15:16;
    imm(1,code);byte(0x51);byte(0x50);
    if(widefn<0)widefn=hiddenfn("__mx_wide_helper",3,1);
    callfn(widefn);
    byte(0x83);byte(0xc4);byte(20);byte(0x58);byte(0x5a);
}
static void xoperand(int t,int result,int off){xload(t,off);if(unqual(t)!=unqual(result)){xstore(result,off);xload(result,off);}}
static void floatbinary(int op,int l,int r,int result){
    pushvalue(r);xoperand(l,result,8);xoperand(r,result,0);
    if(op==EQ||op==NE||op=='<'||op=='>'||op==LE||op==GE){

        byte(0xdf);byte(0xe9);byte(0xdd);byte(0xd8);int unordered=jump(0x8a);
        boolean(op==EQ?0x94:op==NE?0x95:op=='<'?0x97:op==LE?0x93:op=='>'?0x92:0x96);int done=jump(0);patch(unordered,ip);imm(0,op==NE);patch(done,ip);byte(0x83);byte(0xc4);byte(16);return;
    }
    if(op!='+'&&op!='-'&&op!='*'&&op!='/')fail("floating operator unsupported");
    byte(0xde);byte(op=='+'?0xc1:op=='-'?0xe9:op=='*'?0xc9:0xf9);xstore(result,8);byte(0x83);byte(0xc4);byte(8);byte(0x58);byte(0x5a);
}
static int increment(int e,int op,int post){int t=TYPE(e);if(!(e&LV)||!scalar(t)||!modifiable(t,0))fail("increment requires modifiable scalar lvalue");int delta=ptr(t)?sizeof_type(types[t].base):1;if(op==DEC)delta=-delta;if(wide(t)||floating(t)){byte(0x56);byte(0x57);byte(0x50);rval(e);if(post){byte(0x89);byte(0xc6);byte(0x89);byte(0xd7);}pushvalue(t);imm(0,1);if(floating(t))floatbinary(op==DEC?'-':'+',t,TY_INT,t);else widebinary(op==DEC?'-':'+',t,TY_INT,types[t].uns);store(t);if(post){byte(0x89);byte(0xf0);byte(0x89);byte(0xfa);}byte(0x5f);byte(0x5e);return ET(unqual(t));}byte(0x50);rval(e);if(post){byte(0x89);byte(0xc2);}addimm(delta);store(t);if(post){byte(0x89);byte(0xd0);}return ET(bitfield(t)?promote(t):unqual(t));}
static int postfix(void){return postfix_tail(primary());}
static int postfix_tail(int e){for(;;){
    if(accept('[')){int t=TYPE(val(e));if(!ptr(t))fail("index requires pointer");byte(0x50);if(!integer_type(TYPE(expr())))fail("integer index required");need(']');scale(sizeof_type(types[t].base));byte(0x59);byte(0x01);byte(0xc8);e=ET(types[t].base)|LV;}
    else if(accept('.')){if(!(e&(LV|RVADDR)))fail("member requires aggregate address");e=ET(membertype(TYPE(e)))|(e&LV?LV:RVADDR);}
    else if(accept(ARROW)){int t=TYPE(val(e));if(!ptr(t))fail("arrow requires pointer");e=ET(membertype(types[t].base))|LV;}
    else if(accept('(')){int t=TYPE(val(e));if(!ptr(t)||types[types[t].base].kind!=K_FUNC)fail("call requires function pointer");t=types[t].base;byte(0x50);e=arguments(t,-1,1);}
    else if(tok==INC||tok==DEC){int op=tok;next();e=increment(e,op,1);}else return e;
}}
static int unary(void){
    enter();int e;
    if(accept('&')){e=unary();if(bitfield(TYPE(e)))fail("cannot take address of bit-field");if(!(e&LV)&&types[TYPE(e)].kind!=K_FUNC)fail("address-of requires lvalue or function");e=ET(pointer(TYPE(e)));}
    else if(accept('*')){int t=TYPE(val(unary()));if(!ptr(t)||types[t].base==TY_VOID)fail("dereference requires object pointer");e=ET(types[t].base)|(types[types[t].base].kind==K_FUNC?0:LV);}
    else if(tok==INC||tok==DEC){int op=tok;next();e=increment(unary(),op,0);}
    else if(accept('!')){int t=TYPE(val(unary()));testval(t);boolean(0x94);e=ET(TY_INT);}
    else if(tok=='-'||tok=='+'||tok=='~'){int op=tok;next();int t=TYPE(val(unary()));if(!numeric(t))fail("numeric operand required");if(floating(t)){if(op=='~')fail("invalid floating complement");if(op=='-'){byte(0x81);byte(twoword(t)?0xf2:0xf0);dword(0x80000000u);}}else if(op!='+'){if(wide(t)){byte(0xf7);byte(0xd2);byte(0xf7);byte(op=='-'?0xd8:0xd0);if(op=='-'){test();int skip=jump(0x85);byte(0x83);byte(0xc2);byte(1);patch(skip,ip);}}else{byte(0xf7);byte(op=='-'?0xd8:0xd0);}}e=ET(promote(t));}
    else if(word("sizeof")||word("_Alignof")){int align=word("_Alignof");next();imm(0,sizeofoperand(align));e=ET(TY_UINT);}
    else if(keyword("__builtin_offsetof")){imm(0,offsetofexpr());e=ET(TY_UINT);}
    else if(tok=='('){int save=pos,b=begin,en=end;wideuint v=value;int nt=numtype;next();if(typeword()){char dummy[NAME_MAX+1];int t=declarator(decltype(),dummy,1);if(*dummy)fail("unexpected cast name");need(')');if(tok=='{'){if(!inbody)fail("file-scope compound literal unsupported");int slot=tempslot(t),v=VAR_MAX+GLOBAL_MAX-slot;localzero(v,t);initializer(v,0,t);frameaddr(slot);e=postfix_tail(ET(t)|LV);leave();return e;}int x=unary();if(t==TY_VOID){if(!aggregate(TYPE(x))&&TYPE(x)!=TY_VOID)rval(x);e=ET(TY_VOID);}else{x=val(x);int src=TYPE(x);if(!scalar(t)||!scalar(src))fail("unsupported cast");convert(t,src);e=ET(t);if((x&ZERO)&&integer_type(src)&&(integer_type(t)||(ptr(t)&&types[t].base==TY_VOID)))e|=ZERO;}}else{pos=save;begin=b;end=en;tok='(';value=v;numtype=nt;e=postfix();}}
    else e=postfix();leave();return e;
}
static int sizeofoperand(int align){int oldip=ip,oldfix=nfixups,oldlocals=locals,t;int save=pos,b=begin,en=end,tk=tok;wideuint v=value;int nt=numtype;
    if(accept('(')&&typeword()){char dummy[NAME_MAX+1];t=declarator(decltype(),dummy,1);if(*dummy)fail("unexpected name in sizeof/alignof");need(')');}
    else{if(align)fail("alignof requires a type");pos=save;begin=b;end=en;tok=tk;value=v;numtype=nt;t=TYPE(unary());ip=oldip;nfixups=oldfix;locals=oldlocals;}
    int z=sizeof_type(t);return align?types[t].align:z;
}
static void binary(int op,int uns){
    byte(0x59);byte(0x83);byte(0xc4);byte(4);
    if(op=='+'){byte(1);byte(0xc8);}else if(op=='-'){byte(0x29);byte(0xc1);byte(0x89);byte(0xc8);}
    else if(op=='&'||op=='|'||op=='^'){byte(op=='&'?0x21:op=='|'?0x09:0x31);byte(0xc8);}
    else if(op==SHL||op==SHR){byte(0x91);byte(0xd3);byte(op==SHL?0xe0:uns?0xe8:0xf8);}
    else if(op=='*'){byte(0x0f);byte(0xaf);byte(0xc1);}
    else if(op=='/'||op=='%'){byte(0x91);if(uns){byte(0x31);byte(0xd2);}else byte(0x99);byte(0xf7);byte(uns?0xf1:0xf9);if(op=='%'){byte(0x89);byte(0xd0);}}
    else{byte(0x39);byte(0xc1);boolean(op==EQ?0x94:op==NE?0x95:op=='<'?(uns?0x92:0x9c):op==LE?(uns?0x96:0x9e):op=='>'?(uns?0x97:0x9f):(uns?0x93:0x9d));}
}
static int intop(int op,int l,int r){int a=TYPE(l),b=TYPE(r);if(!numeric(a)||!numeric(b))fail("numeric operands required");int t=op==SHL||op==SHR?promote(a):common(a,b);if(floating(a)||floating(b)){if(op!='+'&&op!='-'&&op!='*'&&op!='/')fail("integer operator required");floatbinary(op,a,b,t);}else if(wide(t))widebinary(op,a,b,types[t].uns);else binary(op,types[t].uns);return ET(t);}
#define LEVEL(name,lower,condition) static int name(void){int e=lower();while(condition){int op=tok;next();e=val(e);pushvalue(TYPE(e));e=intop(op,e,val(lower()));}return e;}
LEVEL(mul,unary,tok=='*'||tok=='/'||tok=='%')
static int add(void){int e=mul();while(tok=='+'||tok=='-'){int op=tok;next();int a=TYPE(val(e));pushvalue(a);int b=TYPE(val(mul()));
    if(ptr(a)&&ptr(b)){if(op!='-'||unqual(types[a].base)!=unqual(types[b].base))fail("incompatible pointer arithmetic");binary('-',0);int n=sizeof_type(types[a].base);if(n!=1){imm(1,n);byte(0x99);byte(0xf7);byte(0xf9);}e=ET(TY_INT);}
    else if(ptr(a)){if(!integer_type(b))fail("integer offset required");scale(sizeof_type(types[a].base));binary(op,0);e=ET(a);}
    else if(ptr(b)){if(op!='+'||!integer_type(a))fail("invalid pointer arithmetic");byte(0x59);byte(0x83);byte(0xc4);byte(4);byte(0x91);scale(sizeof_type(types[b].base));byte(1);byte(0xc8);e=ET(b);}
    else e=intop(op,ET(a),ET(b));}return e;}
LEVEL(shift,add,tok==SHL||tok==SHR)
static int compare(int op,int l,int r){int a=TYPE(l),b=TYPE(r);int eqop=op==EQ||op==NE;if(ptr(a)||ptr(b)){if(!(ptr(a)&&ptr(b)&&(ptrcompat(a,b)||ptrcompat(b,a)))&&!(eqop&&((ptr(a)&&(r&ZERO))||(ptr(b)&&(l&ZERO)))))fail("incompatible comparison");binary(op,1);}else{if(!numeric(a)||!numeric(b))fail("invalid comparison");int t=common(a,b);if(floating(t))floatbinary(op,a,b,t);else if(wide(t))widebinary(op,a,b,types[t].uns);else binary(op,types[t].uns);}return ET(TY_INT);}
static int rel(void){int e=shift();while(tok=='<'||tok=='>'||tok==LE||tok==GE){int op=tok;next();e=val(e);pushvalue(TYPE(e));e=compare(op,e,val(shift()));}return e;}
static int equal(void){int e=rel();while(tok==EQ||tok==NE){int op=tok;next();e=val(e);pushvalue(TYPE(e));e=compare(op,e,val(rel()));}return e;}
LEVEL(band,equal,tok=='&')
LEVEL(bxor,band,tok=='^')
LEVEL(bor,bxor,tok=='|')
#undef LEVEL
static int land(void){int e=bor();while(accept(AND)){testval(TYPE(val(e)));int skip=jump(0x84);testval(TYPE(val(bor())));boolean(0x95);int done=jump(0);patch(skip,ip);imm(0,0);patch(done,ip);e=ET(TY_INT);}return e;}
static int lor(void){int e=land();while(accept(OR)){testval(TYPE(val(e)));int skip=jump(0x85);testval(TYPE(val(land())));boolean(0x95);int done=jump(0);patch(skip,ip);imm(0,1);patch(done,ip);e=ET(TY_INT);}return e;}
static int expressionvalue(int e){if(aggregate(TYPE(e)))return ET(TYPE(e))|RVADDR;if(TYPE(e)==TY_VOID)return e;return val(e);}
static int conditional(void){enter();int e=lor();if(accept('?')){testval(TYPE(val(e)));int no=jump(0x84);int a=expressionvalue(commaexpr());need(':');int yesconv=jump(0);patch(no,ip);int b=expressionvalue(conditional());int x=TYPE(a),y=TYPE(b);if(numeric(x)&&numeric(y))e=ET(common(x,y));else if(ptr(x)&&(b&ZERO)&&!(a&ZERO))e=ET(x);else if(ptr(y)&&(a&ZERO)&&!(b&ZERO))e=ET(y);else if(ptr(x)&&((b&ZERO)||ptrcompat(x,y)))e=ET(y==pointer(TY_VOID)?y:x);else if(ptr(y)&&((a&ZERO)||ptrcompat(y,x)))e=ET(x==pointer(TY_VOID)?x:y);else if(aggregate(x)&&unqual(x)==unqual(y))e=ET(x)|RVADDR;else if(x==TY_VOID&&y==TY_VOID)e=ET(TY_VOID);else fail("incompatible conditional types");if(scalar(TYPE(e)))convert(TYPE(e),y);int done=jump(0);patch(yesconv,ip);if(scalar(TYPE(e)))convert(TYPE(e),x);patch(done,ip);}leave();return e;}

static int assign(void){enter();int e=conditional();
    if(tok=='='||(tok>=A_ADD&&tok<=A_SHR)){int op=tok;next();int t=TYPE(e);if(!(e&LV)||types[t].kind==K_ARRAY||!modifiable(t,0))fail("invalid or const assignment target");byte(0x50);if(op!='='){if(!scalar(t))fail("compound assignment requires scalar");int lv=rval(e);pushvalue(TYPE(lv));int v=val(assign()),a=TYPE(v);int bop=op==A_ADD?'+':op==A_SUB?'-':op==A_MUL?'*':op==A_DIV?'/':op==A_MOD?'%':op==A_AND?'&':op==A_OR?'|':op==A_XOR?'^':op==A_SHL?SHL:SHR;
            if(ptr(t)){if((bop!='+'&&bop!='-')||!integer_type(a))fail("invalid pointer compound assignment");scale(sizeof_type(types[t].base));binary(bop,0);}else{int q=intop(bop,lv,v);convert(t,TYPE(q));}store(t);e=ET(bitfield(t)?promote(t):unqual(t));leave();return e;}
        int r=assign();if(aggregate(t)){compatible(t,r);copyaggregate(t);e=ET(t)|RVADDR;}else{r=val(r);compatible(t,r);convert(t,TYPE(r));store(t);e=ET(bitfield(t)?promote(t):unqual(t));}}
    leave();return e;}
static int commaexpr(void){int e=assign();while(accept(',')){expressionvalue(e);e=expressionvalue(assign())&~ZERO;}return e;}
static int expr(void){return expressionvalue(commaexpr());}
static void loopstart(int cont){if(loopdepth==LOOP_MAX)fail("loop nesting limit");loops[loopdepth++]=(struct loop){.cont=cont};}
static void loopend(void){struct loop*l=&loops[--loopdepth];for(int i=0;i<l->n;i++)patch(l->breaks[i],ip);}
static void localdecl(void);
static int localdeclstart(void);
static struct switchctx{int n,def,type;wideuint values[CASE_MAX];int targets[CASE_MAX];} switches[LOOP_MAX];
static int switchdepth;
static struct label {char name[NAME_MAX+1];int addr;} labels[128];
static struct {int label,at;} gotos[256];static int nlabels,ngotos;
static int labelid(const char*s){for(int i=0;i<nlabels;i++)if(eq(s,labels[i].name))return i;if(nlabels==128)fail("label limit");int i=nlabels++;copyname(labels[i].name,s);labels[i].addr=-1;return i;}
static int labelstmt(void){if(tok!=ID||word("default")||word("case"))return 0;int save=pos,b=begin,en=end,tk=tok,nt=numtype;wideuint v=value;next();int yes=tok==':';pos=save;begin=b;end=en;tok=tk;numtype=nt;value=v;if(!yes)return 0;char s[NAME_MAX+1];name(s);need(':');int id=labelid(s);if(labels[id].addr>=0)fail("duplicate label");labels[id].addr=ip;return 1;}
static void stmt(void){enter();if(keyword("_Static_assert")){staticassertion();}else if(labelstmt()){stmt();}else if(accept('{')){int oldv=variables,olda=naliases,oldt=ntypes,oldm=nmembers,oldc=nconstants,oldscope=scopebase;scopebase=variables;taglevel++;
        while(tok!='}'){if(tok==END)fail("missing }");if(localdeclstart())localdecl();else stmt();}need('}');variables=oldv;naliases=olda;ntypes=oldt;nmembers=oldm;nconstants=oldc;scopebase=oldscope;taglevel--;}
    else if(keyword("if")){need('(');int ct=TYPE(val(expr()));need(')');testval(ct);int no=jump(0x84);stmt();if(keyword("else")){int done=jump(0);patch(no,ip);stmt();patch(done,ip);}else patch(no,ip);}
    else if(keyword("while")){int again=ip;need('(');int ct=TYPE(val(expr()));need(')');testval(ct);int done=jump(0x84);loopstart(again);stmt();patch(jump(0),again);patch(done,ip);loopend();}
    else if(keyword("for")){int ov=variables,oa=naliases,ot=ntypes,om=nmembers,oc=nconstants,os=scopebase;scopebase=variables;taglevel++;need('(');if(localdeclstart())localdecl();else{if(tok!=';')expr();need(';');}int cond=ip,done=0;if(tok!=';'){testval(TYPE(val(expr())));done=jump(0x84);}need(';');int body=jump(0),step=ip;if(tok!=')')expr();need(')');patch(jump(0),cond);patch(body,ip);loopstart(step);stmt();patch(jump(0),step);if(done)patch(done,ip);loopend();variables=ov;naliases=oa;ntypes=ot;nmembers=om;nconstants=oc;scopebase=os;taglevel--;}
    else if(keyword("do")){int again=ip,skip=jump(0),cont=ip,j=jump(0);patch(skip,ip);loopstart(cont);stmt();patch(j,ip);if(!keyword("while"))fail("expected while after do");need('(');int ct=TYPE(val(expr()));need(')');need(';');testval(ct);patch(jump(0x85),again);loopend();}
    else if(keyword("switch")){if(switchdepth==LOOP_MAX)fail("switch nesting limit");need('(');int ct=TYPE(val(expr()));if(!integer_type(ct))fail("integer switch required");need(')');int dispatch=jump(0);struct switchctx*q=switches+switchdepth++;q->type=promote(ct);q->n=0;q->def=-1;loopstart(-1);stmt();int done=jump(0);patch(dispatch,ip);for(int i=0;i<q->n;i++){int skip=0;if(wide(q->type)){byte(0x81);byte(0xfa);dword((uint)(q->values[i]>>32));skip=jump(0x85);}byte(0x3d);dword((uint)q->values[i]);patch(jump(0x84),q->targets[i]);if(skip)patch(skip,ip);}if(q->def>=0)patch(jump(0),q->def);patch(done,ip);loopend();switchdepth--;}
    else if(keyword("case")){if(!switchdepth)fail("case outside switch");struct switchctx*q=switches+switchdepth-1;struct cval c=constexpr_eval(1,1);if(!integer_type(c.t))fail("integer case constant required");wideuint n=cnormalize(c.v,q->type);for(int i=0;i<q->n;i++)if(q->values[i]==n)fail("duplicate case");if(q->n==CASE_MAX)fail("case limit");need(':');q->values[q->n]=n;q->targets[q->n++]=ip;stmt();}
    else if(keyword("default")){if(!switchdepth)fail("default outside switch");struct switchctx*q=switches+switchdepth-1;if(q->def>=0)fail("duplicate default");need(':');q->def=ip;stmt();}
    else if(keyword("break")){need(';');if(!loopdepth)fail("break outside loop");struct loop*l=&loops[loopdepth-1];if(l->n==BREAK_MAX)fail("too many breaks");l->breaks[l->n++]=jump(0);}
    else if(keyword("continue")){need(';');int i=loopdepth;while(i&&loops[i-1].cont<0)i--;if(!i)fail("continue outside loop");patch(jump(0),loops[i-1].cont);}
    else if(keyword("goto")){char s[NAME_MAX+1];name(s);need(';');if(ngotos==256)fail("goto limit");gotos[ngotos].label=labelid(s);gotos[ngotos++].at=jump(0);}
    else if(keyword("return")){if(currentret==TY_VOID){if(tok!=';'&&TYPE(expr())!=TY_VOID)fail("void return requires void expression");need(';');imm(0,0);}else{if(aggregate(currentret)){byte(0x8b);byte(0x45);byte(8);byte(0x50);int e=commaexpr();compatible(currentret,e);copyaggregate(currentret);}else{int e=expr();compatible(currentret,e);convert(currentret,TYPE(e));}need(';');}epilogue();}
    else if(localdeclstart())fail("declare locals at start of function");else if(!accept(';')){expr();need(';');}leave();}
static int funcs(const char*s,int argc,int mask){uint v;if(findglobal(s)>=0||aliasname(s)||constlookup(s,&v))fail("conflicting function name");int f=findfn(s);if(f<0){if(functions==FUN_MAX)fail("function limit");f=functions++;copyname(fn[f].name,s);fn[f].addr=-1;fn[f].argc=argc;fn[f].mask=mask;}else if(argc>=0&&fn[f].argc>=0&&(argc!=fn[f].argc||mask!=fn[f].mask))failname("conflicting function declaration",s);else if(argc>=0){fn[f].argc=argc;fn[f].mask=mask;}return f;}
static int hiddenfn(const char*s,int argc,int hash){if(functions==FUN_MAX)fail("function limit");int f=functions++;copyname(fn[f].name,s);fn[f].addr=-1;fn[f].argc=argc;fn[f].mask=hash;fn[f].internal=fn[f].hidden=1;return f;}
static int hiddenglobal(const char*s,int bytes,int hash){if(globals==GLOBAL_MAX)fail("global limit");int g=globals++;copyname(var[VAR_MAX+g].name,s);var[VAR_MAX+g].offset=-1;var[VAR_MAX+g].internal=var[VAR_MAX+g].hidden=1;gbytes[g]=bytes;ghash[g]=hash;return g;}
static int declarefn(const char*s,int t){int ret=types[t].base,argc=types[t].count,*params=typeparams[t],old=findfn(s),f=funcs(s,unspecified(t)?-1:argc,signature(ret,argc,params,types[t].variadic));if(old>=0&&fn[f].ret!=ret)failname("conflicting function declaration",s);if(old<0||!unspecified(t)){fn[f].ret=ret;fn[f].ftype=t;for(int i=0;i<argc;i++)fn[f].param[i]=params[i];}return f;}
static int linkglobal(const char*s,int bytes,int hash){uint v;if(findfn(s)>=0||aliasname(s)||constlookup(s,&v))fail("conflicting global name");int g=findglobal(s);if(g<0){if(globals==GLOBAL_MAX)fail("global limit");g=globals++;copyname(var[VAR_MAX+g].name,s);var[VAR_MAX+g].offset=-1;gbytes[g]=bytes;ghash[g]=hash;}else if((gbytes[g]&&bytes&&gbytes[g]!=bytes)||ghash[g]!=hash)failname("conflicting global declaration",s);else if(bytes)gbytes[g]=bytes;return g;}
static int counting;
static void dataval(int off,int n,wideuint val){if(counting)return;for(int i=0;i<n;i++)data[off+i]=(uchar)(val>>(8*i));}
static void initaddr(int v,int off){if(v>=VAR_MAX+GLOBAL_MAX)frameaddr(VAR_MAX+GLOBAL_MAX-v);else addrvar(v);addimm(off);}
static void localzero(int v,int t){initaddr(v,0);byte(0x57);byte(0x89);byte(0xc7);imm(0,0);imm(1,sizeof_type(t));byte(0xfc);byte(0xf3);byte(0xaa);byte(0x5f);}
static int stringlen(void){int save=pos,b=begin,en=end,tk=tok,nt=numtype;wideuint vv=value;int n=0;while(tok==STR){for(int i=begin+1;i<end-1;i++){(void)stringbyte(&i);n++;}next();}pos=save;begin=b;end=en;tok=tk;numtype=nt;value=vv;return n;}
static int chartype(int t){t=unqual(t);return t==TY_CHAR||t==TY_SCHAR||t==TY_UCHAR;}
static void element(int v,int off,int t);
static int completearray(int t){
    if(types[t].kind!=K_ARRAY||types[t].complete||tok!='=')return t;
    int save=pos,b=begin,en=end,tk=tok,nt=numtype,oldip=ip,oldfix=nfixups,oldlocals=locals,n=0;wideuint vv=value;next();
    if(tok==STR&&chartype(types[t].base))n=stringlen()+1;
    else if(accept('{')){
        int outer=counting,index=0;counting=1;
        while(tok!='}'){
            if(accept('[')){uint k=constint();if(k>=ARRAY_MAX)fail("array designator out of range");index=k;need(']');need('=');}
            if(index>=ARRAY_MAX)fail("array initializer limit");
            element(inbody?0:-1,0,types[t].base);if(++index>n)n=index;
            if(!accept(','))break;
        }
        need('}');counting=outer;if(!n)fail("empty array initializer");
    }else fail("unsized array requires initializer");
    pos=save;begin=b;end=en;tok=tk;numtype=nt;value=vv;ip=oldip;nfixups=oldfix;locals=oldlocals;
    return arraytype(types[t].base,n);
}
static void initbyte(int v,int off,int t,uint n){if(v<0)dataval(off,types[t].size,n);else{initaddr(v,off);byte(0x50);imm(0,n);store(t);}}
static int constantoffset(int base){if(tok!='+'&&tok!='-')return 0;int op=tok;next();uint n=constint();return (int)((op=='-'?0u-n:n)*(uint)sizeof_type(base));}
static void pointerinit(int off,int t,int cast){

    if(tok=='('){
        int save=pos,b=begin,en=end,nt=numtype;wideuint v=value;
        int outer=0;
        do {next();outer++;}while(tok=='(');
        if(typeword()){
            char dummy[NAME_MAX+1];int ct=declarator(decltype(),dummy,1);
            need(')');
            if(ptr(ct)&&!*dummy&&(tok==STR||tok=='&'||tok==ID)){
                enter();pointerinit(off,ct,1);leave();
                while(--outer)need(')');
                return;
            }
        }
        pos=save;begin=b;end=en;tok='(';value=v;numtype=nt;
    }
    if(tok==STR){int base=types[t].base;if(!chartype(base)&&unqual(base)!=TY_VOID)fail("invalid string pointer initializer");int skip=inbody?jump(0):-1,at=ip;while(tok==STR){for(int i=begin+1;i<end-1;i++){int c=stringbyte(&i);byte(c);}next();}byte(0);if(skip>=0)patch(skip,ip);reloc(off,R_DCODE,at);dataval(off,4,constantoffset(TY_CHAR));return;}
    int address=accept('&');int depth=0;


    int psave=pos,pb=begin,pe=end,pnt=numtype;wideuint pv=value;
    while(tok=='('){next();depth++;}
    if(depth&&(tok!=ID||typeword())){pos=psave;begin=pb;end=pe;tok='(';value=pv;numtype=pnt;depth=0;}    if(tok==ID){char n[NAME_MAX+1];name(n);int local=findlocal(n),g=findglobal(n),f=findfn(n);if(local>=0){g=var[local].static_index;f=-1;if(g<0)fail("automatic variable is not a constant address");}if(f>=0){if(!cast&&!ptrcompat(t,pointer(fn[f].ftype)))fail("incompatible function pointer initializer");reloc(off,R_DFNADDR,f);return;}
        if(g>=0){int gt=var[VAR_MAX+g].type;uint add=0;int selected=0;
            while(tok=='['||tok=='.'||(tok==')'&&depth)){if(tok==')'){next();depth--;continue;}selected=1;if(accept('[')){if(types[gt].kind!=K_ARRAY)fail("constant subscript requires array");uint index=constint();need(']');gt=types[gt].base;add+=index*(uint)sizeof_type(gt);}else{next();if(!aggregate(gt))fail("constant member requires aggregate");char field[NAME_MAX+1];name(field);int owner=unqual(gt),j;for(j=0;j<nmembers;j++)if(members[j].owner==owner&&eq(members[j].name,field))break;if(j==nmembers||bitfield(members[j].type))fail("invalid constant member address");add+=members[j].offset;gt=qualify(members[j].type,types[gt].qual);}}
            while(depth&&tok==')'){next();depth--;}
            if(!address&&types[gt].kind==K_ARRAY)gt=types[gt].base;else if(!address)fail("nonconstant pointer initializer");(void)selected;
            if(!cast&&!ptrcompat(t,pointer(gt)))fail("incompatible global pointer initializer");add+=(uint)constantoffset(gt);reloc(off,R_DGLOBAL,g);dataval(off,4,add);return;}
        uint value;if(!address&&constlookup(n,&value)&&!value)return;fail("unknown pointer initializer symbol");}
    if(address)fail("global pointer initializer must be a symbol address");
    struct cval c=constexpr_eval(1,1);
    if(!scalar(c.t))fail("global pointer initializer requires a scalar constant");


    if(ptr(c.t)||integer_type(c.t)){dataval(off,4,(uint)c.v);return;}
    fail("global pointer initializer must be null, a constant or a symbol address");
}

static int aggregatevalue(void){
    int save=pos,b=begin,en=end,tk=tok,nt=numtype,oldip=ip,oldfix=nfixups,oldlocals=locals;wideuint vv=value;
    int t=TYPE(assign());
    pos=save;begin=b;end=en;tok=tk;numtype=nt;value=vv;ip=oldip;nfixups=oldfix;locals=oldlocals;
    return aggregate(t);
}
static void element(int v,int off,int t){
    int array=types[t].kind==K_ARRAY,i=0,n=0;
    if(tok=='{'||(!array&&!aggregate(t))||(array&&chartype(types[t].base)&&tok==STR)||(!array&&v>=0&&aggregatevalue())){initializer(v,off,t);return;}
    enter();
    for(;;){
        while(!array&&i<nmembers&&members[i].owner!=unqual(t))i++;
        int child=array?types[t].base:i<nmembers?members[i].type:-1;
        if(array?n==types[t].count:child<0||!types[child].complete||(n&&types[t].kind==K_UNION))break;
        if(n){
            int save=pos,b=begin,en=end,nt=numtype;wideuint vv=value;
            if(!accept(','))break;
            if(tok=='}'||tok=='['||tok=='.'){pos=save;begin=b;end=en;tok=',';numtype=nt;value=vv;break;}
        }
        element(v,off+(array?n*sizeof_type(child):(int)members[i].offset),child);n++;i++;
    }
    if(!n)fail("too many initializers");
    leave();
}
static void initializer(int v,int off,int t){enter();int kind=types[t].kind;
    if(kind==K_ARRAY&&chartype(types[t].base)&&tok==STR){int n=0,cap=types[t].count;while(tok==STR){for(int i=begin+1;i<end-1;i++){int c=stringbyte(&i);if(n==cap)fail("string initializer too long");initbyte(v,off+n++,types[t].base,c);}next();}if(n<cap)initbyte(v,off+n,types[t].base,0);}
    else if(accept('{')){if(kind==K_ARRAY){int n=0;uchar *seen=calloc((types[t].count+7)/8,1);if(!seen)fail("initializer out of memory");while(tok!='}'){if(accept('[')){uint k=constint();if(k>=(uint)types[t].count)fail("array designator out of range");n=k;need(']');need('=');}if(n==types[t].count||(seen[n/8]&(1u<<(n%8))))fail("duplicate or too many array initializers");seen[n/8]|=1u<<(n%8);element(v,off+n*sizeof_type(types[t].base),types[t].base);n++;if(!accept(','))break;}free(seen);}
        else if(aggregate(t)){int owner=unqual(t),i=0,n=0;uchar seen[(MEMBERS+7)/8]={0};while(tok!='}'){if(tok=='.'||tok=='['){int eo=off,et=t,first=1;while(tok=='.'||tok=='['){if(accept('[')){if(types[et].kind!=K_ARRAY)fail("designator requires array");uint k=constint();need(']');if(k>=(uint)types[et].count)fail("array designator out of range");eo+=k*sizeof_type(types[et].base);et=types[et].base;}else{next();if(!aggregate(et))fail("member designator requires aggregate");char field[NAME_MAX+1];name(field);int o=unqual(et),j;for(j=0;j<nmembers;j++)if(members[j].owner==o&&eq(members[j].name,field))break;if(j==nmembers)fail("unknown member designator");if(first){i=j;if(kind==K_UNION&&n)fail("duplicate or too many aggregate initializers");if(seen[i/8]&(1u<<(i%8)))fail("duplicate aggregate initializer");seen[i/8]|=1u<<(i%8);first=0;n++;}eo+=members[j].offset;et=members[j].type;}}need('=');if(!types[et].complete)fail("flexible member initializer");element(v,eo,et);if(first){i++;}}else{while(i<nmembers&&members[i].owner!=owner)i++;if(i==nmembers||(kind==K_UNION&&n)||(seen[i/8]&(1u<<(i%8))))fail("duplicate or too many aggregate initializers");seen[i/8]|=1u<<(i%8);if(!types[members[i].type].complete)fail("flexible member initializer");element(v,off+members[i].offset,members[i].type);i++;n++;}if(!accept(','))break;}}
        else{initializer(v,off,t);accept(',');}need('}');}
    else if(aggregate(t)){if(v<0)fail("global aggregate requires brace initializer");initaddr(v,off);byte(0x50);int e=assign();compatible(t,e);copyaggregate(t);}
    else if(kind==K_ARRAY)fail("array requires brace or string initializer");
    else if(v<0){if(ptr(t))pointerinit(off,t,0);else {struct cval c=constexpr_eval(1,1);wideuint n=cconvert(c,bitfield(t)?types[t].base:t,1).v;if(bitfield(t)){int z=types[t].size,shift=types[t].bitoff;uint mask=bitmask(t),old=0;for(int i=0;i<z;i++)old|=(uint)data[off+i]<<(8*i);if(types[t].base==TY_BOOL)n=!!n;dataval(off,z,(old&~(mask<<shift))|((n&mask)<<shift));}else dataval(off,sizeof_type(t),unqual(t)==TY_BOOL?!!n:n);}}
    else{initaddr(v,off);byte(0x50);int e=val(assign());compatible(t,e);convert(t,TYPE(e));store(t);}leave();
}
static int functiondecl(const char *s,int t,int st){
    int old=findfn(s),f=declarefn(s,t);
    if(st&&old>=0&&!fn[f].internal)fail("conflicting function linkage");
    if(st)fn[f].internal=1;
    return f;
}
static void globaldecl(int base,int t,char*s,int ext,int td,int st){do{
    if(td){newalias(s,t);if(tok=='=')fail("typedef initializer");}
    else if(types[t].kind==K_FUNC)functiondecl(s,t,st);
    else{t=completearray(t);int incomplete=types[t].kind==K_ARRAY&&!types[t].complete;
        if(incomplete&&!ext)fail("unsized tentative array unsupported");
        int z=incomplete?0:sizeof_type(t);uint hash=globalhash(t);int old=findglobal(s),g=linkglobal(s,z,hash?hash:1);struct variable*v=var+VAR_MAX+g;
        if(st&&old>=0&&!v->internal)fail("conflicting global linkage");if(st)v->internal=1;if(old<0||!incomplete)v->type=t;
        int initialized=tok=='=';
        if(ext&&!initialized){                      }
        else{if(initialized&&gstate[g]==2)fail("duplicate global definition");if(v->offset<0){ndata=alignup(ndata,4);if(z>DATA_MAX-ndata)fail("global data limit");v->offset=ndata;ndata+=z;ndata=alignup(ndata,4);}
            if(initialized){next();initializer(-1,v->offset,t);gstate[g]=2;}else if(!gstate[g])gstate[g]=1;}}

    if(!accept(','))break;t=declarator(base,s,0);}while(1);need(';');}
static int localdeclstart(void){return typeword()||word("typedef")||word("static")||word("extern")||word("auto")||word("register");}
static void localdecl(void){int td=keyword("typedef"),st=keyword("static"),ex=keyword("extern");if(!td&&!st&&!ex&&!keyword("auto"))keyword("register");if(td+st+ex>1)fail("conflicting storage class");int base=decltype();char s[NAME_MAX+1];if(accept(';')){if(!aggregate(base)&&types[base].kind!=K_ENUM)fail("empty declaration");return;}do{int t=declarator(base,s,0);if(td){newalias(s,t);continue;}if(ex||(!st&&types[t].kind==K_FUNC)){if(types[t].kind==K_FUNC)declarefn(s,t);else{t=completearray(t);int z=sizeof_type(t);uint h=globalhash(t);int g=linkglobal(s,z,h?h:1);struct variable*q=var+VAR_MAX+g;q->type=t;int v=variables;addvar(s,0,t);var[v].static_index=g;}if(accept('='))fail("block-scope extern initializer");continue;}
        t=completearray(t);int z=sizeof_type(t);if(st){uint h=globalhash(t);int g=hiddenglobal(s,z,h?h:1);struct variable*q=var+VAR_MAX+g;q->type=t;ndata=alignup(ndata,4);if(z>DATA_MAX-ndata)fail("static data limit");q->offset=ndata;ndata+=z;gstate[g]=2;int v=variables;addvar(s,0,t);var[v].static_index=g;if(accept('='))initializer(-1,q->offset,t);ndata=alignup(ndata,4);continue;}locals=alignup(locals+z,types[t].align);if(locals>LOCAL_MAX*4)fail("local stack limit");int v=variables;addvar(s,-locals,t);if(accept('=')){if(tok=='{'||types[t].kind==K_ARRAY)localzero(v,t);initializer(v,0,t);}}while(accept(','));need(';');}
static void function(void){
    if(keyword("_Static_assert")){staticassertion();return;}
    int ext=0,td=0,st=0,inl=0;for(;;){if(keyword("extern"))ext++;else if(keyword("typedef"))td++;else if(keyword("static"))st++;else if(keyword("inline"))inl++;else break;}if(ext+td+st>1||inl>1||(inl&&!st))fail("unsupported/conflicting storage class (inline requires static)");int base=decltype();if(accept(';')){if(ext||td||st||(!aggregate(base)&&types[base].kind!=K_ENUM))fail("empty declaration");return;}
    char s[NAME_MAX+1],names[ARG_MAX][NAME_MAX+1];int t=parse_decl(base,s,0,names);if(td||types[t].kind!=K_FUNC||tok==','){if(inl&&types[t].kind!=K_FUNC)fail("inline requires function");globaldecl(base,t,s,ext,td,st);return;}
    if(tok!=';'&&unspecified(t))t=functiontype(types[t].base,0,0,0);
    int ret=types[t].base,argc=types[t].count,f=functiondecl(s,t,st);
    if(accept(';'))return;if(fn[f].addr>=0)fail("duplicate function definition");variables=locals=scopebase=0;
    int off=8+(aggregate(ret)?4:0);for(int i=0;i<argc;i++){if(!names[i][0])fail("definition requires parameter names");addvar(names[i],off,rawparams[i]);off+=argbytes(rawparams[i]);if(off>4104)fail("argument storage limit");}
    deforder[ndefs++]=f;fn[f].addr=ip;currentret=ret;nlabels=ngotos=0;
    need('{');byte(0x55);byte(0x89);byte(0xe5);byte(0x81);byte(0xec);int alloc=ip;dword(0);int oldt=ntypes,oldm=nmembers,olda=naliases,oldc=nconstants;inbody=1;taglevel=1;
    while(tok!='}'){if(tok==END)fail("missing }");if(localdeclstart())localdecl();else stmt();}need('}');set32(alloc,alignup(locals,4));for(int i=0;i<ngotos;i++){int a=labels[gotos[i].label].addr;if(a<0)fail("undefined label");patch(gotos[i].at,a);}imm(0,0);epilogue();defend[f]=ip;variables=0;inbody=0;taglevel=0;ntypes=oldt;nmembers=oldm;naliases=olda;nconstants=oldc;
}





#define OH 24

#define RELSZ 12
static uint get32(const uchar*p){return (uint)p[0]|(uint)p[1]<<8|(uint)p[2]<<16|(uint)p[3]<<24;}
static void write32(uchar*p,uint n){for(int i=0;i<4;i++)p[i]=(uchar)(n>>(8*i));}
static void bytes(uchar*d,const uchar*s,int n){for(int i=0;i<n;i++)d[i]=s[i];}
static void objsym(uchar*p,int width,const char*name,int offset,int count,int mask){
    for(int i=0;i<width;i++)p[i]=0;
    for(int i=0;name[i];i++)p[i]=name[i];
    write32(p+width,offset);write32(p+width+4,count);write32(p+width+8,mask);
}


static int preceding(int at)
{
    int lo=0,hi=ndefs;
    while(lo<hi){int mid=(lo+hi)/2;if(fn[deforder[mid]].addr<=at)lo=mid+1;else hi=mid;}
    return lo-1;
}
static int compactaddr(int at,const int *removed)
{
    int pos=preceding(at);
    if(pos<0)return at;
    int f=deforder[pos];
    return at-removed[pos+(at>=defend[f])];
}
static int *dataorder,ndataorder,nzero;
static int dataoffset(int g){return var[VAR_MAX+g].offset;}
static int dataowner(int at)
{
    int lo=0,hi=ndataorder;
    while(lo<hi){int mid=(lo+hi)/2;if(dataoffset(dataorder[mid])<=at)lo=mid+1;else hi=mid;}
    if(!lo)fail("data without a symbol");
    return dataorder[lo-1];
}
static int address(int f){return fn[f].addr;}
static void sort(int *v,int n,int (*key)(int))
{
    for(int i=1;i<n;i++){int x=v[i],j=i;while(j&&key(v[j-1])>key(x)){v[j]=v[j-1];j--;}v[j]=x;}
}
static void linkorder(void)
{
    ndefs=ndataorder=0;dataorder=malloc((globals+1)*sizeof(int));if(!dataorder)fail("linker out of memory");
    for(int f=0;f<functions;f++)if(fn[f].addr>=0)deforder[ndefs++]=f;
    for(int g=0;g<globals;g++)if(dataoffset(g)>=0)dataorder[ndataorder++]=g;
    sort(deforder,ndefs,address);sort(dataorder,ndataorder,dataoffset);
    for(int i=0;i<ndefs;i++)defend[deforder[i]]=i+1<ndefs?fn[deforder[i+1]].addr:ip;
}
static void compactdata(const int *live)
{
    uchar *old=malloc(ndata+1),*initialized=calloc(globals+1,1);int *shift=calloc(globals+1,sizeof(int));
    if(!old||!initialized||!shift)fail("linker out of memory");
    bytes(old,data,ndata);
    for(int i=0;i<nfixups;i++)if(fixups[i].kind>=R_DGLOBAL)initialized[dataowner(fixups[i].at)]=1;
    int out=0;
    for(int zero=0;zero<2;zero++){
        for(int i=0;i<ndataorder;i++){
            int g=dataorder[i],from=dataoffset(g),to=i+1<ndataorder?dataoffset(dataorder[i+1]):ndata;
            for(int j=from;j<to&&!initialized[g];j++)if(old[j])initialized[g]=1;
            if(!live[g]||initialized[g]==zero)continue;
            shift[g]=out-from;bytes(data+out,old+from,to-from);out=alignup(out+to-from,4);
        }
        if(!zero)nzero=out;
    }
    for(int i=0;i<nfixups;i++)if(fixups[i].kind>=R_DGLOBAL)fixups[i].at+=shift[dataowner(fixups[i].at)];
    for(int g=0;g<globals;g++)if(dataoffset(g)>=0)var[VAR_MAX+g].offset=live[g]?dataoffset(g)+shift[g]:-1;
    nzero=out-nzero;ndata=out;free(old);free(initialized);free(shift);
}
static int startsymbol(const char *s){return eq(s,"main")||eq(s,"__mx_init")||eq(s,"__mx_finish");}
static void prune(int linking)
{
    int *map=calloc(functions+1,sizeof(int)),*removed=calloc(ndefs+1,sizeof(int)),*live=calloc(globals+1,sizeof(int));
    if(!map||!removed||!live)fail("object compaction out of memory");
    for(int f=0;f<functions;f++)map[f]=!fn[f].internal&&(linking?startsymbol(fn[f].name):fn[f].addr>=0);
    int changed;
    do{
        changed=0;
        for(int i=0;i<nfixups;i++){
            int k=fixups[i].kind,target=fixups[i].target;
            if(k<R_DGLOBAL){
                int pos=preceding(fixups[i].at);
                if(pos>=0&&!map[deforder[pos]]&&fixups[i].at<defend[deforder[pos]])continue;
            }else if(linking&&!live[dataowner(fixups[i].at)])continue;
            if(k==R_GLOBAL||k==R_DGLOBAL){if(!live[target]){live[target]=1;changed=1;}continue;}
            if(k==R_CODE||k==R_DCODE){
                int pos=preceding(target);
                if(pos<0||target>=defend[deforder[pos]])continue;
                target=deforder[pos];
            }else if(k!=R_CALL&&k!=R_FNADDR&&k!=R_DFNADDR)continue;
            if(!map[target]){map[target]=1;changed=1;}
        }
    }while(changed);
    for(int j=0;j<ndefs;j++){
        int f=deforder[j];
        removed[j+1]=removed[j]+(map[f]?0:defend[f]-fn[f].addr);
    }
    int count=0;
    for(int f=0;f<functions;f++)map[f]=map[f]?count++:-1;
    int out=0;
    for(int i=0;i<nfixups;i++){
        int k=fixups[i].kind,at=fixups[i].at;
        if(k<R_DGLOBAL){
            int pos=preceding(at);
            if(pos>=0&&map[deforder[pos]]<0&&at<defend[deforder[pos]])continue;
            fixups[i].at=compactaddr(at,removed);
        }else if(linking&&!live[dataowner(at)])continue;
        if(k==R_CODE||k==R_DCODE)fixups[i].target=compactaddr(fixups[i].target,removed);
        if(k==R_CALL||k==R_FNADDR||k==R_DFNADDR)fixups[i].target=map[fixups[i].target];
        fixups[out++]=fixups[i];
    }
    nfixups=out;if(linking)compactdata(live);
    int start=HEADER,dest=HEADER;
    for(int j=0;j<ndefs;j++){
        int f=deforder[j],at=fn[f].addr;
        if(map[f]<0){bytes(image+dest,image+start,at-start);dest+=at-start;start=defend[f];}
        else fn[f].addr-=removed[j];
    }
    bytes(image+dest,image+start,ip-start);ip=dest+ip-start;
    for(int f=0;f<functions;f++)if(map[f]>=0)fn[map[f]]=fn[f];
    functions=count;free(removed);free(map);free(live);
}
static int makeobj(void)
{
    prune(0);
    int width=32;
    for(int i=0;i<functions;i++)if(len(fn[i].name)>=32)width=64;
    for(int i=0;i<globals;i++)if(len(var[VAR_MAX+i].name)>=32)width=64;
    int text=ip-HEADER,n=OH+text+ndata+(functions+globals)*(width+12)+nfixups*RELSZ;
    if(n>IMAGE_MAX)fail("object exceeds file limit");
    bytes(object,(const uchar*)(width==32?"MXO3":"MXO4"),4);write32(object+4,text);write32(object+8,ndata);
    write32(object+12,functions);write32(object+16,globals);write32(object+20,nfixups);
    uchar*p=object+OH;bytes(p,image+HEADER,text);p+=text;bytes(p,data,ndata);p+=ndata;
    for(int i=0;i<functions;i++,p+=(width+12))objsym(p,width,fn[i].name,fn[i].addr<0?-1:fn[i].addr-HEADER,(fn[i].argc<0?ARG_ANY:fn[i].argc)|(fn[i].internal?0x80000000u:0),fn[i].mask);
    for(int i=0;i<globals;i++,p+=(width+12))objsym(p,width,var[VAR_MAX+i].name,var[VAR_MAX+i].offset,gbytes[i]|(var[VAR_MAX+i].internal?0x80000000u:0)|(gstate[i]==1?0x40000000u:0),ghash[i]);
    for(int i=0;i<nfixups;i++,p+=RELSZ){
        write32(p,fixups[i].at-(fixups[i].kind>=R_DGLOBAL?0:HEADER));write32(p+4,fixups[i].kind);
        write32(p+8,fixups[i].target-((fixups[i].kind==R_CODE||fixups[i].kind==R_DCODE)?HEADER:0));
    }
    return n;
}
static void checksymbol(const uchar*p,int width){
    if(!alpha(p[0]))fail("invalid object symbol");
    int i=1;
    while(i<width&&p[i]){if(!alpha(p[i])&&!digit(p[i]))fail("invalid object symbol");i++;}
    if(i==width)fail("unterminated object symbol");
}
static void markreloc(uchar *seen,uint at){for(uint i=at;i<at+4;i++){uint mask=1u<<(i&7);if(seen[i>>3]&mask)fail("overlapping relocations");seen[i>>3]|=mask;}}
static void addobject(int n)
{
    if(n<OH||object[0]!='M'||object[1]!='X'||object[2]!='O'||(object[3]!='3'&&object[3]!='4'))fail("invalid MXO3 object");
    int width=object[3]=='3'?32:64;
    uint text=get32(object+4),ds=get32(object+8),nf=get32(object+12),ng=get32(object+16),nr=get32(object+20);
    if(text>IMAGE_MAX-HEADER||ds>DATA_MAX||ds%4||nf>FUN_MAX||ng>GLOBAL_MAX||nr>FIXUP_MAX||
       OH+text+ds+(nf+ng)*(width+12)+nr*RELSZ!=(uint)n||text>(uint)(IMAGE_MAX-ip)||ds>(uint)(DATA_MAX-ndata)||nr>(uint)(FIXUP_MAX-nfixups))fail("object size or limit mismatch");
    int textbase=ip,dbase=ndata;
    int *fm=malloc((nf?nf:1)*sizeof(int)),*gm=malloc((ng?ng:1)*sizeof(int));
    uchar *seen=calloc((text+ds+7)/8+1,1);if(!fm||!gm||!seen)fail("linker out of memory");
    uchar*p=object+OH;bytes(image+ip,p,text);ip+=text;p+=text;bytes(data+ndata,p,ds);ndata+=ds;p+=ds;
    for(uint i=0;i<nf;i++,p+=(width+12)){
        checksymbol(p,width);uint offset=get32(p+width),argc=get32(p+width+4),mask=get32(p+width+8);
        int internal=argc>>31;argc&=0x7fffffffu;
        if(argc>ARG_ANY||!mask||(offset!=0xffffffffu&&offset>=text))fail("invalid function symbol");
        if(argc==ARG_ANY)argc=-1;
        int f=internal?hiddenfn((char*)p,argc,mask):funcs((char*)p,argc,mask);fm[i]=f;
        if(offset!=0xffffffffu){if(fn[f].addr>=0)failname("duplicate function definition",(char*)p);fn[f].addr=textbase+offset;}
    }
    for(uint i=0;i<ng;i++,p+=(width+12)){
        checksymbol(p,width);uint offset=get32(p+width),count=get32(p+width+4);
        int internal=count>>31,tentative=!!(count&0x40000000u);count&=0x3fffffffu;
        if(count>DATA_MAX||!get32(p+width+8)||(!count&&offset!=0xffffffffu)||(tentative&&offset==0xffffffffu))fail("invalid global symbol");
        int g=internal?hiddenglobal((char*)p,count,get32(p+width+8)):linkglobal((char*)p,count,get32(p+width+8));gm[i]=g;
        if(offset!=0xffffffffu){
            if(offset%4||offset>ds||(uint)gbytes[g]>ds-offset)fail("invalid global offset");
            if(!tentative&&gstate[g]==2)failname("duplicate global definition",(char*)p);
            if(!gstate[g]||!tentative){var[VAR_MAX+g].offset=dbase+offset;gstate[g]=tentative?1:2;}
        }
    }
    for(uint i=0;i<nr;i++,p+=RELSZ){
        uint at=get32(p),kind=get32(p+4),target=get32(p+8);
        if(kind>=R_DGLOBAL){if(ds<4||at>ds-4)fail("invalid data relocation offset");}else{
            if(text<4||!at||at>text-4)fail("invalid relocation offset");int opcode=image[textbase+at-1];if(kind==R_CALL?opcode!=0xe8:opcode<0xb8||opcode>0xbf)fail("invalid relocation instruction");}
        uint location=(kind>=R_DGLOBAL?dbase:textbase)+at;
        markreloc(seen,at+(kind>=R_DGLOBAL?text:0));
        if((kind==R_CALL||kind==R_FNADDR||kind==R_DFNADDR)&&target<nf)target=fm[target];
        else if((kind==R_GLOBAL||kind==R_DGLOBAL)&&target<ng)target=gm[target];
        else if((kind==R_CODE||kind==R_DCODE)&&target<text)target+=textbase;
        else fail("invalid relocation target");
        reloc(location,kind,target);
    }
    free(seen);free(gm);free(fm);
}
static void elf(void)
{
    int f=findfn("main");if(f<0||fn[f].addr<0||fn[f].internal)fail("missing external main");
    int n=fn[f].argc,params[3]={TY_INT,pointer(pointer(TY_CHAR)),pointer(pointer(TY_CHAR))};
    if((n!=0&&n!=2&&n!=3)||fn[f].mask!=signature(TY_INT,n,params,0))fail("expected int main(void), main(int,char**) or main(int,char**,char**)");
    int init=findfn("__mx_init"),fini=findfn("__mx_finish");
    if(init>=0||fini>=0){int pi[1]={pointer(pointer(TY_CHAR))},pf[1]={TY_INT};if(init<0||fini<0||fn[init].addr<0||fn[fini].addr<0||fn[init].mask!=signature(TY_VOID,1,pi,0)||fn[fini].mask!=signature(TY_VOID,1,pf,0))fail("invalid libc startup hooks");}
    int entry=ip;
    if(init>=0){byte(0x8b);byte(0x44);byte(0x24);byte(8);byte(0x50);call(fn[init].addr);byte(0x83);byte(0xc4);byte(4);}

    if(n){byte(0x8b);byte(0x04);byte(0x24);byte(0x8b);byte(0x4c);byte(0x24);byte(4);if(n==3){byte(0x8b);byte(0x54);byte(0x24);byte(8);byte(0x52);}byte(0x51);byte(0x50);}
    call(fn[f].addr);if(n){byte(0x83);byte(0xc4);byte(n*4);}if(fini>=0){byte(0x50);call(fn[fini].addr);byte(0x58);}byte(0x89);byte(0xc3);imm(0,EXIT);trap();byte(0x0f);byte(0x0b);
    int textend=ip,dbase=(ip+4095)&~4095;
    if(ndata&&ndata-nzero>IMAGE_MAX-dbase)fail("linked executable exceeds file limit");
    for(int i=0;i<nfixups;i++){
        int at=fixups[i].at,t=fixups[i].target;
        if(fixups[i].kind>=R_DGLOBAL){uint addr;if(fixups[i].kind==R_DGLOBAL){int off=var[VAR_MAX+t].offset;if(off<0)fail("declared global not defined");addr=BASE+dbase+off;}else if(fixups[i].kind==R_DFNADDR){if(fn[t].addr<0)fail("declared function not defined");addr=BASE+fn[t].addr;}else addr=BASE+t;write32(data+at,addr+get32(data+at));}
        else if(fixups[i].kind==R_CALL){if(fn[t].addr<0)fail("declared function not defined");patch(at,fn[t].addr);}
        else if(fixups[i].kind==R_FNADDR){if(fn[t].addr<0)fail("declared function not defined");set32(at,BASE+fn[t].addr);}
        else if(fixups[i].kind==R_GLOBAL){int off=var[VAR_MAX+t].offset;if(off<0)fail("declared global not defined");set32(at,BASE+dbase+off);}
        else set32(at,BASE+t);
    }
    image[0]=0x7f;image[1]='E';image[2]='L';image[3]='F';image[4]=1;image[5]=1;image[6]=1;
    set16(16,2);set16(18,3);set32(20,1);set32(24,BASE+entry);set32(28,52);
    set16(40,52);set16(42,32);set16(44,ndata?2:1);
    set32(52,1);set32(60,BASE);set32(64,BASE);set32(68,textend);set32(72,textend);set32(76,5);set32(80,4096);
    if(ndata){
        set32(84,1);set32(88,dbase);set32(92,BASE+dbase);set32(96,BASE+dbase);set32(100,ndata-nzero);set32(104,ndata);set32(108,6);set32(112,4096);
        while(ip<dbase)byte(0);
        for(int i=0;i<ndata-nzero;i++)byte(data[i]);
    }
}
static int inputfile(const char*path,uchar*buf,int cap){
    struct stat st;
    if(stat(path,&st)<0||st.type!=REG||st.size<0||st.size>cap)fail("invalid input file or size");
    int f=open(path,RD),n=0,r=0;if(f<0)fail("cannot open input");
    while(n<cap&&(r=read(f,buf+n,cap-n))>0)n+=r;
    uchar extra;if(n==cap)r=read(f,&extra,1);
    if(close(f)<0||r!=0||n!=st.size)fail("cannot read input");
    return n;
}



#define ARCH_MEMBERS 256
#define ARCH_INPUTS 32
static int isarchive(const uchar *b,int n){return n>=8&&b[0]=='M'&&b[1]=='X'&&b[2]=='L'&&b[3]=='1';}
static int objectshape(const uchar*b,int n){
    if(n<OH||b[0]!='M'||b[1]!='X'||b[2]!='O'||(b[3]!='3'&&b[3]!='4'))fail("invalid archive object");
    int width=b[3]=='3'?32:64;
    uint text=get32(b+4),ds=get32(b+8),nf=get32(b+12),ng=get32(b+16),nr=get32(b+20);
    if(text>IMAGE_MAX-HEADER||ds>DATA_MAX||ds%4||nf>FUN_MAX||ng>GLOBAL_MAX||nr>FIXUP_MAX||OH+text+ds+(nf+ng)*(width+12)+nr*RELSZ!=(uint)n)fail("invalid archive member size");
    const uchar*p=b+OH+text+ds;
    for(uint i=0;i<nf+ng;i++,p+=(width+12)){checksymbol(p,width);uint off=get32(p+width),v=get32(p+width+4),h=get32(p+width+8);if(!h)fail("invalid archive symbol type");if(i<nf){if((v&0x7fffffffu)>ARG_ANY||(off!=0xffffffffu&&off>=text))fail("invalid archive function");}else{uint z=v&0x3fffffffu;if(z>DATA_MAX||((v&0x40000000u)&&off==0xffffffffu)||(off!=0xffffffffu&&(!z||off%4||off>ds||z>ds-off)))fail("invalid archive global");}}
    uchar *seen=calloc((text+ds+7)/8+1,1);if(!seen)fail("archive validation out of memory");
    for(uint i=0;i<nr;i++,p+=RELSZ){uint at=get32(p),k=get32(p+4),t=get32(p+8);if(k>=R_DGLOBAL){if(ds<4||at>ds-4)fail("invalid archive data relocation");}else{if(!at||text<4||at>text-4)fail("invalid archive text relocation");int op=b[OH+at-1];if(k==R_CALL?op!=0xe8:op<0xb8||op>0xbf)fail("invalid archive relocation opcode");}
        if(!((k==R_CALL||k==R_FNADDR||k==R_DFNADDR)&&t<nf)&&!((k==R_GLOBAL||k==R_DGLOBAL)&&t<ng)&&!((k==R_CODE||k==R_DCODE)&&t<text))fail("invalid archive relocation target");markreloc(seen,at+(k>=R_DGLOBAL?text:0));}
    free(seen);
    return OH+text+ds;
}
static int needsymbol(const char*s,int global){
    int v=global?findglobal(s):findfn(s);if(!global&&eq(s,"main")&&(v<0||fn[v].addr<0))return 1;
    if(v<0||(global?var[VAR_MAX+v].offset>=0:fn[v].addr>=0))return 0;
    for(int i=0;i<nfixups;i++){int k=fixups[i].kind;if(fixups[i].target==v&&(global?(k==R_GLOBAL||k==R_DGLOBAL):(k==R_CALL||k==R_FNADDR||k==R_DFNADDR)))return 1;}return 0;
}
static int memberneeded(const uchar*b,int n){int sym=objectshape(b,n),width=b[3]=='3'?32:64;uint nf=get32(b+12),ng=get32(b+16);const uchar*p=b+sym;for(uint i=0;i<nf+ng;i++,p+=(width+12))if(get32(p+width)!=0xffffffffu&&!(get32(p+width+4)&0x80000000u)&&needsymbol((const char*)p,i>=nf))return 1;return 0;}
static int archivepass(const uchar*b,int n,uchar*loaded){
    if(!isarchive(b,n))fail("invalid MXL1 archive");uint count=get32(b+4);if(!count||count>ARCH_MEMBERS)fail("archive member limit");int at=8,changed=0;
    for(uint i=0;i<count;i++){if(n-at<4)fail("truncated archive");uint z=get32(b+at);at+=4;if(z>(uint)(n-at)||z<OH)fail("invalid archive member extent");if(!loaded[i]&&memberneeded(b+at,z)){bytes(object,b+at,z);addobject(z);loaded[i]=1;changed=1;}at+=z;}
    if(at!=n)fail("trailing archive bytes");return changed;
}
static int makearchive(int first,int last,char**av,uchar*b){int count=last-first,at=8;if(count<1||count>ARCH_MEMBERS)fail("archive member limit");bytes(b,(const uchar*)"MXL1",4);write32(b+4,count);
    for(int i=first;i<last;i++){int z=inputfile(av[i],object,IMAGE_MAX);objectshape(object,z);if(z>IMAGE_MAX-at-4)fail("archive exceeds file limit");write32(b+at,z);at+=4;bytes(b+at,object,z);at+=z;}return at;}
static void linkinputs(int first,int last,char**av){
    int count=0,which[ARCH_INPUTS];uchar (*loaded)[ARCH_MEMBERS]=calloc(ARCH_INPUTS,ARCH_MEMBERS);if(!loaded)fail("archive out of memory");
    for(int i=first;i<last;i++){int n=inputfile(av[i],object,IMAGE_MAX);if(isarchive(object,n)){if(count==ARCH_INPUTS)fail("archive input limit");which[count++]=i;}else addobject(n);}
    if(!count){free(loaded);return;}uchar*b=malloc(IMAGE_MAX);if(!b)fail("archive out of memory");int changed;
    do{changed=0;for(int i=0;i<count;i++){int n=inputfile(av[which[i]],b,IMAGE_MAX);changed|=archivepass(b,n,loaded[i]);}}while(changed);free(b);free(loaded);
}

#define PP_MACROS 1024
#define PP_TOKENS 65536
#define PP_ARGS 32
#define PP_INCLUDE 16
#define PP_PATH 192
#define PP_ARENA 262144
struct ppt { const char *s; int n, ws, line, pasteop; uint hide[PP_MACROS/32]; };
struct ppv { struct ppt *p; int n,cap; };
struct ppm { char name[64]; int active, fun, argc, variadic; char (*args)[32]; struct ppv body; };
static struct ppm ppmac[PP_MACROS];
static int ppnm,ppused,ppoutn,ppsteps;
static char *ppout, *pparena;
static const char *ppdirs[32];static int ppnd;
static const char *ppfile,*ppphysical;static int ppline;
static uint pponce[128];static int ppnonce;
static void pperr(const char *s){put(2,"kcc: ");put(2,ppfile?ppfile:"<command line>");put(2,":");number(2,ppline);put(2,": ");put(2,s);put(2,"\n");exit(1);}
static void *ppalloc(uint n){void*p=malloc(n);if(!p)pperr("preprocessor out of memory");return p;}
static void ppcopy(char*d,const char*s,int n){for(int i=0;i<n;i++)d[i]=s[i];}
static char *ppsave(const char*s,int n){if(n>=PP_ARENA-ppused)pperr("macro expansion text limit");char*d=pparena+ppused;ppused+=n+1;ppcopy(d,s,n);d[n]=0;return d;}
static int ppiseq(struct ppt t,const char*s){int n=len(s);if(t.n!=n)return 0;for(int i=0;i<n;i++)if(t.s[i]!=s[i])return 0;return 1;}
static int ppid(struct ppt t){return t.n&&alpha(t.s[0]);}
static struct ppt pptok(const char*s,int n,int ws,int line){struct ppt t={.s=s,.n=n,.ws=ws,.line=line};return t;}
static void ppreserve(struct ppv*v,int n){if(n>PP_TOKENS)pperr("preprocessor token limit");if(n<=v->cap)return;int cap=v->cap?v->cap:16;while(cap<n)cap*=2;struct ppt*p=realloc(v->p,cap*sizeof(*p));if(!p)pperr("preprocessor out of memory");v->p=p;v->cap=cap;}
static void pppush(struct ppv*v,struct ppt t){ppreserve(v,v->n+1);v->p[v->n++]=t;}
static void ppfree(struct ppv*v){free(v->p);*v=(struct ppv){0};}
static void ppslice(struct ppv*v,const struct ppv*s,int lo,int hi){for(int i=lo;i<hi;i++)pppush(v,s->p[i]);}
static void ppreplace(struct ppv*v,int lo,int hi,const struct ppv*r){int old=v->n,d=r->n-(hi-lo);ppreserve(v,old+d);if(d>0){for(int i=old-1;i>=hi;i--)v->p[i+d]=v->p[i];}else for(int i=hi;i<old;i++)v->p[i+d]=v->p[i];for(int i=0;i<r->n;i++)v->p[lo+i]=r->p[i];v->n=old+d;}
static int ppwidth(const char*s,int n){if(n<1)return 0;int c=*s,i=1;
 if(alpha(c)){while(i<n&&(alpha(s[i])||digit(s[i])))i++;}
 else if(digit(c)||(c=='.'&&n>1&&digit(s[1]))){while(i<n&&(alpha(s[i])||digit(s[i])||s[i]=='.'||((s[i]=='+'||s[i]=='-')&&(s[i-1]=='e'||s[i-1]=='E'||s[i-1]=='p'||s[i-1]=='P'))))i++;}
 else if(c=='\''||c=='"'){for(;i<n;i++){if(s[i]=='\\'){if(++i>=n)break;}else if(s[i]==c)return i+1;else if(s[i]=='\n')break;}pperr("unterminated preprocessing literal");}
 else if(n>=3&&((c=='.'&&s[1]=='.'&&s[2]=='.')||((c=='<'||c=='>')&&s[1]==c&&s[2]=='=')))i=3;
 else if(n>=2){int d=s[1];if((c=='#'&&d=='#')||(c=='-'&&d=='>')||((c=='+'||c=='-'||c=='&'||c=='|'||c=='<'||c=='>')&&d==c)||((c=='+'||c=='-'||c=='*'||c=='/'||c=='%'||c=='&'||c=='|'||c=='^'||c=='<'||c=='>'||c=='='||c=='!')&&d=='='))i=2;}
 return i;}
static void pplex(struct ppv*v,const char*s,int n,int line){int i=0,ws=0;while(i<n){if(space(s[i])||s[i]=='\v'||s[i]=='\f'){ws=1;if(s[i]=='\n')line++;i++;continue;}int z=ppwidth(s+i,n-i);pppush(v,pptok(s+i,z,ws,line));i+=z;ws=0;}}
static int ppfind(struct ppt t){if(ppid(t))for(int i=0;i<ppnm;i++)if(ppmac[i].active&&ppiseq(t,ppmac[i].name))return i;return -1;}
static int ppbuiltin(struct ppt t){return ppiseq(t,"__LINE__")||ppiseq(t,"__FILE__")||ppiseq(t,"__XII__")||ppiseq(t,"__KCC__");}
static int ppdefined(struct ppt t){return ppfind(t)>=0||ppbuiltin(t);}
static int ppparam(struct ppm*m,struct ppt t){for(int i=0;i<m->argc;i++)if(ppiseq(t,m->args[i]))return i;return -1;}
static void ppname(char*s,struct ppt t){if(!ppid(t)||t.n>31)pperr("invalid macro identifier");ppcopy(s,t.s,t.n);s[t.n]=0;}
static void ppdefine(struct ppv*v,int first){if(first>=v->n)pperr("missing macro name");struct ppt name=v->p[first++];if(ppbuiltin(name))pperr("cannot redefine builtin macro");if(!ppid(name)||name.n>=64)pperr("invalid macro identifier");int old=ppfind(name),id=old;struct ppm m={0};char names[PP_ARGS][32];m.args=names;m.active=1;ppcopy(m.name,name.s,name.n);m.name[name.n]=0;
 if(first<v->n&&ppiseq(v->p[first],"(")&&!v->p[first].ws){m.fun=1;first++;if(first<v->n&&!ppiseq(v->p[first],")")){for(;;){if(first>=v->n||m.argc==PP_ARGS)pperr("macro parameter limit");struct ppt t=v->p[first++];if(ppiseq(t,"...")){m.variadic=1;copyname(m.args[m.argc++],"__VA_ARGS__");break;}if(ppparam(&m,t)>=0)pperr("duplicate macro parameter");ppname(m.args[m.argc++],t);if(first>=v->n||!ppiseq(v->p[first],","))break;first++;}}
 if(first>=v->n||!ppiseq(v->p[first++],")"))pperr("invalid macro parameter list");}
 for(int i=first;i<v->n;i++){struct ppt t=v->p[i];if(ppiseq(t,"##")&&(i==first||i==v->n-1))pperr("## at replacement boundary");if(m.fun&&ppiseq(t,"#")&&(i+1==v->n||ppparam(&m,v->p[i+1])<0))pperr("# requires macro parameter");pppush(&m.body,t);}
 if(old>=0){struct ppm*q=ppmac+old;int same=q->fun==m.fun&&q->argc==m.argc&&q->variadic==m.variadic&&q->body.n==m.body.n;for(int i=0;same&&i<m.argc;i++)same=eq(q->args[i],m.args[i]);for(int i=0;same&&i<m.body.n;i++){struct ppt a=q->body.p[i],b=m.body.p[i];same=a.n==b.n;for(int j=0;same&&j<a.n;j++)same=a.s[j]==b.s[j];}if(!same)pperr("incompatible macro redefinition");ppfree(&m.body);return;}
 if(ppnm==PP_MACROS)pperr("macro definition limit");id=ppnm++;m.args=0;if(m.argc){m.args=ppalloc(m.argc*32);for(int i=0;i<m.argc;i++)copyname(m.args[i],names[i]);}for(int i=0;i<m.body.n;i++){struct ppt*t=m.body.p+i;char*s=ppalloc(t->n+1);ppcopy(s,t->s,t->n);s[t->n]=0;t->s=s;}ppmac[id]=m;}
static void ppundef(struct ppt t){if(!ppid(t)||ppbuiltin(t))pperr("invalid undef");int i=ppfind(t);if(i>=0){struct ppm*m=ppmac+i;for(int j=0;j<m->body.n;j++)free((void*)m->body.p[j].s);ppfree(&m->body);free(m->args);m->args=0;m->active=0;}}
static struct ppt ppnumber(int n,int line){char b[16];int j=16;do{b[--j]='0'+n%10;n/=10;}while(n);return pptok(ppsave(b+j,16-j),16-j,0,line);}
static struct ppt ppquote(const char*s,int n,int line){if(n>PP_ARENA/2-2)pperr("stringize limit");char*b=ppalloc(2*n+3);int k=0;b[k++]='"';for(int i=0;i<n;i++){if(s[i]=='"'||s[i]=='\\')b[k++]='\\';b[k++]=s[i];}b[k++]='"';struct ppt t=pptok(ppsave(b,k),k,0,line);free(b);return t;}
static struct ppt ppstringize(struct ppv*v,int line){int n=0;for(int i=0;i<v->n;i++){if(v->p[i].n>PP_ARENA-n-1)pperr("stringize limit");n+=v->p[i].n+1;}char*b=ppalloc(n+1);int k=0;for(int i=0;i<v->n;i++){struct ppt t=v->p[i];if(i&&t.ws)b[k++]=' ';ppcopy(b+k,t.s,t.n);k+=t.n;}struct ppt t=ppquote(b,k,line);free(b);return t;}
static void pphide(struct ppt*t,struct ppt at,int id){for(int i=0;i<PP_MACROS/32;i++)t->hide[i]|=at.hide[i];t->hide[id/32]|=1u<<(id%32);t->line=at.line;}
static void ppexpand(struct ppv*v,int depth){if(depth>24)pperr("macro nesting limit");for(int i=0;i<v->n;){struct ppt at=v->p[i];int id=ppfind(at);if(++ppsteps>3000000)pperr("macro expansion work limit");
 if(ppbuiltin(at)){struct ppt t=ppiseq(at,"__FILE__")?ppquote(ppfile,len(ppfile),at.line):ppnumber(ppiseq(at,"__LINE__")?at.line:1,at.line);t.ws=at.ws;v->p[i++]=t;continue;}
 if(id<0||(at.hide[id/32]&(1u<<(id%32)))){i++;continue;}struct ppm*m=ppmac+id;int hi=i+1;
 if(m->fun&&(hi==v->n||!ppiseq(v->p[hi],"("))){i++;continue;}
 struct ppv *raw=calloc(PP_ARGS,sizeof(*raw)),*expanded=calloc(PP_ARGS,sizeof(*expanded)),r={0},paste={0};if(!raw||!expanded)pperr("macro argument allocation failed");int nargs=0;
 if(m->fun){hi++;int lo=hi,par=0,closed=0;
 for(;hi<v->n;hi++){struct ppt t=v->p[hi];int comma=ppiseq(t,",")&&!par&&(!m->variadic||nargs<m->argc-1);if((ppiseq(t,")")&&!par)||comma){if(nargs>=PP_ARGS)pperr("macro argument limit");ppslice(raw+nargs++,v,lo,hi);lo=hi+1;if(!comma){hi++;closed=1;break;}}else if(ppiseq(t,"("))par++;else if(ppiseq(t,")"))par--;}
 if(!closed)pperr("unterminated macro call");for(int k=0;k<PP_MACROS/32;k++)at.hide[k]&=v->p[hi-1].hide[k];if(!m->argc&&nargs==1&&!raw[0].n)nargs=0;if(m->variadic&&nargs==m->argc-1)nargs++;if(nargs!=m->argc)pperr("wrong macro argument count");}
 for(int j=0;j<m->body.n;j++){struct ppt t=m->body.p[j];int a=ppparam(m,t);if(m->fun&&ppiseq(t,"#")){a=ppparam(m,m->body.p[++j]);t=ppstringize(raw+a,at.line);pppush(&r,t);continue;}
 if(a>=0){int pasted=(j&&ppiseq(m->body.p[j-1],"##"))||(j+1<m->body.n&&ppiseq(m->body.p[j+1],"##"));struct ppv*q=raw+a;
 if(!pasted){if(!expanded[a].cap){ppreserve(expanded+a,1);ppslice(expanded+a,q,0,q->n);ppexpand(expanded+a,depth+1);}q=expanded+a;}if(!q->n&&pasted)pppush(&r,pptok("",0,0,at.line));else ppslice(&r,q,0,q->n);}
 else {t.pasteop=ppiseq(t,"##");pppush(&r,t);}}
 for(int j=0;j<r.n;j++){struct ppt t=r.p[j];if(t.pasteop){if(!paste.n||j+1==r.n)pperr("invalid token paste");struct ppt a=paste.p[--paste.n],b=r.p[++j];if(!a.n)t=b;else if(!b.n)t=a;else{if(a.n+b.n>4096)pperr("pasted token too long");char *tmp=ppalloc(a.n+b.n);ppcopy(tmp,a.s,a.n);ppcopy(tmp+a.n,b.s,b.n);if(ppwidth(tmp,a.n+b.n)!=a.n+b.n)pperr("invalid pasted token");t=pptok(ppsave(tmp,a.n+b.n),a.n+b.n,a.ws,at.line);free(tmp);for(int k=0;k<PP_MACROS/32;k++)t.hide[k]=a.hide[k]&b.hide[k];}pppush(&paste,t);}else pppush(&paste,t);}
 r.n=0;for(int j=0;j<paste.n;j++)if(paste.p[j].n){struct ppt t=paste.p[j];t.pasteop=0;pphide(&t,at,id);if(!r.n)t.ws=at.ws;pppush(&r,t);}ppreplace(v,i,hi,&r);
 for(int j=0;j<nargs;j++){ppfree(raw+j);ppfree(expanded+j);}free(raw);free(expanded);ppfree(&r);ppfree(&paste);
 }}
static void ppemit(const char*s,int n){if(n>SOURCE_MAX-ppoutn)pperr("preprocessed source exceeds 256 KiB");ppcopy(ppout+ppoutn,s,n);ppoutn+=n;ppout[ppoutn]=0;}
static void ppflush(struct ppv*v){if(v->n){ppexpand(v,0);for(int i=0;i<v->n;i++){if(i&&v->p[i].line>v->p[i-1].line)ppemit("\n",1);ppemit(v->p[i].s,v->p[i].n);ppemit(" ",1);}ppemit("\n",1);v->n=0;}ppused=0;}


typedef unsigned long long ppuint;
struct ppval { ppuint v; int uns; };
struct ppexpr { struct ppv *tokens; int i,depth; };
static ppuint ppdivide(ppuint a,ppuint b,ppuint *rem){ppuint q=0,r=0;for(int i=63;i>=0;i--){int carry=(int)(r>>63);r=(r<<1)|((a>>i)&1);if(carry||r>=b){r-=b;q|=1ull<<i;}}if(rem)*rem=r;return q;}
static ppuint ppmagnitude(ppuint a){return a>>63?0ull-a:a;}
static struct ppval ppconstant(struct ppt t){
 if(t.s[0]=='\''){if(t.n>=SOURCE_MAX)pperr("character constant too long");ppcopy(source,t.s,t.n);source[t.n]=0;pos=begin=end=0;next();if(tok!=NUM)pperr("invalid character constant");wideuint v=value;next();if(tok!=END)pperr("invalid character constant");return (struct ppval){v,0};}
 int i=0,base=10,nd=0,uns=0,lng=0;ppuint v=0,max=~0ull;if(!digit(t.s[0]))pperr("integer preprocessing constant required");if(t.s[0]=='0'){base=8;if(t.n>1&&(t.s[1]=='x'||t.s[1]=='X')){base=16;i=2;}}
 ppuint cap=ppdivide(max,base,0);ppuint last=max-cap*base;while(i<t.n){int d=hexdigit(t.s[i]);if(d<0||d>=base)break;if(v>cap||(v==cap&&(ppuint)d>last))pperr("preprocessor integer overflow");v=v*base+d;i++;nd++;}if(!nd)pperr("invalid preprocessing integer");
 while(i<t.n){int c=t.s[i++];if(c=='u'||c=='U'){if(uns)pperr("duplicate unsigned suffix");uns=1;}else if(c=='l'||c=='L'){if(lng)pperr("duplicate long suffix");lng=1;if(i<t.n&&t.s[i]==c){lng=2;i++;}}else pperr("invalid preprocessing integer suffix");}
 if(!uns&&(v>>63)){if(base==10)pperr("decimal preprocessing integer exceeds signed range");uns=1;}return (struct ppval){v,uns};}
static int ppaccept(struct ppexpr*p,const char*s){if(p->i<p->tokens->n&&ppiseq(p->tokens->p[p->i],s)){p->i++;return 1;}return 0;}
static int ppop(struct ppt t){const char*ops[]={"||","&&","|","^","&","==","!=","<",">","<=",">=","<<",">>","+","-","*","/","%"};const int codes[]={OR,AND,'|','^','&',EQ,NE,'<','>',LE,GE,SHL,SHR,'+','-','*','/','%'};for(int i=0;i<18;i++)if(ppiseq(t,ops[i]))return codes[i];return 0;}
static struct ppval ppcalc(struct ppexpr*p,int min,int eval);
static struct ppval ppatom(struct ppexpr*p,int eval){if(++p->depth>64)pperr("conditional expression nesting limit");struct ppval a;if(ppaccept(p,"(")){a=ppcalc(p,1,eval);if(!ppaccept(p,")"))pperr("missing conditional )");}
 else if(ppaccept(p,"+"))a=ppatom(p,eval);else if(ppaccept(p,"-")){a=ppatom(p,eval);if(eval&&!a.uns&&a.v==(1ull<<63))pperr("signed preprocessing overflow");a.v=0ull-a.v;}
 else if(ppaccept(p,"!")){a=ppatom(p,eval);a.v=!a.v;a.uns=0;}else if(ppaccept(p,"~")){a=ppatom(p,eval);a.v=~a.v;}
 else{if(p->i==p->tokens->n)pperr("missing conditional operand");a=ppconstant(p->tokens->p[p->i++]);}p->depth--;return a;}
static struct ppval ppcalc(struct ppexpr*p,int min,int eval){if(++p->depth>64)pperr("conditional expression nesting limit");struct ppval a=ppatom(p,eval);while(p->i<p->tokens->n){int op=ppop(p->tokens->p[p->i]),prec=precedence(op);if(prec<min)break;p->i++;int active=eval&&!(op==AND&&!a.v)&&!(op==OR&&a.v);struct ppval b=ppcalc(p,prec+1,active);ppuint x=a.v,y=b.v,v=0;int uns=op==SHL||op==SHR?a.uns:a.uns||b.uns;
 if(op==OR||op==AND){v=op==OR?(x||y):(x&&y);uns=0;}
 else if(op==EQ||op==NE||op=='<'||op=='>'||op==LE||op==GE){int lt=uns?x<y:(long long)x<(long long)y;v=op==EQ?x==y:op==NE?x!=y:op=='<'?lt:op==LE?lt||x==y:op=='>'?!lt&&x!=y:!lt;uns=0;}
 else if(op==SHL||op==SHR){if(y>=64){if(eval)pperr("invalid preprocessing shift");y=0;}if(eval&&op==SHL&&!uns&&((x>>63)||x>(0x7fffffffffffffffull>>y)))pperr("signed preprocessing shift overflow");v=op==SHL?x<<y:uns?x>>y:(ppuint)((long long)x>>y);}
 else if(op=='/'||op=='%'){if(!y||(!uns&&x==(1ull<<63)&&y==~0ull)){if(eval)pperr("invalid preprocessing division");y=1;}ppuint r,q;if(uns){q=ppdivide(x,y,&r);}else{q=ppdivide(ppmagnitude(x),ppmagnitude(y),&r);if((x^y)>>63)q=0ull-q;if(x>>63)r=0ull-r;}v=op=='/'?q:r;}
 else if(op=='&'||op=='|'||op=='^')v=op=='&'?x&y:op=='|'?x|y:x^y;
 else if(op=='+'){v=x+y;if(eval&&!uns&&((~(x^y)&(x^v))>>63))pperr("signed preprocessing overflow");}
 else if(op=='-'){v=x-y;if(eval&&!uns&&(((x^y)&(x^v))>>63))pperr("signed preprocessing overflow");}
 else if(op=='*'){v=x*y;if(eval&&!uns){ppuint ax=ppmagnitude(x),ay=ppmagnitude(y),cap=(x^y)>>63?1ull<<63:0x7fffffffffffffffull;if(ay&&ax>ppdivide(cap,ay,0))pperr("signed preprocessing overflow");}}
 a=(struct ppval){v,uns};}
 if(min==1&&ppaccept(p,"?")){struct ppval b=ppcalc(p,1,eval&&a.v);if(!ppaccept(p,":"))pperr("missing conditional :");struct ppval c=ppcalc(p,1,eval&&!a.v);a=(struct ppval){a.v?b.v:c.v,b.uns||c.uns};}p->depth--;return a;}
static int ppif(struct ppv*v,int lo){struct ppv q={0};for(int i=lo;i<v->n;i++){struct ppt t=v->p[i];if(ppiseq(t,"defined")){int par=i+1<v->n&&ppiseq(v->p[i+1],"(");i+=1+par;if(i>=v->n||!ppid(v->p[i]))pperr("invalid defined operand");t=ppnumber(ppdefined(v->p[i]),ppline);if(par&&(++i>=v->n||!ppiseq(v->p[i],")")))pperr("missing defined )");}pppush(&q,t);}ppexpand(&q,0);for(int i=0;i<q.n;i++)if(ppid(q.p[i]))q.p[i]=pptok("0",1,0,ppline);struct ppexpr expr={.tokens=&q};struct ppval result=ppcalc(&expr,1,1);if(expr.i!=q.n)pperr("invalid conditional expression");ppfree(&q);pos=begin=end=0;return result.v!=0;}
static int pppath(char*d,const char*dir,int n,const char*name,int z){if(z<1||n+z+1>=PP_PATH)return 0;ppcopy(d,dir,n);if(n&&d[n-1]!='/')d[n++]='/';ppcopy(d+n,name,z);d[n+z]=0;struct stat st;return stat(d,&st)==0&&st.type==REG;}
static void ppread(const char*path,int level);
static void ppinclude(struct ppv*v,int lo,int level){struct ppv q={0};ppslice(&q,v,lo,v->n);if(q.n&&q.p[0].s[0]!='"'&&!ppiseq(q.p[0],"<"))ppexpand(&q,0);char name[PP_PATH],path[PP_PATH];int n=0,quoted=0;if(q.n==1&&q.p[0].n>=2&&q.p[0].s[0]=='"'){quoted=1;n=q.p[0].n-2;if(n>=PP_PATH)pperr("include path too long");ppcopy(name,q.p[0].s+1,n);}else if(q.n>=3&&ppiseq(q.p[0],"<")&&ppiseq(q.p[q.n-1],">")){for(int i=1;i<q.n-1;i++){if(q.p[i].n>=PP_PATH-n)pperr("include path too long");ppcopy(name+n,q.p[i].s,q.p[i].n);n+=q.p[i].n;}}else pperr("invalid include operand");name[n]=0;ppfree(&q);int found=0;if(n&&name[0]=='/')found=pppath(path,"",0,name,n);else if(quoted){int dir=0;for(int i=0;ppphysical[i];i++)if(ppphysical[i]=='/')dir=i+1;found=pppath(path,ppphysical,dir,name,n);}for(int i=0;!found&&i<ppnd;i++)found=pppath(path,ppdirs[i],len(ppdirs[i]),name,n);if(!found)found=pppath(path,"/usr/include",12,name,n);if(!found)pperr("include file not found");ppused=0;ppread(path,level+1);}


static int ppnormalize(char*b,int n,int*lines){

    int w=0;for(int i=0;i<n;i++){if(!b[i])pperr("NUL byte in source");int c=b[i];if(c=='?'&&i+2<n&&b[i+1]=='?'){int d=b[i+2],v=d=='='?'#':d=='/'?'\\':d=='\''?'^':d=='('?'[':d==')'?']':d=='!'?'|':d=='<'?'{':d=='>'?'}':d=='-'?'~':0;if(v){c=v;i+=2;}}b[w++]=c;}n=w;
    w=0;int line=1;for(int i=0;i<n;i++){if(b[i]=='\\'&&i+1<n&&(b[i+1]=='\n'||(b[i+1]=='\r'&&i+2<n&&b[i+2]=='\n'))){i+=b[i+1]=='\r'?2:1;line++;continue;}lines[w]=line;b[w++]=b[i];if(b[i]=='\n')line++;}b[w]=0;lines[w]=line;n=w;


    w=0;int quote=0;for(int i=0;i<n;i++){int c=b[i];if(!quote&&c=='/'&&i+1<n&&(b[i+1]=='/'||b[i+1]=='*')){int start=i,block=b[i+1]=='*';i+=2;if(block){while(i+1<n&&!(b[i]=='*'&&b[i+1]=='/'))i++;if(i+1>=n)pperr("unterminated comment");i++;}else{while(i<n&&b[i]!='\n')i++;i--;}b[w]=' ';lines[w++]=lines[start];continue;}
        b[w]=c;lines[w++]=lines[i];if(quote){if(c=='\\'&&i+1<n){i++;b[w]=b[i];lines[w++]=lines[i];}else if(c==quote)quote=0;else if(c=='\n')pperr("newline in literal");}else if(c=='\''||c=='"')quote=c;}
    if(quote)pperr("unterminated literal");b[w]=0;lines[w]=line;return w;
}
static int oncehas(uint ino){for(int i=0;i<ppnonce;i++)if(pponce[i]==ino)return 1;return 0;}
static void oncemark(uint ino){if(oncehas(ino))return;if(ppnonce==128)pperr("pragma once file limit");pponce[ppnonce++]=ino;}
static int logicalnumber(struct ppt t){if(!t.n)pperr("missing line number");uint n=0;for(int i=0;i<t.n;i++){int d=t.s[i]-'0';if(d<0||d>9||n>(0x7fffffffu-d)/10)pperr("invalid line number");n=n*10+d;}if(!n)pperr("invalid line number");return n;}
static void logicalline(struct ppv*v,int nextphysical,int *delta,char *name){
    struct ppv q={0};ppslice(&q,v,2,v->n);ppexpand(&q,0);if(q.n<1||q.n>2)pperr("invalid #line");int n=logicalnumber(q.p[0]);*delta=n-nextphysical;
    if(q.n==2){struct ppt t=q.p[1];if(t.n<2||t.s[0]!='"'||t.s[t.n-1]!='"')pperr("invalid #line filename");int j=0;for(int i=1;i<t.n-1;i++){int c=t.s[i];if(c=='\\'){if(++i>=t.n-1)pperr("invalid #line filename escape");c=t.s[i];if(c!='\\'&&c!='"')pperr("unsupported #line filename escape");}if(j==PP_PATH-1)pperr("#line filename too long");name[j++]=c;}name[j]=0;ppfile=name;}ppfree(&q);
}
static void ppread(const char*path,int level){struct stat meta;if(stat(path,&meta)<0||meta.type!=REG)pperr("invalid include file");if(oncehas((uint)meta.ino))return;if(level>=PP_INCLUDE)pperr("include nesting limit");const char*oldfile=ppfile,*oldphysical=ppphysical;int oldline=ppline,delta=0;char logical[PP_PATH];ppfile=ppphysical=path;ppline=1;char*b=ppalloc(SOURCE_MAX+1);int n=inputfile(path,(uchar*)b,SOURCE_MAX);for(int j=0;j<n;j++)if(!b[j])pperr("NUL in source file");int*lines=ppalloc((n+1)*sizeof(int));n=ppnormalize(b,n,lines);struct ppv code={0};struct {int parent,taken,seenelse;} cond[32];int nc=0,active=1;
 for(int lo=0;lo<n;){int hi=lo;while(hi<n&&b[hi]!='\n')hi++;if((long long)lines[lo]+delta>0x7fffffffll)pperr("logical line overflow");ppline=lines[lo]+delta;struct ppv v={0};pplex(&v,b+lo,hi-lo,ppline);for(int j=0;j<v.n;j++){long long l=(long long)lines[v.p[j].s-b]+delta;if(l<1||l>0x7fffffffll)pperr("logical line overflow");v.p[j].line=l;}int nextphysical=lines[hi]+(hi<n);lo=hi+1;
 if(!v.n){ppfree(&v);continue;}if(!ppiseq(v.p[0],"#")){if(active){if(code.n)v.p[0].ws=1;ppslice(&code,&v,0,v.n);}ppfree(&v);continue;}ppflush(&code);if(v.n==1){ppfree(&v);continue;}struct ppt cmd=v.p[1];
 if(ppiseq(cmd,"if")||ppiseq(cmd,"ifdef")||ppiseq(cmd,"ifndef")){if(nc==32)pperr("conditional nesting limit");int yes=0;if(ppiseq(cmd,"if")){if(active)yes=ppif(&v,2);}else{if(v.n!=3||!ppid(v.p[2]))pperr("invalid ifdef");yes=ppdefined(v.p[2]);if(ppiseq(cmd,"ifndef"))yes=!yes;}cond[nc].parent=active;cond[nc].taken=active&&yes;cond[nc++].seenelse=0;active=active&&yes;}
 else if(ppiseq(cmd,"elif")||ppiseq(cmd,"else")||ppiseq(cmd,"endif")){if(!nc)pperr("unmatched conditional directive");int i=nc-1;if(ppiseq(cmd,"endif")){if(v.n!=2)pperr("trailing endif tokens");active=cond[i].parent;nc--;}else{if(cond[i].seenelse)pperr("conditional after else");int iselse=ppiseq(cmd,"else");if(iselse&&v.n!=2)pperr("trailing else tokens");cond[i].seenelse=iselse;active=cond[i].parent&&!cond[i].taken&&(iselse||ppif(&v,2));cond[i].taken|=active;}}
 else if(active){if(ppiseq(cmd,"define"))ppdefine(&v,2);else if(ppiseq(cmd,"undef")){if(v.n!=3)pperr("invalid undef");ppundef(v.p[2]);}else if(ppiseq(cmd,"include"))ppinclude(&v,2,level);else if(ppiseq(cmd,"line"))logicalline(&v,nextphysical,&delta,logical);else if(ppiseq(cmd,"pragma")&&v.n==3&&ppiseq(v.p[2],"once"))oncemark((uint)meta.ino);else if(ppiseq(cmd,"error"))pperr("#error directive");else pperr("unsupported preprocessor directive");}ppfree(&v);ppused=0;}
 if(nc)pperr("unterminated conditional");ppflush(&code);ppfree(&code);free(lines);free(b);ppfile=oldfile;ppphysical=oldphysical;ppline=oldline;}
static void ppcli(const char*s,int undef){struct ppv v={0};ppfile="<command line>";ppline=1;int n=0;while(s[n]&&s[n]!='=')n++;if(!n)pperr("empty macro option");pplex(&v,s,n,1);if(undef){if(s[n]||v.n!=1)pperr("invalid -U");ppundef(v.p[0]);}else{if(v.n!=1||!ppid(v.p[0]))pperr("-D requires object macro name");const char*body=s[n]?s+n+1:"1";struct ppv r={0};pplex(&r,body,len(body),1);if(r.n)r.p[0].ws=1;ppslice(&v,&r,0,r.n);ppdefine(&v,0);ppfree(&r);}ppfree(&v);}



#define CLI_MAX 1024
#define RESPONSE_MAX 65536
static void cliarg(char **v,int *n,char *s){if(*n>=CLI_MAX)fail("command argument limit");v[(*n)++]=s;}
static char **responseargs(int *argc,char **argv){
    char **v=malloc((CLI_MAX+1)*sizeof(char*));if(!v)fail("argument buffer out of memory");int n=0;
    cliarg(v,&n,argv[0]);int literal=0;
    for(int i=1;i<*argc;i++){
        char *arg=argv[i];if(eq(arg,"--"))literal=1;
        if(literal||arg[0]!='@'){cliarg(v,&n,arg);continue;}
        if(!arg[1])fail("missing response file path");char*b=malloc(RESPONSE_MAX+1);if(!b)fail("response buffer out of memory");
        int z=inputfile(arg+1,(uchar*)b,RESPONSE_MAX),rd=0,wr=0;b[z]=0;
        for(int j=0;j<z;j++)if(!b[j])fail("NUL in response file");
        while(rd<z){while(rd<z&&space(b[rd]))rd++;if(rd==z)break;
            int start=wr,quote=0;while(rd<z){int c=b[rd++];if(c=='"'){quote=!quote;continue;}if(c=='\\'){if(rd==z)fail("trailing response escape");c=b[rd++];}else if(!quote&&space(c))break;b[wr++]=c;}
            if(quote||wr==start||wr-start>=PP_PATH)fail("invalid response argument");b[wr++]=0;
            if(b[start]=='@')fail("nested response files unsupported");cliarg(v,&n,b+start);
        }
    }
    v[n]=0;*argc=n;return v;
}
static const char kcc_usage[]=
    "KCC " KCC_VERSION " (i386)\n"
    "usage: kcc source.c [-o output]\n"
    "       kcc -c source.c -o file.o\n"
    "       kcc --link file.o lib.mxa ... [-o output]\n"
    "       kcc --archive file.o ... -o lib.mxa\n"
    "       kcc -E [-I dir] [-Dname=value] [-Uname] source.c [-o output]\n"
    "       kcc --help | --version\n";
int main(int ac,char **av)
{
    if(ac==2&&eq(av[1],"--version")){put(1,"kcc " KCC_VERSION " (i386)\n");return 0;}
    if(ac==2&&(eq(av[1],"--help")||eq(av[1],"-h"))){put(1,kcc_usage);return 0;}
    int mode=0,first=1,last=1,options=1;
    const char*out=0;
    source=calloc(SOURCE_MAX+1,1);ppout=calloc(SOURCE_MAX+1,1);pparena=malloc(PP_ARENA);
    if(!source||!ppout||!pparena)fail("compiler out of memory");
    av=responseargs(&ac,av);
    for(int i=1;i<ac;i++){
        const char*arg=av[i];int m=0;
        if(options&&eq(arg,"--")){options=0;continue;}
        if(options){if(eq(arg,"-c"))m=1;else if(eq(arg,"--link"))m=2;else if(eq(arg,"-E"))m=3;else if(eq(arg,"--archive"))m=4;}
        if(m){if(mode)fail("conflicting compilation modes");mode=m;continue;}
        if(options&&eq(arg,"-o")){if(out||i+1>=ac)fail("missing or duplicate output option");out=av[++i];continue;}
        if(options&&arg[0]=='-'&&(arg[1]=='I'||arg[1]=='D'||arg[1]=='U')){int opt=arg[1];const char*val=arg+2;if(!*val){if(i+1>=ac)pperr("missing option argument");val=av[++i];}if(opt=='I'){if(ppnd==32)pperr("include directory limit");ppdirs[ppnd++]=val;}else ppcli(val,opt=='U');continue;}
        if(options&&arg[0]=='-')fail("unknown option");
        av[last++]=av[i];
    }
    if((mode==2||mode==4)&&(ppnd||ppnm))fail("preprocessor option in link/archive mode");
    if(last<=first||(mode!=2&&mode!=4&&last!=first+1)||((mode==1||mode==4)&&!out)){
        put(2,kcc_usage);return 2;
    }
    if(!out&&mode!=3)out="a.out";
    if(mode!=3){object=calloc(IMAGE_MAX,1);if(!object)fail("object buffer out of memory");}
    if(mode!=3&&mode!=4){image=calloc(IMAGE_MAX,1);data=calloc(DATA_MAX,1);if(!image||!data)fail("code buffer out of memory");}
    int size;const uchar*buf=image;
    if(mode==2){inittypes();linkinputs(first,last,av);linkorder();prune(1);elf();size=ip;}
    else if(mode==4){uchar*b=malloc(IMAGE_MAX);if(!b)fail("archive out of memory");size=makearchive(first,last,av,b);buf=b;}
    else{
        inittypes();ppread(av[first],0);if(mode==3){size=ppoutn;buf=(const uchar*)ppout;if(!out)return send(1,buf,size)<0?1:0;}else{ppcopy(source,ppout,ppoutn+1);pos=begin=end=0;next();while(tok!=END)function();emitwide();if(mode==1){size=makeobj();buf=object;}else{elf();size=ip;}}
    }
    struct stat st;if(stat(out,&st)==0)fail("output already exists");
    int f=open(out,WR|CREATE|EXCL);if(f<0)fail("cannot create output");
    int r=send(f,buf,size),c=close(f);
    if(r<0||c<0||S(CHMOD,out,mode==1||mode==3||mode==4?0644:0755,0)<0){S(UNLINK,out,0,0);fail("cannot write output");}
    return 0;
}
