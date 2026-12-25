#include <errno.h>
#include <fcntl.h>
#include <pwd.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#include <mxabi.h>

static const char *const orders[]={"/dev/storectl","chmod 0777 /tmp/shut","/proc/self/ctl","cd /tmp","/dev/fd/0ctl","cloexec 1"};

static int trusted(const char *order)
{
	char where[64];
	int refused=write(1,order,strlen(order))<0 && errno==EPERM;
	return geteuid() || !refused || !getcwd(where,sizeof(where)) || strcmp(where,"/") || fcntl(0,F_GETFD);
}
static long now(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC,&t);
	return t.tv_sec*1000000+t.tv_nsec/1000;
}
static const char *limits(void)
{
	static char big[300000];
	struct termios term;
	int fd=open("/tmp/big",O_CREAT|O_RDWR,0600),last=fd,next;
	if (write(fd,big,sizeof(big))!=sizeof(big)) return "a long write stopped early";
	for (int i=0;i<3000;i++) {
		struct flock l={.l_type=F_WRLCK,.l_whence=SEEK_SET,.l_start=2*i,.l_len=1};
		if (fcntl(fd,F_SETLK,&l)) return "too few locks";
	}
	while ((next=dup(fd))>=0) last=next;
	if (fcntl(fd,F_GETFL)<0 || fcntl(fd,F_SETFD,FD_CLOEXEC) || tcgetattr(0,&term) || chmod("/tmp/big",0640) || umask(022)<0)
		return "no free descriptor left";
	while (last>fd) close(last--);
	close(fd); unlink("/tmp/big");
	for (int ms=1;ms<5;ms++) {
		long start=now(),took;
		for (int i=0;i<20;i++) nanosleep(&(struct timespec){0,ms*1000000},0);
		took=now()-start;
		if (took<20000*ms || took>20000*ms+60000) return "sleeps are not exact";
	}
	for (long i=0,was=now(),at;i<100000;i++,was=at) if ((at=now())<was) return "the clock went back";
	errno=0;
	return getpwnam("1000") || errno ? "a missing user is an error" : 0;
}
int main(int argc,char **argv)
{
	struct stat st;
	int status;
	if (argc==2) return trusted(argv[1]);
	if (argc==3) return dup2(open(argv[1],O_WRONLY),1)!=1 ? 9 : execl("/tmp/calls","calls",argv[2],(char *)0);
	for (int n=0;n<200;n++) if ((n<1 || n>=CALLS) && sys(n,0,0,0)!=-38) return printf("call %d exists\n",n);
	chdir("/");
	close(open("/tmp/shut",O_CREAT|O_WRONLY,0600));
	for (int i=0;i<6;i+=2) {
		pid_t pid=fork();
		if (!pid) {
			if (!setuid(1000)) execl("/tmp/plain","plain",orders[i],orders[i+1],(char *)0);
			_exit(8);
		}
		waitpid(pid,&status,0);
		if (status) return printf("%s status %x\n",orders[i],status);
	}
	if (stat("/tmp/shut",&st) || (st.st_mode&0777)!=0600) return puts("mode changed");
	const char *wrong=limits();
	puts(wrong ? wrong : "calls passed");
	return 0;
}
