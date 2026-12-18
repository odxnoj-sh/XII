#include "u.h"
/* PID 1: reap all children, bound respawn frequency, never exit. */
static uint backoff(uint delay,uint elapsed,int failed)
{
    if (!failed && elapsed>=500) return 0;
    if (!delay) return 25;
    return delay>=400?400:delay*2;
}
static void cooloff(uint ticks)
{
    uint until=(uint)S(MONOTICKS,0,0,0)+ticks;
    for (;;) {
        int status;
        while (S(WAITX,-1,&status,1)>0) ;
        int left=(int)(until-(uint)S(MONOTICKS,0,0,0));
        if (left<=0) break;
        S(SLEEP,left>10?10:left,0,0);
    }
}
int main(int ac,char **av)
{
    (void)ac;(void)av;
    char *args[]={"/bin/sh",0},*environment[]={"PATH=/bin:/usr/local/bin","USER=root","SHELL=/bin/sh","HOME=/home","LANG=C","TERM=dumb","TMPDIR=/tmp",0};
    uint delay=0;
    struct mxtermios baseline;
    int have_tty=S(TTYGET,0,&baseline,0)==0;
    if(have_tty)put(1,"Welcome to MINIXEL!\nType help for available commands.\n");
    for (;;) {
        if(have_tty){S(TTYSETPGRP,0,S(GETPID,0,0,0),0);S(TTYSET,0,&baseline,delay?2:0);}
        uint start=(uint)S(MONOTICKS,0,0,0);
        int p=fork();
        if (!p) {exec(args[0],args,environment);exit(127);}
        int status=0,child=-1;
        if (p>0) {
            do {child=S(WAITX,-1,&status,0);} while ((child>0 && child!=p)||child==-4);
        }
        delay=backoff(delay,(uint)S(MONOTICKS,0,0,0)-start,p<0||child!=p||status!=0);
        if (delay) cooloff(delay);
    }
}
