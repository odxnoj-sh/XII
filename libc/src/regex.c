#include <regex.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
/* Bounded byte-oriented BRE/ERE engine. Unsupported collation constructs
 * are rejected; no host regex dependency. Capture and execution limits are
 * explicit errors, not silently reported as non-matches. */
#define RN 256
#define RI 512
#define RC 32
#define RG 9
#define RS 512
#define RSTEP 1000000U
enum { NEMPTY=1, NCHAR, NANY, NCLASS, NBOL, NEOL, NBOW, NEOW, NCAT, NALT, NREP, NGROUP, NREF };
enum { IEND=1, ICHAR, IANY, ICLASS, IBOL, IEOL, IBOW, IEOW, ISPLIT, ISAVE, IREF };
struct node {int op,a,b,c;};
struct inst {int op,x,y;};
struct rx {int flags,nn,ni,nc,groups,entry,error;struct node nodes[RN];struct inst ins[RI];unsigned char cls[RC][32];};
struct parser {struct rx *r;const char *s;int depth;};
static int node(struct rx*r,int op,int a,int b,int c){if(r->nn>=RN){r->error=REG_ESPACE;return 0;}int i=r->nn++;r->nodes[i].op=op;r->nodes[i].a=a;r->nodes[i].b=b;r->nodes[i].c=c;return i;}
static int token(struct parser*p,int c){if(p->r->flags&REG_EXTENDED)return *p->s==c?1:0;return p->s[0]=='\\'&&p->s[1]==c?2:0;}
static int take(struct parser*p,int c){int n=token(p,c);if(n)p->s+=n;return n;}
static void bit(unsigned char*b,int c){b[c>>3]|=1U<<(c&7);}
static int isset(unsigned char*b,int c){return !!(b[c>>3]&(1U<<(c&7)));}
static int named(const char*s,int n,int c){
#define CLS(x) if(n==sizeof(#x)-1&&!strncmp(s,#x,n))return is##x(c);
 CLS(alnum) CLS(alpha) CLS(blank) CLS(cntrl) CLS(digit) CLS(graph) CLS(lower) CLS(print) CLS(punct) CLS(space) CLS(upper) CLS(xdigit)
#undef CLS
 return -1;}
static int bracket(struct parser*p){struct rx*r=p->r;if(r->nc>=RC){r->error=REG_ESPACE;return 0;}int i=r->nc++;unsigned char*b=r->cls[i];int neg=*p->s=='^';if(neg)p->s++;int any=0;
 while(*p->s&&(*p->s!=']'||!any)){
  if(p->s[0]=='['&&(p->s[1]=='.'||p->s[1]=='=')){r->error=REG_ECOLLATE;return 0;}
  if(p->s[0]=='['&&p->s[1]==':'){const char*q=p->s+2;while(*q&&!(q[0]==':'&&q[1]==']'))q++;if(!*q){r->error=REG_EBRACK;return 0;}for(int c=0;c<256;c++){int m=named(p->s+2,q-p->s-2,c);if(m<0){r->error=REG_ECTYPE;return 0;}if(m)bit(b,c);}p->s=q+2;any=1;continue;}
  int lo=(unsigned char)*p->s++;int hi=lo;
  if(*p->s=='-'&&p->s[1]&&p->s[1]!=']'){p->s++;hi=(unsigned char)*p->s++;if(hi<lo){r->error=REG_ERANGE;return 0;}}
  for(int c=lo;c<=hi;c++)bit(b,c);any=1;
 }
 if(*p->s!=']'){r->error=REG_EBRACK;return 0;}p->s++;
 if(r->flags&REG_ICASE)for(int c=0;c<256;c++)if(isset(b,c)){bit(b,tolower(c));bit(b,toupper(c));}
 if(neg){for(int j=0;j<32;j++)b[j]^=255;if(r->flags&REG_NEWLINE)b[1]&=~4U;}
 return node(r,NCLASS,i,0,0);}
