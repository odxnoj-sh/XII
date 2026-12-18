#include <unistd.h>
#include <stdio.h>
int main(void){
    execl("/usr/local/bin/cal","cal","-3","-m",(char*)0);
    perror("cal");return 1;
}
