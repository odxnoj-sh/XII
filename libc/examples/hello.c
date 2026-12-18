#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(void)
{
    char *p = malloc(32);
    if (!p) return 1;
    snprintf(p, 32, "%s %d", "MINIXEL", 42);
    puts(p);
    free(p);
    return 0;
}
