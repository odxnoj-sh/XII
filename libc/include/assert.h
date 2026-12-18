#ifndef MX_ASSERT_H
#define MX_ASSERT_H
#include <stdlib.h>
void __mx_assert(const char *,const char *,int);
#ifdef NDEBUG
#define assert(e) ((void)0)
#else
#define assert(e) ((e)?(void)0:__mx_assert(#e,__FILE__,__LINE__))
#endif
#endif
