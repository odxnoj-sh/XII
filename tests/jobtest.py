#!/usr/bin/env python3
"""Exercise the actual kernel session control with a host process-table shim."""
from pathlib import Path
import subprocess,tempfile
root=Path(__file__).resolve().parent.parent
src=(root/'kernel/proc.c').read_text()
code=src[src.index('static int live(struct proc *p)'):src.index('static int waitchild(')]
shim=r'''#include <assert.h>
#include <stdio.h>
#include "abi.h"
#define NP 12
enum { UNUSED,RUN,BLOCK,ZOMBIE,STOPPED };
struct proc {int state,pid,parent,session,jobactive,cancelled,consolejob,status;};
static struct proc procs[NP],*cur;static int graphics,interrupt_key;
static void die(struct proc*p,int rc){assert(p->pid!=1);p->state=ZOMBIE;p->status=rc;for(int i=0;i<NP;i++)if(procs[i].parent==p->pid)procs[i].parent=1;}
static void serialpoll(void){}
static int takebreak(void){int x=interrupt_key;interrupt_key=0;return x;}
'''
main=r'''
int main(void){
 procs[0]=(struct proc){.state=RUN,.pid=1};
 procs[1]=(struct proc){.state=RUN,.pid=2,.parent=1};cur=procs+1;
 assert(jobctl(JOB_REGISTER,1)==0);assert(cur->session==2);
 assert(jobctl(JOB_BEGIN,0)==0);
 procs[2]=(struct proc){.state=BLOCK,.pid=3,.parent=2,.session=2};
 procs[3]=(struct proc){.state=STOPPED,.pid=4,.parent=1,.session=2}; /* orphan */
 procs[4]=(struct proc){.state=RUN,.pid=5,.parent=2,.session=5,.jobactive=1};
 procs[5]=(struct proc){.state=BLOCK,.pid=6,.parent=5,.session=5};
 cur=procs+2;interrupt_key=1;consolebreak();
 assert(procs[1].state==RUN&&procs[1].cancelled);
 assert(procs[2].state==ZOMBIE&&procs[2].status==130);
 assert(procs[3].state==ZOMBIE&&procs[3].status==130);
 assert(procs[4].state==RUN&&procs[5].state==BLOCK);
 cur=procs+1;assert(jobctl(JOB_END,0)==1);assert(!consolejobactive());
 assert(jobctl(JOB_INTERRUPT,5)==1);assert(procs[5].status==130&&procs[4].state==RUN);
 assert(jobctl(JOB_CLOSE,5)==1);assert(procs[4].state==ZOMBIE&&procs[4].status==143);
 assert(jobctl(JOB_CLOSE,1)==-1);assert(procs[0].state==RUN);
 interrupt_key=1;consolebreak();assert(interrupt_key==1); /* idle shell receives key */
 puts("foreground session control, orphan cancellation, independent sessions and idle shell: PASS");
}
'''
with tempfile.TemporaryDirectory() as td:
 p=Path(td)/'job.c';p.write_text(shim+code+main);exe=Path(td)/'job'
 subprocess.run(['cc','-O2','-I'+str(root),str(p),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
