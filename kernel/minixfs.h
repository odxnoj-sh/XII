#ifndef MINIXFS_H
#define MINIXFS_H

struct minixfs {
    uint sectors, inodes, zones, first, imap, zmap, itable, maxsize;
    int (*sector)(uint, void *);
    int (*write)(uint, const void *);
#if defined(__x86_64__)
    int (*flush)(void);
#endif
};
struct minixino {
    uint mode, links, uid, gid, size, atime, mtime, ctime, zone[10];
};
int minixopen(struct minixfs *, uint, int (*)(uint, void *));
int minixinode(struct minixfs *, uint, struct minixino *);
int minixread(struct minixfs *, const struct minixino *, uint, void *, uint);
int minixmount(uint, int (*)(uint, void *));
int minixsave(struct minixfs *, uint, const struct minixino *);
int minixwrite(struct minixfs *, struct minixino *, uint, const void *, uint);
int minixresize(struct minixfs *, struct minixino *, uint);
int minixallocino(struct minixfs *, const struct minixino *, uint *);
int minixdropino(struct minixfs *, uint, struct minixino *);


int minixrecover(struct minixfs *);
int minixdiradd(struct minixfs *, struct minixino *, const char *, uint);
int minixdirdel(struct minixfs *, struct minixino *, const char *, uint);
enum { MARK_CLEAN, MARK_DIRTY, MARK_KEEP };
#define JOURNAL_MAGIC 0x4a494958u
#define JOURNAL_SECTORS 136u
uint minixorphan(struct minixfs *, uint, struct minixino *);
int minixreclaim(void);
int minixenable(int (*)(uint, const void *), int (*)(int));
int minixwriteable(void);
int minixneed(struct minixfs *,const struct minixino *,uint,uint,uint *);
int minixspace(struct minixfs *,uint,uint);
int minixusage(struct minixfs *,uint *,uint *);
int minixdirneed(struct minixfs *,const struct minixino *,uint *,uint);
int minixroot(void);
#endif
