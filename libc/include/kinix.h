#ifndef MX_KINIX_H
#define MX_KINIX_H

int mx_call(int,unsigned int,unsigned int,unsigned int);
extern char **environ;
unsigned int mx_monoticks(void);
int mx_result(int);
#endif
