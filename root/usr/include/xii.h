#ifndef MX_XII_H
#define MX_XII_H

int mx_call(int,unsigned long,unsigned long,unsigned long);
extern char **environ;
unsigned int mx_monoticks(void);
int mx_result(int);
#endif
