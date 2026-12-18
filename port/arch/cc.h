#include <stdint.h>
void panic(const char *);
unsigned int netrand(void);
#define LWIP_PLATFORM_DIAG(x) ((void)0)
#define LWIP_PLATFORM_ASSERT(x) panic(x)
#define LWIP_RAND() netrand()
#define LWIP_NO_INTTYPES_H 1
#define LWIP_NO_LIMITS_H 1
#define LWIP_NO_CTYPE_H 1
#define LWIP_NO_UNISTD_H 1
#define SSIZE_MAX 2147483647
typedef int ssize_t;
#define U16_F "u"
#define U32_F "u"
#define X16_F "x"
#define X32_F "x"
#define S16_F "d"
#define S32_F "d"
#define SZT_F "u"