static int expr(struct parser*);
static int atom(struct parser*p,int first){struct rx*r=p->r;int c=(unsigned char)*p->s;
 if(take(p,'(')){if(++p->depth>32||r->groups>=RG){r->error=REG_ESPACE;return 0;}int g=++r->groups;int n=expr(p);if(!take(p,')'))r->error=REG_EPAREN;p->depth--;return node(r,NGROUP,n,g,0);}
 if(c=='['){p->s++;return bracket(p);}if(c=='.'){p->s++;return node(r,NANY,0,0,0);}
 if(c=='^'&&((r->flags&REG_EXTENDED)||first)){p->s++;return node(r,NBOL,0,0,0);}
 if(c=='$'&&((r->flags&REG_EXTENDED)||!p->s[1]||(p->s[1]=='\\'&&p->s[2]==')'))){p->s++;return node(r,NEOL,0,0,0);}
 if(c=='*'||token(p,'+')||token(p,'?')||token(p,'{')){r->error=REG_BADRPT;return 0;}
 if(c=='\\'){p->s++;c=(unsigned char)*p->s;if(!c){r->error=REG_EESCAPE;return 0;}if(c=='<'){p->s++;return node(r,NBOW,0,0,0);}if(c=='>'){p->s++;return node(r,NEOW,0,0,0);}if(c>='1'&&c<='9'){p->s++;if(c-'0'>r->groups){r->error=REG_ESUBREG;return 0;}return node(r,NREF,c-'0',0,0);}}
 p->s++;return node(r,NCHAR,c,0,0);}
static int number(struct parser*p){int n=0;if(!isdigit((unsigned char)*p->s))return -1;while(isdigit((unsigned char)*p->s)){n=n*10+*p->s++-'0';if(n>255)return -2;}return n;}
static int piece(struct parser*p,int first){struct rx*r=p->r;int n=atom(p,first),lo,hi;if(r->error)return 0;
 if(*p->s=='*'){p->s++;lo=0;hi=-1;}else if(take(p,'+')){lo=1;hi=-1;}else if(take(p,'?')){lo=0;hi=1;}else if(take(p,'{')){lo=number(p);hi=lo;if(*p->s==','){p->s++;hi=number(p);if(hi==-1)hi=-1;}if(!take(p,'}')){r->error=REG_EBRACE;return 0;}if(lo<0||hi< -1||(hi>=0&&hi<lo)){r->error=REG_BADBR;return 0;}}else return n;
 if(*p->s=='*'||token(p,'+')||token(p,'?')||token(p,'{')){r->error=REG_BADRPT;return 0;}return node(r,NREP,n,lo,hi);}
static int seq(struct parser*p){struct rx*r=p->r;int n=node(r,NEMPTY,0,0,0),first=1;while(!r->error&&*p->s&&!token(p,')')&&!token(p,'|')){int x=piece(p,first);n=node(r,NCAT,n,x,0);first=0;}return n;}
static int expr(struct parser*p){int n=seq(p);while(!p->r->error&&take(p,'|')){int x=seq(p);n=node(p->r,NALT,n,x,0);}return n;}
static int emit(struct rx*r,int op,int x,int y){if(r->ni>=RI){r->error=REG_ESPACE;return 0;}int i=r->ni++;r->ins[i].op=op;r->ins[i].x=x;r->ins[i].y=y;return i;}
static int compile(struct rx*r,int id,int next,int depth){if(r->error||depth>RN){r->error=REG_ESPACE;return 0;}struct node*n=r->nodes+id;int a,b;
 switch(n->op){case NEMPTY:return next;case NCHAR:return emit(r,ICHAR,next,n->a);case NANY:return emit(r,IANY,next,0);case NCLASS:return emit(r,ICLASS,next,n->a);case NBOL:return emit(r,IBOL,next,0);case NEOL:return emit(r,IEOL,next,0);case NBOW:return emit(r,IBOW,next,0);case NEOW:return emit(r,IEOW,next,0);case NREF:return emit(r,IREF,next,n->a);
 case NCAT:b=compile(r,n->b,next,depth+1);return compile(r,n->a,b,depth+1);
 case NALT:a=compile(r,n->a,next,depth+1);b=compile(r,n->b,next,depth+1);return emit(r,ISPLIT,a,b);
 case NGROUP:b=emit(r,ISAVE,next,n->b*2+1);a=compile(r,n->a,b,depth+1);return emit(r,ISAVE,a,n->b*2);
 case NREP:if(n->c<0){a=emit(r,ISPLIT,0,next);b=compile(r,n->a,a,depth+1);r->ins[a].x=b;next=a;}else for(int j=n->b;j<n->c&&!r->error;j++){a=compile(r,n->a,next,depth+1);next=emit(r,ISPLIT,a,next);}for(int j=0;j<n->b&&!r->error;j++)next=compile(r,n->a,next,depth+1);return next;
 }r->error=REG_BADPAT;return 0;}
