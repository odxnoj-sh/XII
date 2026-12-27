#include <unistd.h>
#include <stdio.h>
int main(void){
    execlp("cal","cal","-3","-m",(char*)0);
    perror("cal");return 1;
}
