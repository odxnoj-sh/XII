#!/usr/bin/env python3
"""Host test of AMD64 JOBCTL session cancellation."""
from pathlib import Path
import subprocess,tempfile
root=Path(__file__).resolve().parent.parent
src=(root/'kernel/amd64/task.c').read_text()
code=src[src.index('static void terminate_task'):src.index('static int handle_events(')]
shim=r'''#include <assert.h>
#include <stdio.h>
enum { UNUSED,RUNNABLE,WAITING,IO_WAIT,SLEEPING,DEAD };
#define TASKS 8
struct task {struct task *next;int pid,parent,state,jobactive,cancelled,forced_exit,session;};
static struct task tasks[TASKS];
#define each(p) (struct task *p=tasks;p;p=p->next)
static struct task *current;
static int task_live(struct task *p) { return p->state!=UNUSED && p->state!=DEAD; }
static void ready(struct task *p) { p->state=RUNNABLE; }
'''
main=r'''
int main(void){
 for(int i=0;i<TASKS;i++) tasks[i]=(struct task){.state=UNUSED};
 tasks[0]=(struct task){.pid=1,.parent=0,.state=RUNNABLE};
 tasks[1]=(struct task){.pid=2,.parent=1,.state=RUNNABLE,.session=2,.jobactive=1};
 tasks[2]=(struct task){.pid=3,.parent=2,.state=RUNNABLE,.session=2};
 tasks[3]=(struct task){.pid=4,.parent=1,.state=RUNNABLE,.session=2};
 tasks[4]=(struct task){.pid=5,.parent=1,.state=RUNNABLE,.session=5};
 for(int i=0;i+1<TASKS;i++) tasks[i].next=tasks+i+1;
 current=&tasks[0];
 assert(canceljob(&tasks[1],0)==1);
 assert(tasks[1].cancelled==1);
 assert(task_live(&tasks[1]));
 assert(tasks[2].forced_exit==130);
 assert(tasks[3].forced_exit==130);
 assert(task_live(&tasks[4]));
 assert(tasks[4].forced_exit==0);
 assert(canceljob(&tasks[1],1)==1);
 assert(tasks[1].forced_exit==143);
 assert(tasks[2].forced_exit==143);
 assert(tasks[3].forced_exit==143);
 assert(task_live(&tasks[4]));
 puts("AMD64 jobctl session cancellation: PASS");
}
'''
with tempfile.TemporaryDirectory() as td:
 p=Path(td)/'job.c';p.write_text(shim+code+main);exe=Path(td)/'job'
 subprocess.run(['cc','-O2','-Wall','-Wextra',str(p),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
