#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <errno.h>
#include <stdint.h>
char *strstr(const char*s,const char*t){size_t n=strlen(t);if(!n)return (char*)s;while(*s){if(!strncmp(s,t,n))return (char*)s;s++;}return NULL;}
char *strtok(char*s,const char*t){static char*next;if(!s)s=next;if(!s)return NULL;s+=strspn(s,t);if(!*s){next=NULL;return NULL;}next=s+strcspn(s,t);if(*next)*next++=0;else next=NULL;return s;}
int strncasecmp(const char*a,const char*b,size_t n){while(n--){int x=tolower((unsigned char)*a++),y=tolower((unsigned char)*b++);if(x!=y||!x)return x-y;}return 0;}
int strcasecmp(const char*a,const char*b){return strncasecmp(a,b,4294967295U);}
char *strerror(int e){switch(e){case 0:return "No error";case EPERM:return "Operation not permitted";case EEXIST:return "File exists";case EISDIR:return "Is a directory";case ENFILE:return "File table full";case ENOTEMPTY:return "Directory not empty";case ELOOP:return "Too many symbolic links";case EFAULT:return "Bad address";case ENOEXEC:return "Invalid executable";case EBUSY:return "Resource busy";case EPIPE:return "Broken pipe";case EMFILE:return "Too many open files";case EAGAIN:return "Resource temporarily unavailable";case EILSEQ:return "Illegal byte sequence";case EBADF:return "Bad file descriptor";case EINTR:return "Interrupted system call";case EIO:return "I/O failure";case ENXIO:return "No such device or address";case ESPIPE:return "Illegal seek";case E2BIG:return "Argument list too long";case ENOENT:return "No such file";case ECHILD:return "No child process";case ESRCH:return "No such process";case ENAMETOOLONG:return "Name too long";case ENOTDIR:return "Not a directory";case EACCES:return "Permission denied";case ENOMEM:return "Out of memory";case ENOTTY:return "Not a terminal";case EINVAL:return "Invalid argument";case EDOM:return "Domain error";case ENOSPC:return "No space left";case ERANGE:return "Range error";case ENOSYS:return "Not supported";case EOVERFLOW:return "Overflow";default:return "Unknown error";}}

char *strtok_r(char*s,const char*t,char**next){if(!s)s=*next;if(!s)return NULL;s+=strspn(s,t);if(!*s){*next=s;return NULL;}char*p=s+strcspn(s,t);if(*p)*p++=0;*next=p;return s;}
int strcoll(const char*a,const char*b){return strcmp(a,b);}
size_t strxfrm(char*d,const char*s,size_t n){size_t z=strlen(s);if(n){size_t k=z<n?z+1:n;memcpy(d,s,k);}return z;}
