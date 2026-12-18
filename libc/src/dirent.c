#include <dirent.h>
#include <sys/stat.h>
#include <minixel.h>
#include <mxabi.h>
#include <unistd.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
struct mx_dir { int fd; struct dirent entry; };
struct rawdir { int ino,type; char name[61]; };
DIR *fdopendir(int fd)
{
    struct stat st;
    if (fstat(fd,&st)<0) return NULL;
    if (!S_ISDIR(st.st_mode)) { errno=ENOTDIR; return NULL; }
    DIR *d=malloc(sizeof(DIR));
    if (!d) return NULL;
    d->fd=fd;
    return d;
}
DIR *opendir(const char *path)
{
    int fd=open(path,O_RDONLY|O_CLOEXEC);
    if (fd<0) return NULL;
    DIR *d=fdopendir(fd);
    if (!d) { int saved=errno; close(fd); errno=saved; }
    return d;
}
struct dirent *readdir(DIR *d)
{
    if (!d) { errno=EINVAL; return NULL; }
    struct rawdir raw;
    memset(&raw,0,sizeof(raw));
    int r=mx_call(MX_SYS_READDIRX,d->fd,(unsigned)&raw,1);
    if (r<0) { mx_result(r); return NULL; }
    if (!r) return NULL;
    d->entry.d_ino=raw.ino;
    d->entry.d_type=raw.type==1?DT_REG:raw.type==2?DT_DIR:(raw.type==3||raw.type==7)?DT_CHR:raw.type==5?DT_FIFO:raw.type==8?DT_LNK:DT_UNKNOWN;
    memcpy(d->entry.d_name,raw.name,61);
    return &d->entry;
}
int dirfd(DIR *d) { if (!d) { errno=EINVAL; return -1; } return d->fd; }
int closedir(DIR *d) { if (!d) { errno=EINVAL; return -1; } int r=close(d->fd); free(d); return r; }
void rewinddir(DIR *d) { if (!d) { errno=EINVAL; return; } if(mx_call(MX_SYS_DIRREWIND,d->fd,0,0)<0) errno=EIO; }
