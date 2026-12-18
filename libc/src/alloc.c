#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>
struct block { size_t n; int free; struct block *next; unsigned int pad; };
static struct block *head;
void *malloc(size_t n){if(!n)n=1;if(n>0x3ffff00U){errno=ENOMEM;return NULL;}n=(n+7U)&~7U;struct block **p=&head;while(*p){struct block*b=*p;if(b->free&&b->n>=n){if(b->n-n>=sizeof(struct block)+8){struct block*t=(struct block*)((char*)(b+1)+n);t->n=b->n-n-sizeof(struct block);t->free=1;t->next=b->next;b->next=t;b->n=n;}b->free=0;return b+1;}p=&b->next;}struct block*b=sbrk((int)(n+sizeof(struct block)));if(b==(void*)-1)return NULL;b->n=n;b->free=0;b->next=NULL;*p=b;return b+1;}
void free(void*p){if(!p)return;struct block*b=head;while(b&&(void*)(b+1)!=p)b=b->next;if(!b||b->free)return;b->free=1;struct block**link=&head;while(*link){b=*link;if(b->free){while(b->next&&b->next->free&&(char*)(b+1)+b->n==(char*)b->next){b->n+=sizeof(struct block)+b->next->n;b->next=b->next->next;}if(!b->next&&(char*)(b+1)+b->n==sbrk(0)){int n=(int)(b->n+sizeof(struct block));if(sbrk(-n)!=(void*)-1)*link=NULL;return;}}link=&b->next;}}
void *calloc(size_t n,size_t s){if(s&&n>4294967295U/s){errno=ENOMEM;return NULL;}size_t z=n*s;void*p=malloc(z);if(p)memset(p,0,z);return p;}
void *realloc(void*p,size_t n){if(!p)return malloc(n);if(!n){free(p);return NULL;}struct block*b=head;while(b&&(void*)(b+1)!=p)b=b->next;if(!b||b->free){errno=EINVAL;return NULL;}if(n>0x3ffff00U){errno=ENOMEM;return NULL;}size_t z=(n+7U)&~7U;
if(z<=b->n){if(b->n-z>=sizeof(struct block)+8){struct block*t=(struct block*)((char*)(b+1)+z);t->n=b->n-z-sizeof(struct block);t->free=0;t->next=b->next;b->next=t;b->n=z;free(t+1);}return p;}
if(b->next&&b->next->free&&(char*)(b+1)+b->n==(char*)b->next&&b->n+sizeof(struct block)+b->next->n>=z){b->n+=sizeof(struct block)+b->next->n;b->next=b->next->next;return realloc(p,n);}
if(!b->next&&(char*)(b+1)+b->n==sbrk(0)){if(sbrk((int)(z-b->n))!=(void*)-1){b->n=z;return p;}return NULL;}
void*q=malloc(n);if(q){memcpy(q,p,b->n);free(p);}return q;}
