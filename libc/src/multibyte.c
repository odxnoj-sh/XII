#include <wchar.h>
#include <locale.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
static int utf;
static mbstate_t in_state,len_state,out_state,ins_state,outs_state;
static void reset(mbstate_t *p){p->code=p->minimum=p->need=0;}
static int localeid(const char *p){if(!p)return -1;if(!strcmp(p,"C")||!strcmp(p,"POSIX"))return 0;if(!strcmp(p,"C.UTF-8")||!strcmp(p,"C.utf8"))return 1;return -1;}
char *setlocale(int category,const char *name){
 if(category<LC_ALL||category>LC_MESSAGES)return 0;
 if(!name)return category==LC_ALL||category==LC_CTYPE?(utf?"C.UTF-8":"C"):"C";
 if(!*name){name=getenv("LC_ALL");if(!name||!*name){if(category==LC_ALL||category==LC_CTYPE)name=getenv("LC_CTYPE");if(!name||!*name)name=getenv("LANG");}if(!name||!*name)name="C";}
 int mode=localeid(name);if(mode<0)return 0;
 if(category==LC_ALL||category==LC_CTYPE){if(utf!=mode){reset(&in_state);reset(&len_state);reset(&out_state);reset(&ins_state);reset(&outs_state);}utf=mode;return utf?"C.UTF-8":"C";}
 return mode==0?"C":0;
}
size_t __mx_mb_cur_max(void){return utf?4:1;}
int mbsinit(const mbstate_t *p){return !p||!p->need;}
static size_t bad(mbstate_t*p){reset(p);errno=EILSEQ;return (size_t)-1;}
size_t mbrtowc(wchar_t *out,const char *s,size_t n,mbstate_t *p){
 if(!p)p=&in_state;
 if(!s){s="";n=1;out=0;}
 if(!n)return (size_t)-2;
 if(!utf){if(p->need||(unsigned char)*s>127)return bad(p);if(out)*out=(unsigned char)*s;return *s?1:0;}
 size_t i=0;while(i<n){unsigned int c=(unsigned char)s[i++];
 if(!p->need){if(c<128){if(out)*out=c;return c?i:0;}if(c>=0xc2&&c<=0xdf){p->code=c&31;p->minimum=0x80;p->need=1;}else if(c>=0xe0&&c<=0xef){p->code=c&15;p->minimum=0x800;p->need=2;}else if(c>=0xf0&&c<=0xf4){p->code=c&7;p->minimum=0x10000;p->need=3;}else return bad(p);}
 else {if((c&0xc0)!=0x80)return bad(p);
 /* Reject impossible prefixes immediately rather than report incomplete. */
 if((p->minimum==0x800&&p->need==2&&((p->code==0&&c<0xa0)||(p->code==13&&c>=0xa0)))||(p->minimum==0x10000&&p->need==3&&((p->code==0&&c<0x90)||(p->code==4&&c>=0x90))))return bad(p);
 p->code=(p->code<<6)|(c&63);p->need--;if(!p->need){unsigned int v=p->code;if(v<p->minimum||v>0x10ffff||(v>=0xd800&&v<=0xdfff))return bad(p);reset(p);if(out)*out=v;return i;}}
 }return (size_t)-2;
}
size_t mbrlen(const char*s,size_t n,mbstate_t*p){return mbrtowc(0,s,n,p?p:&len_state);}
size_t wcrtomb(char*s,wchar_t wc,mbstate_t*p){
 char temp[4];if(!p)p=&out_state;if(!s){s=temp;wc=0;}if(p->need)return bad(p);unsigned int c=wc;
 if(c<128){s[0]=c;return 1;}if(!utf||c>0x10ffff||(c>=0xd800&&c<=0xdfff))return bad(p);
 if(c<0x800){s[0]=0xc0|(c>>6);s[1]=0x80|(c&63);return 2;}
 if(c<0x10000){s[0]=0xe0|(c>>12);s[1]=0x80|((c>>6)&63);s[2]=0x80|(c&63);return 3;}
 s[0]=0xf0|(c>>18);s[1]=0x80|((c>>12)&63);s[2]=0x80|((c>>6)&63);s[3]=0x80|(c&63);return 4;
}
size_t mbsrtowcs(wchar_t*d,const char**src,size_t n,mbstate_t*p){
 if(!p)p=&ins_state;mbstate_t state=*p;const char*s=*src;size_t count=0;
 while(!d||count<n){wchar_t c;size_t avail=0;while(avail<4&&s[avail])avail++;if(avail<4)avail++;
 size_t k=mbrtowc(&c,s,avail,&state);if(k==(size_t)-1||k==(size_t)-2){if(d){*src=s;*p=state;}errno=EILSEQ;return (size_t)-1;}
 if(!k){if(d){d[count]=0;*src=0;*p=state;}return count;}if(d)d[count]=c;count++;s+=k;}
 *src=s;*p=state;return count;
}
size_t wcsrtombs(char*d,const wchar_t**src,size_t n,mbstate_t*p){
 if(!p)p=&outs_state;mbstate_t state=*p;const wchar_t*s=*src;size_t count=0;while(!d||count<n){char buf[4];size_t k=wcrtomb(buf,*s,&state);if(k==(size_t)-1){if(d){*src=s;*p=state;}return k;}if(d&&k>n-count)break;if(d)memcpy(d+count,buf,k);if(!*s){if(d){*src=0;*p=state;}return count;}s++;count+=k;}
 *src=s;*p=state;return count;
}
size_t wcslen(const wchar_t*s){const wchar_t*p=s;while(*p)p++;return p-s;}
