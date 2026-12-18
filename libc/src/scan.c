#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdint.h>
/* Byte-oriented C-locale scanf. A single lookahead is returned to the stream.
 * No long double or wide conversions: MCC has no long double ABI yet. */
struct input {FILE*f;const unsigned char*s;int look,have,count;};
static int peek(struct input*i){if(!i->have){i->look=i->f?fgetc(i->f):*i->s?*i->s:EOF;i->have=1;}return i->look;}
static int take(struct input*i){int c=peek(i);if(c!=EOF){if(!i->f)i->s++;i->count++;i->have=0;}return c;}
static void white(struct input*i){while(isspace(peek(i)))take(i);}
static int add(struct input*i,char*b,int*n,int*w){if(*w<=0||peek(i)==EOF)return 0;if(*n==1023){errno=EOVERFLOW;return -1;}b[(*n)++]=take(i);(*w)--;return 1;}
static int digit(int c,int base){if(c>='0'&&c<='9')return c-'0'<base;c=tolower(c);return base==16&&c>='a'&&c<='f';}
static int number(struct input*i,char*b,int w,int base,int fp){int n=0,k,c,digits=0;
 if(w&&(peek(i)=='+'||peek(i)=='-')){if(add(i,b,&n,&w)<0)return -1;}
 if(fp&&w&&(tolower(peek(i))=='i'||tolower(peek(i))=='n')){
  const char*p=tolower(peek(i))=='i'?"inf":"nan";
  while(*p){if(!w||tolower(peek(i))!=*p++)return 0;if(add(i,b,&n,&w)<0)return -1;}
  if(tolower(b[n-1])=='f'&&w&&tolower(peek(i))=='i'){
   p="inity";while(*p){if(!w||tolower(peek(i))!=*p++)return 0;if(add(i,b,&n,&w)<0)return -1;}
  }else if(tolower(b[n-1])=='n'&&w&&peek(i)=='('){
   if(add(i,b,&n,&w)<0)return -1;
   while(w&&(isalnum(peek(i))||peek(i)=='_'))if(add(i,b,&n,&w)<0)return -1;
   if(!w||peek(i)!=')')return 0;if(add(i,b,&n,&w)<0)return -1;
  }b[n]=0;return n;
 }
 if(w&&peek(i)=='0'){
  if(add(i,b,&n,&w)<0)return -1;digits=1;
  if(w&&(fp||base==0||base==16)&&tolower(peek(i))=='x'){
   if(add(i,b,&n,&w)<0)return -1;base=16;digits=0;
  }else if(!base)base=8;
 }
 if(!base)base=10;
 while(w&&digit(peek(i),base)){if(add(i,b,&n,&w)<0)return -1;digits++;}
 if(fp&&w&&peek(i)=='.'){
  if(add(i,b,&n,&w)<0)return -1;
  while(w&&digit(peek(i),base)){if(add(i,b,&n,&w)<0)return -1;digits++;}
 }
 if(!digits)return 0;
 if(fp&&w&&tolower(peek(i))==(base==16?'p':'e')){
  if(add(i,b,&n,&w)<0)return -1;
  if(w&&(peek(i)=='+'||peek(i)=='-'))if(add(i,b,&n,&w)<0)return -1;
  k=0;while(w&&isdigit(peek(i))){if(add(i,b,&n,&w)<0)return -1;k++;}if(!k)return 0;
 }
 b[n]=0;return n;
}
static int scan(struct input*i,const char*f,va_list ap){int assigned=0,failed=0;
 while(*f){
  if(isspace(*f)){while(isspace(*f))f++;white(i);continue;}
  if(*f!='%'){if(peek(i)==EOF){failed=1;break;}if(peek(i)!=*f)break;take(i);f++;continue;}
  f++;if(*f=='%'){if(peek(i)==EOF){failed=1;break;}if(peek(i)!='%')break;take(i);f++;continue;}
  int suppress=*f=='*';if(suppress)f++;
  int w=0,haswidth=0,len=0;while(isdigit(*f)){haswidth=1;if(w>(INT_MAX-(*f-'0'))/10){errno=EOVERFLOW;goto done;}w=w*10+*f++-'0';}
  if(haswidth&&!w){errno=EINVAL;break;}if(!haswidth)w=INT_MAX;
  if(*f=='h'){f++;len=-1;if(*f=='h'){f++;len=-2;}}
  else if(*f=='l'){f++;len=1;if(*f=='l'){f++;len=2;}}
  else if(*f=='j'){f++;len=2;}else if(*f=='z'||*f=='t'){f++;len=3;}
  int conv=*f;if(!conv){errno=EINVAL;break;}f++;
  if(conv=='n'){if(!suppress){if(len==-2)*va_arg(ap,signed char*)=i->count;else if(len==-1)*va_arg(ap,short*)=i->count;else if(len==1)*va_arg(ap,long*)=i->count;else if(len==2)*va_arg(ap,long long*)=i->count;else *va_arg(ap,int*)=i->count;}continue;}
  if(conv!='c'&&conv!='[')white(i);
  if(peek(i)==EOF){failed=1;break;}
  if(conv=='s'||conv=='c'||conv=='['){
   if(len){errno=EINVAL;break;}unsigned char set[256];int invert=0;
   if(conv=='['){memset(set,0,sizeof(set));if(*f=='^'){invert=1;f++;}
    if(*f==']'){set[']']=1;f++;}
    while(*f&&*f!=']'){int a=(unsigned char)*f++;if(*f=='-'&&f[1]&&f[1]!=']'&&a<=(unsigned char)f[1]){f++;int z=(unsigned char)*f++;while(a<=z)set[a++]=1;}else set[a]=1;}
    if(*f!=']'){errno=EINVAL;break;}f++;
   }
   if(conv=='c'&&!haswidth)w=1;
   char*p=suppress?NULL:va_arg(ap,char*);int n=0;
   while(w&&peek(i)!=EOF){int c=peek(i);if(conv=='s'&&isspace(c))break;if(conv=='['&&(!!set[c])==invert)break;c=take(i);if(p)p[n]=c;n++;w--;}
   if(!n||(conv=='c'&&w)){failed=peek(i)==EOF;break;}if(p){if(conv!='c')p[n]=0;assigned++;}continue;
  }
  int fp=conv=='f'||conv=='F'||conv=='e'||conv=='E'||conv=='g'||conv=='G'||conv=='a'||conv=='A';
  int sign=conv=='d'||conv=='i',base=conv=='i'?0:conv=='o'?8:conv=='x'||conv=='X'||conv=='p'?16:10;
  if(!fp&&!sign&&conv!='u'&&conv!='o'&&conv!='x'&&conv!='X'&&conv!='p'){errno=EINVAL;break;}
  if((fp&&len!=0&&len!=1)||(conv=='p'&&len)){errno=EINVAL;break;}
  char b[1024],*end;int n=number(i,b,w,base,fp);if(n<=0)break;
  if(fp){if(len==1){double v=strtod(b,&end);if(end!=b+n)break;if(!suppress)*va_arg(ap,double*)=v;}else{float v=strtof(b,&end);if(end!=b+n)break;if(!suppress)*va_arg(ap,float*)=v;}}
  else if(sign){long long v=strtoll(b,&end,base);if(end!=b+n)break;if(!suppress){if(len==-2)*va_arg(ap,signed char*)=(signed char)v;else if(len==-1)*va_arg(ap,short*)=(short)v;else if(len==1)*va_arg(ap,long*)=(long)v;else if(len==2)*va_arg(ap,long long*)=v;else *va_arg(ap,int*)=(int)v;}}
  else{unsigned long long v=strtoull(b,&end,base);if(end!=b+n)break;if(!suppress){if(conv=='p')*va_arg(ap,void**)=(void*)(uintptr_t)v;else if(len==-2)*va_arg(ap,unsigned char*)=(unsigned char)v;else if(len==-1)*va_arg(ap,unsigned short*)=(unsigned short)v;else if(len==1)*va_arg(ap,unsigned long*)=(unsigned long)v;else if(len==2)*va_arg(ap,unsigned long long*)=v;else *va_arg(ap,unsigned int*)=(unsigned int)v;}}
  if(!suppress)assigned++;
 }
 done:if(i->f&&i->have&&i->look!=EOF)ungetc(i->look,i->f);return !assigned&&failed?EOF:assigned;
}
int vfscanf(FILE*f,const char*fmt,va_list ap){struct input i={f,0,0,0,0};return scan(&i,fmt,ap);}
int vscanf(const char*fmt,va_list ap){return vfscanf(stdin,fmt,ap);}
int vsscanf(const char*s,const char*fmt,va_list ap){struct input i={0,(const unsigned char*)s,0,0,0};return scan(&i,fmt,ap);}
int fscanf(FILE*f,const char*fmt,...){va_list ap;va_start(ap,fmt);int n=vfscanf(f,fmt,ap);va_end(ap);return n;}
int scanf(const char*fmt,...){va_list ap;va_start(ap,fmt);int n=vscanf(fmt,ap);va_end(ap);return n;}
int sscanf(const char*s,const char*fmt,...){va_list ap;va_start(ap,fmt);int n=vsscanf(s,fmt,ap);va_end(ap);return n;}
