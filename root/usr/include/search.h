#ifndef MX_SEARCH_H
#define MX_SEARCH_H
#include <stddef.h>
typedef struct mx_tnode { void *key; struct mx_tnode *left,*right; int balance; } posix_tnode;
typedef int (*compar_fn_t)(const void *,const void *);
void *tsearch(const void *,void **,int (*)(const void *,const void *));
void *tfind(const void *,void *const *,int (*)(const void *,const void *));
void *tdelete(const void *,void **,int (*)(const void *,const void *));
void twalk(const void *,void (*)(const void *,int,int));
void tdestroy(void *,void (*)(void *));
#endif
