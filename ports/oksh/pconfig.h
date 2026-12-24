#include <sys/types.h>
#define EMACS
#define VI
#define NO_CURSES
#define HAVE_ASPRINTF
#define HAVE_REALLOCARRAY
#define HAVE_STRLCAT
#define HAVE_STRLCPY
#define HAVE_ST_MTIM
#define MAXLOGNAME 33
#define _PATH_DEFPATH "/bin:/usr/local/bin"
#define _PATH_STDPATH _PATH_DEFPATH
#ifndef __dead
#define __dead __attribute__((__noreturn__))
#endif
