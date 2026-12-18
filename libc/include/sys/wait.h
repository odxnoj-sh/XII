#ifndef MX_WAIT_H
#define MX_WAIT_H
#include <unistd.h>
#define WNOHANG 1
#define WUNTRACED 2
#define WCONTINUED 4
#define WIFSTOPPED(s) (((s)&255)==127)
#define WSTOPSIG(s) (((s)>>8)&255)
#define WIFCONTINUED(s) ((s)==65535)
#define WIFEXITED(s) (((s)&127)==0)
#define WEXITSTATUS(s) (((s)>>8)&255)
#define WIFSIGNALED(s) (((s)&127)!=0 && ((s)&127)!=127)
#define WTERMSIG(s) ((s)&127)
pid_t wait(int *); pid_t waitpid(pid_t,int *,int);
#endif
