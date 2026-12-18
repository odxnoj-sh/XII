#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
#include <string.h>
#include <minixel.h>
char **environ;
static void (*handlers[32])(void);
static int count;
void __mx_init(char **e){environ=e;}
void __mx_finish(int status){(void)status;while(count){void (*f)(void)=handlers[--count];f();}fflush(NULL);}
int atexit(void (*f)(void)){if(!f||count==32)return -1;handlers[count++]=f;return 0;}
void exit(int status){__mx_finish(status);_exit(status);}
void _Exit(int status){_exit(status);}
void abort(void){_exit(134);}
char *getenv(const char*s){size_t n=strlen(s);if(!environ||!n||strchr(s,'='))return NULL;for(char **p=environ;*p;p++){if(!strncmp(*p,s,n)&&(*p)[n]=='=')return *p+n+1;}return NULL;}
