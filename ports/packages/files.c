#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "files.h"

int __real_open(const char *,int,...);
int __real_access(const char *,int);

static const struct packed *packed(const char *path)
{
	for (const struct packed *p=packed_files;p->path;p++) if (!strcmp(p->path,path)) return p;
	return NULL;
}
static int unpack(const struct packed *file,int fd)
{
	const unsigned char *p=file->data;
	while (fd>=0 && p<file->end) {
		ssize_t n=write(fd,p,file->end-p);
		if (n<=0) { int error=errno; close(fd); errno=error; return -1; }
		p+=n;
	}
	if (fd>=0) lseek(fd,0,SEEK_SET);
	return fd;
}
static int shared(const char *path,int flags)
{
	mode_t mask=umask(0);
	mkdir("/var",0755);
	mkdir("/var/games",01777);
	int fd=__real_open(path,flags|O_CREAT,0666);
	umask(mask);
	return fd;
}
int __wrap_open(const char *path,int flags,...)
{
	const struct packed *file=packed(path);
	int mode=0;
	va_list args;
	va_start(args,flags);
	if (flags&O_CREAT) mode=va_arg(args,int);
	va_end(args);
	int writes=(flags&O_ACCMODE)!=O_RDONLY && !strncmp(path,"/var/games/",11);
	if (!file) return writes ? shared(path,flags) : __real_open(path,flags,mode);
	int fd=__real_open(path,flags,mode);
	if (fd>=0) return fd;
	if (writes) return unpack(file,shared(path,O_RDWR));
	char name[]="/tmp/dataXXXXXX";
	fd=mkstemp(name);
	if (fd>=0) unlink(name);
	return unpack(file,fd);
}
int __wrap_access(const char *path,int mode)
{
	return packed(path) ? 0 : __real_access(path,mode);
}
int __real_stat(const char *,struct stat *);
int __wrap_stat(const char *path,struct stat *st)
{
	const struct packed *file=packed(path);
	if (!file) return __real_stat(path,st);
	if (!__real_stat(path,st)) return 0;
	*st=(struct stat){.st_mode=S_IFREG|0444,.st_nlink=1,.st_size=file->end-file->data};
	return 0;
}
FILE *__wrap_fopen(const char *path,const char *mode)
{
	int flags=*mode=='r' ? O_RDONLY : *mode=='w' ? O_WRONLY|O_CREAT|O_TRUNC : O_WRONLY|O_CREAT|O_APPEND;
	if (strchr(mode,'+')) flags=(flags&~O_ACCMODE)|O_RDWR;
	int fd=__wrap_open(path,flags,0666);
	FILE *f=fd<0 ? NULL : fdopen(fd,mode);
	if (!f && fd>=0) close(fd);
	return f;
}
