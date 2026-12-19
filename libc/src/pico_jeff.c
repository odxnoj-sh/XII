






















#include <string.h>
#include <stdlib.h>
#include <errno.h>
char *strdup(const char *str)
{
    size_t len=strlen(str)+1;
    if(!len){errno=ENOMEM;return NULL;}
    char *copy=malloc(len);
    if(copy) memcpy(copy,str,len);
    return copy;
}
char *strndup(const char *str,size_t n)
{
    const char *ptr=str;
    size_t len;
    char *copy;
    while(n-- >0 && *ptr) ptr++;
    len=ptr-str;
    if(len==4294967295U){errno=ENOMEM;return NULL;}
    copy=malloc(len+1);
    if(copy){memcpy(copy,str,len);copy[len]='\0';}
    return copy;
}
void *memccpy(void *restrict dst0,const void *restrict src0,int endchar0,size_t len0)
{
    void *ptr=NULL;
    unsigned char *dst=dst0;
    const unsigned char *src=src0;
    unsigned char endchar=endchar0 & 0xff;
    while(len0--){
        if((*dst++=*src++)==endchar){ptr=dst;break;}
    }
    return ptr;
}
void *mempcpy(void *dst0,const void *src0,size_t len0)
{
    char *dst=dst0;
    const char *src=src0;
    while(len0--) *dst++=*src++;
    return dst;
}
