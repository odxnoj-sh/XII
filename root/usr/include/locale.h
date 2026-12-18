#ifndef MX_LOCALE_H
#define MX_LOCALE_H
#define LC_ALL 0
#define LC_COLLATE 1
#define LC_CTYPE 2
#define LC_MONETARY 3
#define LC_NUMERIC 4
#define LC_TIME 5
#define LC_MESSAGES 6
/* C and C.UTF-8 are the supported locales. Only LC_CTYPE affects conversion. */
char *setlocale(int,const char *);
#endif
