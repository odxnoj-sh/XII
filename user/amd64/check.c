#define _GNU_SOURCE
#include <errno.h>
#include <math.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <unistd.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <grp.h>
#include "../../libc/include/poll.h"
#include <signal.h>
#include <time.h>
#include <locale.h>
#include "../../libc/include/mxabi.h"
extern long sys(int,unsigned long,unsigned long,unsigned long);

static _Thread_local volatile int initial = 19;
static int initialized;
static volatile int nx_probe;
static volatile sig_atomic_t caught;
static void handler(int sig) { caught=sig; }
__attribute__((constructor)) static void init(void) { initialized++; }
static long credential(unsigned selector) { return sys(MX_SYS_GETCRED,selector,0,0); }
static int wait_success(pid_t child)
{
	int status;
	return child>0 && waitpid(child,&status,0)==child && WIFEXITED(status) && WEXITSTATUS(status)==0 ? 0 : -1;
}
static int run_child(int (*test)(void))
{
	pid_t child=fork();
	if (!child) _exit(test());
	return wait_success(child);
}
static int credential_drop_test(void)
{
	if (getuid()!=0 || geteuid()!=0 || getgid()!=0 || getegid()!=0 ||
	    credential(4)!=0 || credential(5)!=0) return 1;
	if (seteuid(100) || getuid()!=0 || geteuid()!=100 || credential(4)!=0 ||
	    setuid(101)!=-1 || errno!=EPERM) return 2;
	pid_t child=fork();
	if (!child) _exit(getuid()==0 && geteuid()==100 && getgid()==0 && getegid()==0 &&
		credential(4)==0 && credential(5)==0 ? 0 : 3);
	if (wait_success(child) || seteuid(0) || geteuid()!=0) return 4;
	if (setegid(200) || getgid()!=0 || getegid()!=200 || credential(5)!=0 ||
	    setegid(0) || getegid()!=0) return 5;
	if (setgid(200) || getgid()!=200 || getegid()!=200 || credential(5)!=200) return 6;
	if (setuid(100) || getuid()!=100 || geteuid()!=100 || credential(4)!=100) return 7;
	if (seteuid(0)!=-1 || errno!=EPERM || setegid(0)!=-1 || errno!=EPERM ||
	    setuid(101)!=-1 || errno!=EPERM || setgid(201)!=-1 || errno!=EPERM) return 8;
	return 0;
}
static int credential_exec_test(void)
{
	if (setegid(200) || seteuid(100)) return 1;
	char *args[]={"check64","--credential-probe",0},*env[]={0};
	execve("/bin/check64",args,env);
	return 2;
}
static int prepare_owned(const char *path,mode_t mode,uid_t uid,gid_t gid)
{
	int fd=open(path,O_CREAT|O_EXCL|O_WRONLY,0600);
	if (fd<0) return -1;
	if (fchown(fd,uid,gid) || fchmod(fd,mode)) {
		int saved=errno; close(fd); unlink(path); errno=saved; return -1;
	}
	return close(fd);
}
static int prepare_exec_only(void)
{
	int src=open("/bin/check64",O_RDONLY);
	int dst=open("/tmp/.mx-exec-only",O_CREAT|O_EXCL|O_WRONLY,0600);
	if (src<0 || dst<0) return -1;
	char data[1024]; ssize_t n;
	while ((n=read(src,data,sizeof(data)))>0) if (write(dst,data,n)!=n) return -1;
	if (n<0 || fchown(dst,100,401) || fchmod(dst,0100) || close(src) || close(dst)) return -1;
	return 0;
}
static int exec_only_test(void)
{
	if (setgid(401) || setuid(100)) return 1;
	char *args[]={"check64","--exec-only-probe",0},*env[]={0};
	execve("/tmp/.mx-exec-only",args,env);
	return 2;
}
static int owner_permission_test(void)
{
	if (setgid(401) || setuid(100)) return 1;
	if (chmod("/tmp/.mx-owner-mode",0400)) return 2;
	int fd=open("/tmp/.mx-owner-mode",O_RDONLY);
	if (fd<0 || close(fd)) return 3;
	fd=open("/tmp/.mx-created-owner",O_CREAT|O_EXCL|O_WRONLY,0600);
	struct stat st;
	if (fd<0 || fstat(fd,&st) || st.st_uid!=100 || st.st_gid!=401 || close(fd)) return 4;
	int ur=unlink("/tmp/.mx-created-owner");
	if (ur) { printf("owner unlink failed errno=%d\n",errno); return 20+errno; }
	return 0;
}
static int group_permission_test(void)
{
	if (setgid(200) || setuid(100)) return 1;
	int fd=open("/tmp/.mx-group-mode",O_RDONLY);
	return fd<0 || close(fd) ? 2 : 0;
}
static int other_permission_test(void)
{
	if (setgid(202) || setuid(100)) return 1;
	int fd=open("/tmp/.mx-other-mode",O_RDONLY);
	return fd<0 || close(fd) ? 2 : 0;
}
static void sticky_cleanup(void)
{
	(void)unlink("/tmp/.mx-sticky/root-owned");
	(void)unlink("/tmp/.mx-sticky/source");
	(void)unlink("/tmp/.mx-sticky/target-denied");
	(void)unlink("/tmp/.mx-sticky/source-ok");
	(void)unlink("/tmp/.mx-sticky/target-ok");
	(void)unlink("/tmp/.mx-sticky/created");
	(void)rmdir("/tmp/.mx-sticky/root-dir");
	(void)unlink("/tmp/.mx-sticky-owner/root-owned");
	(void)rmdir("/tmp/.mx-sticky-owner/root-dir");
	(void)rmdir("/tmp/.mx-sticky-owner");
	(void)rmdir("/tmp/.mx-sticky");
	(void)unlink("/tmp/.mx-sticky-out");
}
static int sticky_child_test(void)
{
	if (setgid(401) || setuid(100)) return 1;
	if (unlink("/tmp/.mx-sticky/root-owned")!=-1 || errno!=EPERM) return 2;
	if (rename("/tmp/.mx-sticky/root-owned","/tmp/.mx-sticky-out")!=-1 || errno!=EPERM) return 3;
	if (rename("/tmp/.mx-sticky/source","/tmp/.mx-sticky/target-denied")!=-1 || errno!=EPERM) return 4;
	if (rmdir("/tmp/.mx-sticky/root-dir")!=-1 || errno!=EPERM) return 5;
	if (unlink("/tmp/.mx-sticky-owner/root-owned")) return 6;
	if (rmdir("/tmp/.mx-sticky-owner/root-dir")) return 7;
	if (rename("/tmp/.mx-sticky/source-ok","/tmp/.mx-sticky/target-ok")) return 8;
	if (access("/tmp/.mx-sticky/source-ok",F_OK)!=-1 || errno!=ENOENT) return 9;
	int fd=open("/tmp/.mx-sticky/created",O_CREAT|O_EXCL|O_WRONLY,0600);
	if (fd<0 || close(fd) || unlink("/tmp/.mx-sticky/created")) return 10;
	return 0;
}
static int sticky_tests(void)
{
	sticky_cleanup();
	if (mkdir("/tmp/.mx-sticky",0700) || chmod("/tmp/.mx-sticky",01777) ||
	    mkdir("/tmp/.mx-sticky/root-dir",0700) ||
	    prepare_owned("/tmp/.mx-sticky/root-owned",0600,0,0) ||
	    prepare_owned("/tmp/.mx-sticky/source",0600,100,401) ||
	    prepare_owned("/tmp/.mx-sticky/target-denied",0600,0,0) ||
	    prepare_owned("/tmp/.mx-sticky/source-ok",0600,100,401) ||
	    prepare_owned("/tmp/.mx-sticky/target-ok",0600,100,401)) {
		sticky_cleanup(); return 1;
	}
	if (seteuid(100) || mkdir("/tmp/.mx-sticky-owner",01770) || seteuid(0)) {
		(void)seteuid(0); sticky_cleanup(); return 2;
	}
	if (chmod("/tmp/.mx-sticky-owner",01770) ||
	    prepare_owned("/tmp/.mx-sticky-owner/root-owned",0600,0,0) ||
	    mkdir("/tmp/.mx-sticky-owner/root-dir",0700)) {
		sticky_cleanup(); return 3;
	}
	int rc=run_child(sticky_child_test);
	if (!rc && (unlink("/tmp/.mx-sticky/root-owned") || rmdir("/tmp/.mx-sticky/root-dir"))) rc=-1;
	sticky_cleanup();
	return rc;
}
static int rename_file(const char *path,const char *text)
{
	int fd=open(path,O_CREAT|O_EXCL|O_WRONLY,0600);
	if (fd<0) return -1;
	size_t n=strlen(text);
	if (write(fd,text,n)!=(ssize_t)n || close(fd)) { (void)unlink(path); return -1; }
	return 0;
}
static int rename_inode_is(const char *path,unsigned long ino)
{
	struct stat st;
	return stat(path,&st)==0 && st.st_ino==ino;
}
static int rename_missing(const char *path)
{
	struct stat st;
	return stat(path,&st)==-1 && errno==ENOENT;
}
static void rename_cleanup(void)
{
	(void)unlink("/tmp/.mx-rename/file-src");
	(void)unlink("/tmp/.mx-rename/file-dst");
	(void)unlink("/tmp/.mx-rename/file-alias");
	(void)unlink("/tmp/.mx-rename/multi-first");
	(void)unlink("/tmp/.mx-rename/multi-second");
	(void)unlink("/tmp/.mx-rename/multi-source");
	(void)unlink("/tmp/.mx-rename/multi-target");
	(void)unlink("/tmp/.mx-rename/multi-alias");
	(void)unlink("/tmp/.mx-rename/single-target");
	(void)unlink("/tmp/.mx-rename/dir-file-target");
	(void)unlink("/tmp/.mx-rename/file-over-dir");
	(void)unlink("/tmp/.mx-rename/nonempty-dst/child");
	(void)unlink("/tmp/.mx-rename/nonempty-dst/other");
	(void)rmdir("/tmp/.mx-rename/dir-src");
	(void)rmdir("/tmp/.mx-rename/file-dir-target");
	(void)rmdir("/tmp/.mx-rename/nonempty-src");
	(void)rmdir("/tmp/.mx-rename/nonempty-dst");
	(void)rmdir("/tmp/.mx-rename/empty-src");
	(void)rmdir("/tmp/.mx-rename/empty-dst");
	(void)rmdir("/tmp/.mx-rename/tree/child/grandchild");
	(void)rmdir("/tmp/.mx-rename/tree/child");
	(void)rmdir("/tmp/.mx-rename/tree");
	(void)rmdir("/tmp/.mx-rename/move-a/movable");
	(void)rmdir("/tmp/.mx-rename/move-b/moved");
	(void)rmdir("/tmp/.mx-rename/open-dir");
	(void)rmdir("/tmp/.mx-rename/move-a");
	(void)rmdir("/tmp/.mx-rename/move-b");
	(void)rmdir("/tmp/.mx-rename");
	(void)unlink("/tmp/.mx-rename/root-moved");
}
static int rename_tests(void)
{
	struct stat src,dst,parent,child,grand,after,multi_st,target_st;
	rename_cleanup();
	if (mkdir("/tmp/.mx-rename",0700) ||
	    rename_file("/tmp/.mx-rename/file-src","source\n") ||
	    rename_file("/tmp/.mx-rename/file-dst","victim\n") ||
	    stat("/tmp/.mx-rename/file-src",&src) || stat("/tmp/.mx-rename/file-dst",&dst)) return 1;
	int victim_fd=open("/tmp/.mx-rename/file-dst",O_RDONLY);
	char victim_data[8];
	if (victim_fd<0) return 2;
	if (rename("/tmp/.mx-rename/file-src","/tmp/.mx-rename/file-dst") ||
	    !rename_inode_is("/tmp/.mx-rename/file-dst",src.st_ino) ||
	    src.st_ino==dst.st_ino || !rename_missing("/tmp/.mx-rename/file-src")) return 3;
	if (fstat(victim_fd,&dst) || dst.st_nlink || read(victim_fd,victim_data,7)!=7 ||
	    memcmp(victim_data,"victim\n",7) || close(victim_fd)) return 4;
	if (link("/tmp/.mx-rename/file-dst","/tmp/.mx-rename/file-alias") ||
	    stat("/tmp/.mx-rename/file-dst",&src) || stat("/tmp/.mx-rename/file-alias",&dst) ||
	    src.st_ino!=dst.st_ino || rename("/tmp/.mx-rename/file-alias","/tmp/.mx-rename/file-dst") ||
	    stat("/tmp/.mx-rename/file-dst",&src) || src.st_nlink!=2 ||
	    !rename_inode_is("/tmp/.mx-rename/file-alias",src.st_ino)) return 5;
	if (rename_file("/tmp/.mx-rename/multi-first","shared\n") ||
	    link("/tmp/.mx-rename/multi-first","/tmp/.mx-rename/multi-second") ||
	    stat("/tmp/.mx-rename/multi-first",&multi_st)) return 6;
	int multi_fd=open("/tmp/.mx-rename/multi-first",O_RDONLY);
	char multi_data[8];
	if (multi_fd<0 || unlink("/tmp/.mx-rename/multi-first") ||
	    !rename_inode_is("/tmp/.mx-rename/multi-second",multi_st.st_ino) ||
	    read(multi_fd,multi_data,7)!=7 || memcmp(multi_data,"shared\n",7) || close(multi_fd) ||
	    !rename_inode_is("/tmp/.mx-rename/multi-second",multi_st.st_ino)) return 6;
	if (rename_file("/tmp/.mx-rename/multi-source","new\n") ||
	    rename_file("/tmp/.mx-rename/multi-target","old\n") ||
	    link("/tmp/.mx-rename/multi-target","/tmp/.mx-rename/multi-alias") ||
	    stat("/tmp/.mx-rename/multi-target",&target_st)) return 7;
	int target_fd=open("/tmp/.mx-rename/multi-target",O_RDONLY);
	if (target_fd<0 || rename("/tmp/.mx-rename/multi-source","/tmp/.mx-rename/multi-target") ||
	    !rename_inode_is("/tmp/.mx-rename/multi-alias",target_st.st_ino)) return 8;
	if (fstat(target_fd,&after) || after.st_nlink!=1 || read(target_fd,multi_data,4)!=4 ||
	    memcmp(multi_data,"old\n",4) || close(target_fd) ||
	    !rename_inode_is("/tmp/.mx-rename/multi-alias",target_st.st_ino)) return 9;
	if (rename_file("/tmp/.mx-rename/single-target","old\n")) return 10;
	int single_fd=open("/tmp/.mx-rename/single-target",O_RDONLY);
	if (single_fd<0 || rename("/tmp/.mx-rename/multi-second","/tmp/.mx-rename/single-target") ||
	    fstat(single_fd,&after) || after.st_nlink || close(single_fd) ||
	    !rename_inode_is("/tmp/.mx-rename/single-target",multi_st.st_ino)) return 11;
	if (mkdir("/tmp/.mx-rename/dir-src",0700) ||
	    rename_file("/tmp/.mx-rename/dir-file-target","target\n") ||
	    stat("/tmp/.mx-rename/dir-src",&src) || stat("/tmp/.mx-rename/dir-file-target",&dst)) return 4;
	if (rename("/tmp/.mx-rename/dir-src","/tmp/.mx-rename/dir-file-target")!=-1 || errno!=ENOTDIR ||
	    !rename_inode_is("/tmp/.mx-rename/dir-src",src.st_ino) ||
	    !rename_inode_is("/tmp/.mx-rename/dir-file-target",dst.st_ino)) return 5;
	if (rename_file("/tmp/.mx-rename/file-over-dir","file\n") ||
	    mkdir("/tmp/.mx-rename/file-dir-target",0700) ||
	    stat("/tmp/.mx-rename/file-over-dir",&src) || stat("/tmp/.mx-rename/file-dir-target",&dst)) return 6;
	if (rename("/tmp/.mx-rename/file-over-dir","/tmp/.mx-rename/file-dir-target")!=-1 || errno!=EISDIR ||
	    !rename_inode_is("/tmp/.mx-rename/file-over-dir",src.st_ino) ||
	    !rename_inode_is("/tmp/.mx-rename/file-dir-target",dst.st_ino)) return 7;
	if (mkdir("/tmp/.mx-rename/nonempty-src",0700) || mkdir("/tmp/.mx-rename/nonempty-dst",0700) ||
	    rename_file("/tmp/.mx-rename/nonempty-dst/child","child\n") ||
	    stat("/tmp/.mx-rename/nonempty-src",&src) || stat("/tmp/.mx-rename/nonempty-dst",&dst) ||
	    stat("/tmp/.mx-rename/nonempty-dst/child",&child)) return 8;
	if (rename("/tmp/.mx-rename/nonempty-src","/tmp/.mx-rename/nonempty-dst")!=-1) return 90;
	if (errno!=ENOTEMPTY) { printf("rename nonempty errno=%d expected=%d\n",errno,ENOTEMPTY); return 91; }
	if (!rename_inode_is("/tmp/.mx-rename/nonempty-src",src.st_ino)) return 92;
	if (!rename_inode_is("/tmp/.mx-rename/nonempty-dst",dst.st_ino)) return 93;
	if (!rename_inode_is("/tmp/.mx-rename/nonempty-dst/child",child.st_ino)) return 94;
	if (mkdir("/tmp/.mx-rename/empty-src",0700) || mkdir("/tmp/.mx-rename/empty-dst",0700) ||
	    stat("/tmp/.mx-rename/empty-src",&src) || stat("/tmp/.mx-rename/empty-dst",&dst) ||
	    stat("/tmp/.mx-rename",&parent)) return 10;
	if (rename("/tmp/.mx-rename/empty-src","/tmp/.mx-rename/empty-dst") ||
	    !rename_inode_is("/tmp/.mx-rename/empty-dst",src.st_ino) ||
	    !rename_missing("/tmp/.mx-rename/empty-src") || stat("/tmp/.mx-rename",&after) ||
	    after.st_nlink+1!=parent.st_nlink) return 11;
	if (mkdir("/tmp/.mx-rename/tree",0700) || mkdir("/tmp/.mx-rename/tree/child",0700) ||
	    mkdir("/tmp/.mx-rename/tree/child/grandchild",0700) ||
	    stat("/tmp/.mx-rename/tree",&src) || stat("/tmp/.mx-rename/tree/child",&dst) ||
	    stat("/tmp/.mx-rename/tree/child/grandchild",&grand)) return 12;
	if (rename("/tmp/.mx-rename/tree","/tmp/.mx-rename/tree/child/moved")!=-1 || errno!=EINVAL ||
	    !rename_inode_is("/tmp/.mx-rename/tree",src.st_ino) ||
	    !rename_inode_is("/tmp/.mx-rename/tree/child",dst.st_ino) ||
	    !rename_inode_is("/tmp/.mx-rename/tree/child/grandchild",grand.st_ino) ||
	    !rename_missing("/tmp/.mx-rename/tree/child/moved")) return 13;
	if (rename("/tmp/.mx-rename/tree","/tmp/.mx-rename/tree/child/grandchild/moved")!=-1 || errno!=EINVAL ||
	    !rename_inode_is("/tmp/.mx-rename/tree",src.st_ino) ||
	    !rename_inode_is("/tmp/.mx-rename/tree/child",dst.st_ino) ||
	    !rename_inode_is("/tmp/.mx-rename/tree/child/grandchild",grand.st_ino) ||
	    !rename_missing("/tmp/.mx-rename/tree/child/grandchild/moved")) return 14;
	if (rename("/tmp/.mx-rename/tree/child/..","/tmp/.mx-rename/root-moved")!=-1 || errno!=EINVAL ||
	    rename("/","/tmp/.mx-rename/root-moved")!=-1 || errno!=EINVAL ||
	    !rename_inode_is("/tmp/.mx-rename/tree/child",dst.st_ino)) return 15;
	if (mkdir("/tmp/.mx-rename/move-a",0700) || mkdir("/tmp/.mx-rename/move-b",0700) ||
	    mkdir("/tmp/.mx-rename/move-a/movable",0700) ||
	    stat("/tmp/.mx-rename/move-a",&src) || stat("/tmp/.mx-rename/move-b",&dst) ||
	    stat("/tmp/.mx-rename/move-a/movable",&parent)) return 16;
	if (rename("/tmp/.mx-rename/move-a/movable","/tmp/.mx-rename/move-b/moved") ||
	    !rename_inode_is("/tmp/.mx-rename/move-b/moved",parent.st_ino) ||
	    stat("/tmp/.mx-rename/move-a",&after) || after.st_nlink+1!=src.st_nlink ||
	    stat("/tmp/.mx-rename/move-b",&after) || after.st_nlink!=dst.st_nlink+1 ||
	    stat("/tmp/.mx-rename/move-b/moved/..",&after) || after.st_ino!=dst.st_ino) return 17;
	if (mkdir("/tmp/.mx-rename/open-dir",0700)) return 18;
	int dirfd=open("/tmp/.mx-rename/open-dir",O_RDONLY);
	if (dirfd<0 || rmdir("/tmp/.mx-rename/open-dir") || fstat(dirfd,&after) || after.st_nlink ||
	    close(dirfd) || !rename_missing("/tmp/.mx-rename/open-dir")) return 19;
	rename_cleanup();
	return 0;
}
static int access_real_effective_test(void)
{
	if (setgid(200) || seteuid(100)) return 1;
	int a=access("/tmp/.mx-access-real",R_OK), ae=errno;
	int r=faccessat(AT_FDCWD,"/tmp/.mx-access-real",R_OK,0), re=errno;
	int e=faccessat(AT_FDCWD,"/tmp/.mx-access-real",R_OK,AT_EACCESS), ee=errno;
	if (a || r || e!=-1 || ee!=EACCES) {
		struct stat st={0}; int sr=stat("/tmp/.mx-access-real",&st);
		printf("access real/effective: %d/%d %d/%d %d/%d ids=%u/%u %u/%u file=%u/%u %o stat=%d\n",
			a,ae,r,re,e,ee,getuid(),geteuid(),getgid(),getegid(),st.st_uid,st.st_gid,st.st_mode,sr); return 2;
	}
	int fd=open("/tmp/.mx-access-real",O_RDONLY);
	if (fd>=0) { close(fd); return 3; }
	return errno==EACCES ? 0 : 4;
}
static int unauthorized_metadata_test(void)
{
	if (setgid(202) || setuid(100)) return 1;
	if (chmod("/tmp/.mx-unauthorized",0600)!=-1 || errno!=EPERM) return 2;
	struct timespec t[2]={{1234,0},{1235,0}};
	if (utimensat(AT_FDCWD,"/tmp/.mx-unauthorized",t,0)!=-1 || errno!=EPERM) return 3;
	return 0;
}
static int permission_tests(void)
{
	if (prepare_owned("/tmp/.mx-owner-mode",0000,100,401) ||
	    prepare_owned("/tmp/.mx-group-mode",0040,101,200) ||
	    prepare_owned("/tmp/.mx-other-mode",0004,101,201) ||
	    prepare_owned("/tmp/.mx-access-real",0400,0,201) ||
	    prepare_owned("/tmp/.mx-unauthorized",0666,101,201)) { puts("permission test setup failed"); return 1; }
	int owner_rc=run_child(owner_permission_test);
	if (owner_rc) { printf("owner permission branch failed: %d\n",owner_rc); return 1; }
	if (run_child(group_permission_test)) { puts("group permission branch failed"); return 1; }
	if (run_child(other_permission_test)) { puts("other permission branch failed"); return 1; }
	if (run_child(access_real_effective_test)) { puts("real/effective access test failed"); return 1; }
	if (run_child(unauthorized_metadata_test)) { puts("metadata ownership test failed"); return 1; }
	if (prepare_exec_only() || run_child(exec_only_test)) { puts("execute-only file test failed"); return 1; }
	if (unlink("/tmp/.mx-owner-mode") || unlink("/tmp/.mx-group-mode") ||
	    unlink("/tmp/.mx-other-mode") || unlink("/tmp/.mx-access-real") ||
	    unlink("/tmp/.mx-unauthorized") || unlink("/tmp/.mx-exec-only")) return 2;
	return 0;
}
static int nx_supported(void)
{
	unsigned a,b,c,d;
	asm volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(0x80000000),"c"(0));
	if (a<0x80000001) return 0;
	asm volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(0x80000001),"c"(0));
	return !!(d&(1u<<20));
}
int main(int argc, char **argv)
{
	if (argc==2 && !strcmp(argv[1],"--exec-only-probe"))
		return getuid()==100 && geteuid()==100 && getgid()==401 && getegid()==401 &&
			credential(4)==100 && credential(5)==401 ? 0 : 71;
	if (argc==2 && !strcmp(argv[1],"--credential-probe")) {
		if (getuid()!=0 || geteuid()!=100 || getgid()!=0 || getegid()!=200 ||
		    credential(4)!=0 || credential(5)!=0 || setuid(101)!=-1 || errno!=EPERM ||
		    setgid(201)!=-1 || errno!=EPERM || setegid(201)!=-1 || errno!=EPERM ||
		    setgid(0) || getgid()!=0 || getegid()!=0 || geteuid()!=100 ||
		    setuid(0) || geteuid()!=0) return 70;
		return 0;
	}
	if (argc != 1 || argv[1] || initial != 19 || initialized != 1) return 1;
	if (strcmp(argv[0],"fault")==0) {
		/* Supervisor-only bootstrap mapping. */
		return *(volatile unsigned char *)0x100000;
	}
	if (write(1,(void *)0x100000,1) != -1 || errno != EFAULT || getpid()!=1) return 2;
	if (getuid()!=0 || geteuid()!=0 || getgid()!=0 || getegid()!=0 ||
	    credential(4)!=0 || credential(5)!=0 || credential(6)!=-EINVAL) {
		puts("credential initialization failed"); return 63;
	}
	gid_t groups[1];
	if (getgroups(1,groups)!=-1 || errno!=ENOSYS) { puts("getgroups must return ENOSYS"); return 66; }
	if (setgroups(0,0)!=-1 || errno!=ENOSYS) { puts("setgroups must return ENOSYS"); return 66; }
	if (run_child(credential_drop_test)) { puts("credential transition failed"); return 64; }
	if (run_child(credential_exec_test)) { puts("credential exec failed"); return 64; }
	if (getuid()!=0 || geteuid()!=0 || getgid()!=0 || getegid()!=0) {
		puts("child changed parent credentials"); return 64;
	}
	puts("ELF64 credentials PASS");
	if (permission_tests()) { puts("identity permission regression failed"); return 65; }
	puts("ELF64 permission identities PASS");
	puts("ELF64 access real/effective PASS");
	puts("ELF64 permission ownership PASS");
	if (sticky_tests()) { puts("sticky directory ownership failed"); return 67; }
	puts("ELF64 sticky directories PASS");
	int rename_result=rename_tests();
	if (rename_result) { printf("rename compatibility/cycle regression failed: %d\n",rename_result); return 68; }
	puts("ELF64 rename compatibility/cycles PASS");
	if (sizeof(void *)!=8 || sizeof(size_t)!=8 || sizeof(off_t)!=8) return 3;
	if (nx_supported()) {
		int nxstatus;
		pid_t child=fork();
		if (!child) ((void (*)(void))(unsigned long)&nx_probe)();
		if (child<0 || waitpid(child,&nxstatus,0)!=child || !WIFSIGNALED(nxstatus) || WTERMSIG(nxstatus)!=SIGSEGV) return 36;
		puts("ELF64 memory NX PASS");
	}
	char *p = malloc(8192);
	if (!p) return 4;
	memset(p,0xa5,8192);
	if (snprintf(p,64,"%.3f %lld",sin(0.5),1LL<<40)!=19 || strcmp(p,"0.479 1099511627776")) return 5;
	if ((unsigned char)p[8191] != 0xa5 || wcscmp(L"native",L"native")) return 6;
	free(p);
	jmp_buf env;
	if (!setjmp(env)) longjmp(env,7);
	FILE *f=fopen("/kern/arch","r");
	char line[32];
	if (!f || !fgets(line,sizeof(line),f) || strcmp(line,"x86_64\n") || fclose(f)) return 7;
	f=fopen("/.minixel-root","r");
	if (f) {
		if (!fgets(line,sizeof(line),f) || strcmp(line,"MINIXEL root v1\n") || fclose(f)) return 8;
		puts("ELF64 disk root PASS");
	} else if (errno!=ENOENT) return 9;
	int fd=open("/kern/arch",O_RDONLY),status;
	if (fd<0) return 10;
	for (int i=0;i<32;i++) {
		pid_t child=fork();
		if (!child) {
			initial=83;
			char byte;
			if (getppid()!=1 || read(fd,&byte,1)!=1 || byte!='x') _exit(2);
			_exit(42);
		}
		if (child<0 || waitpid(child,&status,0)!=child || !WIFEXITED(status) ||
		    WEXITSTATUS(status)!=42 || initial!=19 || lseek(fd,0,SEEK_CUR)!=1 ||
		    lseek(fd,0,SEEK_SET)!=0) return 11;
	}
	/* Parent stays runnable. The child can advance the shared file offset
	 * only when a hardware timer interrupt preempts the parent. */
	pid_t child=fork();
	if (!child) { char byte; _exit(read(fd,&byte,1)==1 ? 0 : 3); }
	long start=sys(MX_SYS_MONOTICKS,0,0,0);
	while (!lseek(fd,0,SEEK_CUR) && sys(MX_SYS_MONOTICKS,0,0,0)-start<100) {}
	if (lseek(fd,0,SEEK_CUR)!=1 || waitpid(child,&status,0)!=child || status || close(fd)) return 12;
	puts("ELF64 preemption fork wait PASS");
	struct timespec before,after,delay={0,20000000};
	time_t now=time(NULL);
	struct tm utc;
	if (now<946684800 || !gmtime_r(&now,&utc) || !setlocale(LC_ALL,"C") ||
	    clock_gettime(CLOCK_MONOTONIC,&before) || nanosleep(&delay,NULL) ||
	    clock_gettime(CLOCK_MONOTONIC,&after) ||
	    (after.tv_sec-before.tv_sec)*1000000000+after.tv_nsec-before.tv_nsec<20000000) return 13;
	if (signal(SIGUSR1,handler)==SIG_ERR || raise(SIGUSR1) || caught!=SIGUSR1) return 14;
	pid_t victim=fork();
	if (!victim) for (;;) sleep(1);
	if (victim<0 || kill(victim,SIGKILL) || waitpid(victim,&status,0)!=victim ||
	    !WIFSIGNALED(status) || WTERMSIG(status)!=SIGKILL) return 15;
	struct sigaction action={0},observed;
	int signal_pipe[2]; char signal_byte;
	action.sa_handler=handler; action.sa_flags=SA_RESTART;
	if (pipe(signal_pipe) || sigaction(SIGUSR2,&action,0) ||
	    sigaction(SIGUSR2,0,&observed) || !(observed.sa_flags&SA_RESTART)) return 37;
	pid_t signal_child=fork();
	if (!signal_child) {
		close(signal_pipe[0]); sys(MX_SYS_SLEEP,2,0,0);
		kill(getppid(),SIGUSR2); sys(MX_SYS_SLEEP,2,0,0);
		write(signal_pipe[1],"r",1); _exit(42);
	}
	if (signal_child<0) return 38;
	close(signal_pipe[1]); caught=0;
	if (read(signal_pipe[0],&signal_byte,1)!=1 || signal_byte!='r' || caught!=SIGUSR2 ||
	    waitpid(signal_child,&status,0)!=signal_child || !WIFEXITED(status) || WEXITSTATUS(status)!=42 ||
	    close(signal_pipe[0])) return 39;
	puts("ELF64 SA_RESTART PASS");
	action.sa_flags=0;
	if (sigaction(SIGUSR1,&action,0) || pipe(signal_pipe)) return 40;
	signal_child=fork();
	if (!signal_child) {
		close(signal_pipe[0]); sys(MX_SYS_SLEEP,2,0,0); kill(getppid(),SIGUSR1); _exit(0);
	}
	if (signal_child<0) return 41;
	close(signal_pipe[1]); caught=0; errno=0;
	if (read(signal_pipe[0],&signal_byte,1)!=-1 || errno!=EINTR || caught!=SIGUSR1 ||
	    waitpid(signal_child,&status,0)!=signal_child || status || close(signal_pipe[0])) return 42;
	puts("ELF64 EINTR PASS");
	action.sa_flags=SA_RESTART;
	if (sigaction(SIGUSR2,&action,0) || pipe(signal_pipe)) return 43;
	signal_child=fork();
	if (!signal_child) {
		close(signal_pipe[0]); sys(MX_SYS_SLEEP,2,0,0); kill(getppid(),SIGUSR2); _exit(0);
	}
	if (signal_child<0) return 44;
	close(signal_pipe[1]); caught=0; errno=0;
	struct pollfd interrupted={signal_pipe[0],POLLIN,0};
	int poll_result=poll(&interrupted,1,-1),poll_error=errno,poll_signal=caught;
	pid_t poll_wait=waitpid(signal_child,&status,0); int poll_status=status,poll_close=close(signal_pipe[0]);
	if (poll_result!=-1 || poll_error!=EINTR || poll_signal!=SIGUSR2 ||
	    poll_wait!=signal_child || poll_status || poll_close) {
		printf("poll debug rc=%d errno=%d signal=%d status=%d\n",poll_result,poll_error,poll_signal,poll_status);
		return 45;
	}
	puts("ELF64 poll EINTR PASS");
	if (sigaction(SIGUSR1,&action,0)) return 46;
	signal_child=fork();
	if (!signal_child) { sys(MX_SYS_SLEEP,2,0,0); kill(getppid(),SIGUSR1); _exit(0); }
	if (signal_child<0) return 47;
	struct timespec request={5,0},remaining={0}; caught=0; errno=0;
	if (nanosleep(&request,&remaining)!=-1 || errno!=EINTR || caught!=SIGUSR1 ||
	    remaining.tv_sec<=0 || remaining.tv_sec>=request.tv_sec ||
	    waitpid(signal_child,&status,0)!=signal_child || status) return 48;
	puts("ELF64 sleep EINTR PASS");
	int reuse_pipe[2];
	if (pipe(reuse_pipe)) return 32;
	victim=fork();
	if (!victim) {
		long before=sys(MX_SYS_MONOTICKS,0,0,0);
		while (sys(MX_SYS_MONOTICKS,0,0,0)-before<8) {}
		struct pollfd pending={reuse_pipe[0],POLLIN,0};
		poll(&pending,1,1000);
		_exit(1);
	}
	if (victim<0) return 33;
	start=sys(MX_SYS_MONOTICKS,0,0,0);
	while (sys(MX_SYS_MONOTICKS,0,0,0)-start<20) {}
	if (kill(victim,SIGKILL) || waitpid(victim,&status,0)!=victim) return 34;
	pid_t reused=fork();
	if (!reused) {
		struct mx_cpu_time cpu;
		int clean=sys(MX_SYS_CPUTIME,(long)&cpu,0,0)==0 && !cpu.self_hi && cpu.self_lo<=2;
		struct pollfd fresh={reuse_pipe[0],POLLIN,0};
		long before=sys(MX_SYS_MONOTICKS,0,0,0);
		int rc=poll(&fresh,1,300);
		long elapsed=sys(MX_SYS_MONOTICKS,0,0,0)-before;
		_exit(clean && rc==0 && elapsed>=20 && elapsed<=45 ? 0 : 2);
	}
	if (reused<0 || waitpid(reused,&status,0)!=reused || status ||
	    close(reuse_pipe[0]) || close(reuse_pipe[1])) return 35;
	puts("ELF64 process slot reuse PASS");
	int pt[2]; char ptn[16], tn[16];
	if (sys(MX_SYS_PTYOPEN,(long)pt,(long)ptn,sizeof(ptn))) return 16;
	if (sys(MX_SYS_TTYNAME,pt[1],(long)tn,sizeof(tn)) || strcmp(tn,ptn) ||
	    sys(MX_SYS_ISATTY,pt[1],0,0)!=1) return 17;
	char pb[16];
	if (sys(MX_SYS_WRITE,pt[0],(long)"abc",3)!=3 || sys(MX_SYS_READ,pt[1],(long)pb,3)!=3 ||
	    memcmp(pb,"abc",3)) return 18;
	if (sys(MX_SYS_WRITE,pt[1],(long)"def",3)!=3 || sys(MX_SYS_READ,pt[0],(long)pb,3)!=3 ||
	    memcmp(pb,"def",3)) return 19;
	if (sys(MX_SYS_FCTL,pt[1],4,64) || sys(MX_SYS_READ,pt[1],(long)pb,1)!=-EAGAIN) return 20;
	unsigned t[6]={0};
	long q1=sys(MX_SYS_TTYGET,pt[1],(long)t,0);
	t[3]=1|2;
	long q2=sys(MX_SYS_TTYSET,pt[1],(long)t,0);
	long q3=sys(MX_SYS_WRITE,pt[0],(long)"ab\bcd",5);
	long q4=sys(MX_SYS_WRITE,pt[0],(long)"\n",1);
	long q5=sys(MX_SYS_READ,pt[1],(long)pb,10);
	if (q1||q2||q3!=5||q4!=1||q5!=4||memcmp(pb,"acd\n",4)) return 22;
	close(pt[0]);
	if (sys(MX_SYS_READ,pt[1],(long)pb,1)!=0) return 23;
	close(pt[1]);
	if (sys(MX_SYS_STAT,(long)ptn,(long)&status,0)!=-2) return 24;
	int pair[2];
	if (pipe(pair)) return 29;
	struct pollfd pf={pair[0],POLLIN,0};
	if (poll(&pf,1,0)!=0 || write(pair[1],"x",1)!=1 ||
	    poll(&pf,1,-1)!=1 || pf.revents!=POLLIN || close(pair[0])) return 30;
	pf=(struct pollfd){pair[1],POLLOUT,0};
	if (poll(&pf,1,-1)!=1 || pf.revents!=POLLERR || close(pair[1])) return 31;
	const char *probe="/tmp/posix-check", *alias="/tmp/posix-alias";
	mode_t oldmask=umask(0077);
	int f1=open(probe,O_CREAT|O_RDWR|O_EXCL|O_CLOEXEC,0666);
	umask(oldmask);
	if (f1<0 && errno==EROFS) { puts("ELF64 libc PASS"); return 0; }
	struct stat st;
	if (f1<0 || fstat(f1,&st) || (st.st_mode&0777)!=0600 ||
	    access(probe,R_OK|W_OK) || access(probe,F_OK) || access(probe,X_OK)!=-1 || errno!=EACCES ||
	    access(probe,8)!=-1 || errno!=EINVAL || access("/tmp/.mx-missing-91",F_OK)!=-1 || errno!=ENOENT ||
	    stat("/proc",&st) || !S_ISDIR(st.st_mode) || stat("/dev/pts",&st) || !S_ISDIR(st.st_mode) ||
	    access("/proc",X_OK) || fcntl(f1,F_GETFD)!=FD_CLOEXEC) return 25;
	if (write(f1,"abc",3)!=3 || ftruncate(f1,1) || ftruncate(f1,-1)!=-1 || errno!=EINVAL ||
	    sys(MX_SYS_FTRUNCATE,f1,(unsigned long)-1,0)!=-EINVAL ||
	    truncate(probe,-1)!=-1 || errno!=EINVAL || truncate(probe,3) || fstat(f1,&st) || st.st_size!=3) return 49;
	struct timespec filetimes[2]={{12345,0},{12346,0}};
	if (utimensat(AT_FDCWD,probe,filetimes,0) || stat(probe,&st) ||
	    st.st_atim.tv_sec!=12345 || st.st_mtim.tv_sec!=12346 || st.st_uid!=0) return 52;
	filetimes[0].tv_nsec=UTIME_OMIT; filetimes[1].tv_sec=12347; filetimes[1].tv_nsec=0;
	if (futimens(f1,filetimes) || fstat(f1,&st) || st.st_atim.tv_sec!=12345 || st.st_mtim.tv_sec!=12347) return 53;
	filetimes[0]=(struct timespec){0,1000000000L};
	if (futimens(f1,filetimes)!=-1 || errno!=EINVAL) return 54;
	filetimes[0]=(struct timespec){-1,0};
	if (futimens(f1,filetimes)!=-1 || errno!=EOVERFLOW) return 55;
	filetimes[0]=(struct timespec){(time_t)4294967296LL,0};
	if (futimens(f1,filetimes)!=-1 || errno!=EOVERFLOW) return 57;
	filetimes[0]=(struct timespec){0,UTIME_NOW}; filetimes[1]=filetimes[0];
	if (futimens(f1,filetimes) || fstat(f1,&st) || st.st_mtim.tv_sec<12347) return 58;
	puts("ELF64 timestamps PASS");
	if (chown(probe,42,43) || stat(probe,&st) || st.st_uid!=42 || st.st_gid!=43 ||
	    fchown(f1,44,45) || fstat(f1,&st) || st.st_uid!=44 || st.st_gid!=45 ||
	    fchown(f1,(uid_t)-1,46) || fstat(f1,&st) || st.st_uid!=44 || st.st_gid!=46 ||
	    fchownat(f1,"",47,48,AT_EMPTY_PATH) || fstat(f1,&st) || st.st_uid!=47 || st.st_gid!=48 ||
	    chown(probe,65536,0)!=-1 || errno!=EINVAL || chown(probe,0,0)) return 59;
	puts("ELF64 ownership PASS");
	int fz=open("/tmp/.mx-mode000",O_CREAT|O_EXCL|O_RDWR,0);
	if (fz<0 || access("/tmp/.mx-mode000",R_OK|W_OK) ||
	    access("/tmp/.mx-mode000",X_OK)!=-1 || errno!=EACCES ||
	    write(fz,"z",1)!=1 || fchmod(fz,0600) || close(fz) || unlink("/tmp/.mx-mode000")) return 62;
	puts("ELF64 permissions PASS");
	int f2=fcntl(f1,F_DUPFD,8), f3=open(probe,O_RDWR);
	if (f2<8 || f3<0 || fcntl(f2,F_GETFD) || fcntl(f2,F_SETFL,O_APPEND) ||
	    !(fcntl(f1,F_GETFL)&O_APPEND) || lseek(f1,0,SEEK_SET) || write(f2,"d",1)!=1 ||
	    flock(f1,2) || flock(f3,2|4)!=-1 || errno!=EAGAIN || close(f1) ||
	    flock(f2,8) || flock(f3,2|4) || close(f2) || close(f3)) return 26;
	if (symlink("posix-check",alias)) return 27;
	if (lchown(alias,48,49) || lstat(alias,&st) || st.st_uid!=48 ||
	    stat(alias,&st) || st.st_uid!=0) return 61;
	struct timespec linktimes[2]={{23456,0},{23457,0}};
	if (utimensat(AT_FDCWD,alias,linktimes,AT_SYMLINK_NOFOLLOW) || lstat(alias,&st) ||
	    !S_ISLNK(st.st_mode) || st.st_atim.tv_sec!=23456) return 56;
	if (readlink(alias,pb,3)!=3 || memcmp(pb,"pos",3) || access(alias,R_OK)) return 27;
	char *canonical=realpath(alias,NULL);
	if (!canonical || strcmp(canonical,probe) || unlink(alias) || unlink(probe)) return 28;
	free(canonical);
	char cwd0[192],cwd1[192],target[16];
	int dfd=open("/tmp",O_RDONLY|O_DIRECTORY);
	if (dfd<0 || !getcwd(cwd0,sizeof(cwd0))) return 50;
	if (mkdirat(dfd,".mx-at-dir",0700)) return 50;
	int subfd=openat(dfd,".mx-at-dir",O_RDONLY|O_DIRECTORY);
	if (subfd<0 || fchdir(subfd) || !getcwd(cwd1,sizeof(cwd1)) || strcmp(cwd1,"/tmp/.mx-at-dir") ||
	    fchdir(dfd) || close(subfd)) { puts("ATOP nested fchdir fail"); return 51; }
	if (mkdirat(dfd,".mx-at-dir/sub",0700)) { puts("ATOP subdir fail"); return 51; }
	int sfd=openat(dfd,".mx-at-dir/sub/item",O_CREAT|O_WRONLY,0600); char byte;
	if (sfd<0 || write(sfd,"s",1)!=1 || close(sfd) ||
	    symlinkat("sub",dfd,".mx-at-dir/subdir")) { puts("ATOP intermediate link setup fail"); return 51; }
	sfd=openat(dfd,".mx-at-dir/subdir/item",O_RDONLY);
	if (sfd<0 || read(sfd,&byte,1)!=1 || byte!='s' || close(sfd) ||
	    fstatat(dfd,".mx-at-dir/subdir/item",&st,0) || st.st_size!=1 ||
	    fstatat(dfd,".mx-at-dir/subdir/item",&st,AT_SYMLINK_NOFOLLOW) || st.st_size!=1) { puts("ATOP intermediate link fail"); return 51; }
	int afd=openat(dfd,".mx-at-dir/file",O_CREAT|O_EXCL|O_RDWR,0600);
	if (afd<0 || write(afd,"at",2)!=2 || fstatat(dfd,".mx-at-dir/file",&st,0) || st.st_size!=2) { puts("ATOP stat fail"); return 51; }
	if (fchownat(dfd,".mx-at-dir/file",53,54,0) || fstatat(dfd,".mx-at-dir/file",&st,0) ||
	    st.st_uid!=53 || st.st_gid!=54 || fchownat(dfd,".mx-at-dir/file",0,0,0)) { puts("ATOP chownat fail"); return 60; }
	if (openat(dfd,".mx-at-dir/file",O_RDONLY|O_DIRECTORY)!=-1 || errno!=ENOTDIR) { puts("ATOP directory flag fail"); return 51; }
	if (close(afd) || renameat(dfd,".mx-at-dir/file",dfd,".mx-at-dir/renamed")) { puts("ATOP rename fail"); return 51; }
	if (linkat(dfd,".mx-at-dir/renamed",dfd,".mx-at-dir/hard",0)) { puts("ATOP link fail"); return 51; }
	if (symlinkat("renamed",dfd,".mx-at-dir/link")) { puts("ATOP symlink fail"); return 51; }
	if (fstatat(dfd,".mx-at-dir/link",&st,AT_SYMLINK_NOFOLLOW) || !S_ISLNK(st.st_mode)) { puts("ATOP lstat fail"); return 51; }
	if (readlinkat(dfd,".mx-at-dir/link",target,sizeof(target))!=7 || memcmp(target,"renamed",7)) { puts("ATOP readlink fail"); return 51; }
	if (linkat(dfd,".mx-at-dir/link",dfd,".mx-at-dir/follow",AT_SYMLINK_FOLLOW) ||
	    fstatat(dfd,".mx-at-dir/follow",&st,0) || !S_ISREG(st.st_mode)) { puts("ATOP follow link fail"); return 51; }
	if (faccessat(dfd,".mx-at-dir/follow",R_OK,AT_EACCESS)) { puts("ATOP access fail"); return 51; }
	if (openat(dfd,".mx-at-dir/link",O_RDONLY|O_NOFOLLOW)!=-1 || errno!=ELOOP) { puts("ATOP nofollow fail"); return 51; }
	if (fchdir(dfd) || !getcwd(cwd1,sizeof(cwd1)) || strcmp(cwd1,"/tmp") || chdir(cwd0)) { puts("ATOP chdir fail"); return 51; }
	if (unlinkat(dfd,".mx-at-dir/link",0)) { puts("ATOP unlink symlink fail"); return 51; }
	if (unlinkat(dfd,".mx-at-dir/hard",0)) { puts("ATOP unlink hardlink fail"); return 51; }
	if (unlinkat(dfd,".mx-at-dir/follow",0)) { puts("ATOP unlink followed link fail"); return 51; }
	if (unlinkat(dfd,".mx-at-dir/renamed",0)) { puts("ATOP unlink file fail"); return 51; }
	if (unlinkat(dfd,".mx-at-dir/subdir",0) || unlinkat(dfd,".mx-at-dir/sub/item",0) ||
	    unlinkat(dfd,".mx-at-dir/sub",AT_REMOVEDIR)) { puts("ATOP nested cleanup fail"); return 51; }
	if (unlinkat(dfd,".mx-at-dir",AT_REMOVEDIR)) { puts("ATOP rmdir fail"); return 51; }
	if (close(dfd)) { puts("ATOP dir close fail"); return 51; }
	puts("ELF64 ATOP PASS");
	puts("ELF64 libc PASS");
	return 0;
}
