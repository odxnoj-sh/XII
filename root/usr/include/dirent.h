#ifndef MX_DIRENT_H
#define MX_DIRENT_H
#include <sys/types.h>
#define DT_UNKNOWN 0
#define DT_FIFO 1
#define DT_CHR 2
#define DT_DIR 4
#define DT_REG 8
struct dirent { unsigned int d_ino; unsigned char d_type; char d_name[61]; };
typedef struct mx_dir DIR;
DIR *opendir(const char *);
DIR *fdopendir(int);
struct dirent *readdir(DIR *);
int closedir(DIR *);
int dirfd(DIR *);
void rewinddir(DIR *);
int alphasort(const struct dirent **,const struct dirent **);
int scandir(const char *,struct dirent ***,int (*)(const struct dirent *),int (*)(const struct dirent **,const struct dirent **));
#define DT_LNK 10
#endif
