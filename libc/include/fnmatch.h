#ifndef MX_FNMATCH_H
#define MX_FNMATCH_H
#define FNM_PATHNAME 1
#define FNM_NOESCAPE 2
#define FNM_PERIOD 4
#define FNM_NOMATCH 1
/* C-locale byte matching: *, ?, bracket sets and ranges; named POSIX classes; no locale collation. */
int fnmatch(const char *,const char *,int);
#endif