int regcomp(regex_t*out,const char*pat,int flags){if(!out||!pat||(flags&~31))return REG_BADPAT;out->impl=0;out->re_nsub=0;struct rx*r=calloc(1,sizeof(*r));if(!r)return REG_ESPACE;r->flags=flags;struct parser p;p.r=r;p.s=pat;p.depth=0;int root=expr(&p);if(*p.s&&!r->error)r->error=REG_EPAREN;if(!r->error){int end=emit(r,IEND,0,0);r->entry=compile(r,root,end,0);}int err=r->error;if(err){free(r);return err;}out->impl=r;out->re_nsub=r->groups;return 0;}
struct state {int pc,pos,stall;int cap[20];};
static int same(struct rx*r,int a,int b){return (r->flags&REG_ICASE)?tolower(a)==tolower(b):a==b;}
static int wordchar(int c){return isalnum(c)||c=='_';}
/* Boolean matching needs no capture history. Merge equal program counters at
 * each byte position; regular patterns no longer grow a backtracking stack.
 * Backreferences still use the bounded capture-aware engine below. */
struct nset { int n; unsigned char seen[RI]; int pc[RI]; };
static void nadd(struct nset*a,int pc){if(!a->seen[pc]){a->seen[pc]=1;a->pc[a->n++]=pc;}}
static int nfa(struct rx*r,const char*s,int len,int flags){
 struct nset*sets=calloc(2,sizeof(struct nset));if(!sets)return REG_ESPACE;
 struct nset*a=sets,*b=sets+1,*swap;unsigned int work=0;
 for(int pos=0;pos<=len;pos++){
  if(!(r->flags&REG_WORD)||!pos||!wordchar((unsigned char)s[pos-1]))nadd(a,r->entry);
  int ch=(unsigned char)s[pos];
  for(int j=0;j<a->n;j++){
   if(++work>64000000U){free(sets);return REG_ESPACE;}
   struct inst*i=r->ins+a->pc[j];
   switch(i->op){
    case IEND:if(!(r->flags&REG_WORD)||!wordchar(ch)){free(sets);return 0;}break;
    case ISAVE:nadd(a,i->x);break;
    case ISPLIT:nadd(a,i->x);nadd(a,i->y);break;
    case IBOL:if((!pos&&!(flags&REG_NOTBOL))||((r->flags&REG_NEWLINE)&&pos&&s[pos-1]=='\n'))nadd(a,i->x);break;
    case IEOL:if((pos==len&&!(flags&REG_NOTEOL))||((r->flags&REG_NEWLINE)&&ch=='\n'))nadd(a,i->x);break;
    case IBOW:if((!pos||!wordchar((unsigned char)s[pos-1]))&&pos<len&&wordchar(ch))nadd(a,i->x);break;
    case IEOW:if(pos&&wordchar((unsigned char)s[pos-1])&&(pos==len||!wordchar(ch)))nadd(a,i->x);break;
    case ICHAR:if(pos<len&&same(r,ch,i->y))nadd(b,i->x);break;
    case IANY:if(pos<len&&(!(r->flags&REG_NEWLINE)||ch!='\n'))nadd(b,i->x);break;
    case ICLASS:if(pos<len&&isset(r->cls[i->y],ch))nadd(b,i->x);break;
    default:free(sets);return REG_BADPAT;
   }
  }
  for(int j=0;j<a->n;j++)a->seen[a->pc[j]]=0;a->n=0;swap=a;a=b;b=swap;
 }
 free(sets);return REG_NOMATCH;
}
static int better(struct state*a,struct state*b,int groups){if(a->pos!=b->pos)return a->pos>b->pos;for(int g=1;g<=groups;g++){int j=g*2;int al=a->cap[j]<0||a->cap[j+1]<0?-1:a->cap[j+1]-a->cap[j];int bl=b->cap[j]<0||b->cap[j+1]<0?-1:b->cap[j+1]-b->cap[j];if(al!=bl)return al>bl;}return 0;}
int regexec(const regex_t*re,const char*s,size_t count,regmatch_t m[],int flags){if(!re||!re->impl||!s||(flags&~3))return REG_BADPAT;struct rx*r=re->impl;size_t z=strlen(s);if(z>=2147483647U)return REG_ESPACE;int len=z;if((r->flags&REG_NOSUB)||!count){int regular=1;for(int j=0;j<r->ni;j++)if(r->ins[j].op==IREF){regular=0;break;}if(regular)return nfa(r,s,len,flags);}struct state *stack=malloc(16*sizeof(*stack));if(!stack)return REG_ESPACE;int cap=16;unsigned int steps=0;
 for(int start=0;start<=len;start++){struct state cur,best;cur.pc=r->entry;cur.pos=start;cur.stall=0;for(int j=0;j<20;j++)cur.cap[j]=-1;cur.cap[0]=start;int top=0,found=0;
  for(;;){if(++steps>RSTEP){free(stack);return REG_ESPACE;}struct inst*i=r->ins+cur.pc;int pos=cur.pos;int ok=1,old=pos;int ch=(unsigned char)s[pos];
   switch(i->op){case IEND:if((r->flags&REG_WORD)&&((start>0&&wordchar((unsigned char)s[start-1]))||wordchar(ch))){ok=0;break;}if((r->flags&REG_NOSUB)||!count){free(stack);return 0;}cur.cap[1]=pos;if(!found||better(&cur,&best,r->groups)){best=cur;found=1;}ok=0;break;
   case ICHAR:if(pos==len||!same(r,ch,i->y))ok=0;else cur.pos++;break;
   case IANY:if(pos==len||((r->flags&REG_NEWLINE)&&ch=='\n'))ok=0;else cur.pos++;break;
   case ICLASS:if(pos==len||!isset(r->cls[i->y],ch))ok=0;else cur.pos++;break;
   case IBOL:ok=(pos==0&&!(flags&REG_NOTBOL))||((r->flags&REG_NEWLINE)&&pos>0&&s[pos-1]=='\n');break;
   case IEOL:ok=(pos==len&&!(flags&REG_NOTEOL))||((r->flags&REG_NEWLINE)&&ch=='\n');break;
   case IBOW:ok=(pos==0||!wordchar((unsigned char)s[pos-1]))&&pos<len&&wordchar(ch);break;
   case IEOW:ok=pos>0&&wordchar((unsigned char)s[pos-1])&&(pos==len||!wordchar(ch));break;
   case ISAVE:cur.cap[i->y]=pos;break;
   case IREF:{int a=cur.cap[i->y*2],b=cur.cap[i->y*2+1];if(a<0||b<a||b-a>len-pos){ok=0;break;}for(int j=0;j<b-a;j++)if(!same(r,(unsigned char)s[a+j],(unsigned char)s[pos+j])){ok=0;break;}if(ok)cur.pos+=b-a;break;}
   case ISPLIT:if(top==cap){if(cap>=RS){free(stack);return REG_ESPACE;}int n=cap*2;struct state*t=realloc(stack,n*sizeof(*stack));if(!t){free(stack);return REG_ESPACE;}stack=t;cap=n;}stack[top]=cur;stack[top++].pc=i->y;break;
   default:ok=0;break;}
   if(ok){cur.pc=i->x;if(cur.pos==old){cur.stall++;if(cur.stall<=r->ni*2)continue;}else{cur.stall=0;continue;}}
   if(!top)break;cur=stack[--top];
  }
  if(found){if(!(r->flags&REG_NOSUB)&&m)for(size_t j=0;j<count;j++){m[j].rm_so=j<=re->re_nsub?best.cap[j*2]:-1;m[j].rm_eo=j<=re->re_nsub?best.cap[j*2+1]:-1;}free(stack);return 0;}
 }free(stack);return REG_NOMATCH;}
void regfree(regex_t*r){if(r){free(r->impl);r->impl=0;r->re_nsub=0;}}
size_t regerror(int e,const regex_t*r,char*b,size_t n){(void)r;const char*s;switch(e){case 0:s="Success";break;case REG_NOMATCH:s="No match";break;case REG_ESPACE:s="Regex resource limit";break;case REG_EBRACK:s="Unclosed bracket";break;case REG_EPAREN:s="Unbalanced parentheses";break;case REG_BADRPT:s="Invalid repetition";break;case REG_EBRACE:s="Unclosed interval";break;case REG_BADBR:s="Invalid interval";break;case REG_ECTYPE:s="Invalid character class";break;case REG_ECOLLATE:s="Unsupported collation";break;case REG_ERANGE:s="Invalid range";break;case REG_ESUBREG:s="Invalid backreference";break;case REG_EESCAPE:s="Trailing escape";break;default:s="Invalid pattern";break;}size_t z=strlen(s)+1;if(b&&n){size_t k=z<n?z:n;memcpy(b,s,k-1);b[k-1]=0;}return z;}
