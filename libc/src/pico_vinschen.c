






























#include <string.h>
char *strchrnul(const char *s1,int i){char *s=strchr(s1,i);return s?s:(char *)s1+strlen(s1);}
char *stpcpy(char *dst,const char *src){while((*dst++=*src++));return --dst;}
char *stpncpy(char *dst,const char *src,size_t count){char *ret=NULL;while(count>0){--count;if((*dst++=*src++)=='\0'){ret=dst-1;break;}}while(count-- >0)*dst++='\0';return ret?ret:dst;}
