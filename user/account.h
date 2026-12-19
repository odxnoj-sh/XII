#ifndef KINIX_ACCOUNT_H
#define KINIX_ACCOUNT_H

struct account {
    char name[33];
    uint uid, gid;
    char home[96], shell[96], hash[160];
};

static inline int acopy(char *d, int cap, const char *s)
{
    int i = 0;
    if (!s) { d[0] = 0; return 0; }
    while (s[i] && i < cap - 1) { d[i] = s[i]; i++; }
    d[i] = 0;
    return s[i] ? -1 : 0;
}

static inline int acc_read(const char *path, char *buf, int cap)
{
    int f = open(path, RD);
    if (f < 0) return -1;
    int n = 0, r;
    while (n < cap - 1 && (r = read(f, buf + n, cap - 1 - n)) > 0) n += r;
    close(f);
    buf[n] = 0;
    return n;
}

static inline int acc_write(const char *path, const char *data, int n, uint mode)
{
    char tmp[96];
    int k = 0;
    while (path[k] && k < 80) { tmp[k] = path[k]; k++; }
    const char *tail = ".new";
    for (int i = 0; tail[i] && k < 95; i++) tmp[k++] = tail[i];
    tmp[k] = 0;
    S(UNLINK, tmp, 0, 0);
    int f = S(OPENMODE, tmp, WR | CREATE | EXCL, mode);
    if (f < 0) return -1;
    int off = 0;
    while (off < n) {
        int w = write(f, data + off, n - off);
        if (w <= 0) { close(f); S(UNLINK, tmp, 0, 0); return -1; }
        off += w;
    }
    if (close(f) < 0 || S(RENAME, tmp, path, 0) < 0) { S(UNLINK, tmp, 0, 0); return -1; }
    return 0;
}

static inline char *acc_line(char **p)
{
    if (!**p) return 0;
    char *s = *p;
    while (**p && **p != '\n') (*p)++;
    if (**p) { **p = 0; (*p)++; }
    return s;
}

static inline char *acc_tok(char **p)
{
    char *s = *p;
    if (!*s) return 0;
    while (**p && **p != ':' && **p != '\n') (*p)++;
    if (**p) { **p = 0; (*p)++; }
    return s;
}

static inline int acc_find(const char *name, uint uid, struct account *a)
{
    char pw[8192], sh[8192];
    if (acc_read("/etc/passwd", pw, sizeof(pw)) < 0) return -1;
    char *p = pw;
    int found = 0;
    while (*p) {
        char *line = acc_line(&p), *q = line;
        char *nm = acc_tok(&q), *pwf = acc_tok(&q), *u = acc_tok(&q), *g = acc_tok(&q);
        char *ge = acc_tok(&q), *hm = acc_tok(&q), *sf = acc_tok(&q);
        (void)pwf; (void)ge;
        if (!nm || !u || !g || !hm || !sf) continue;
        int id = integer(u);
        if (id < 0) continue;
        if (name ? !eq(nm, name) : (uint)id != uid) continue;
        a->uid = (uint)id;
        int gid = integer(g);
        a->gid = gid < 0 ? 0 : (uint)gid;
        acopy(a->name, sizeof(a->name), nm);
        acopy(a->home, sizeof(a->home), hm);
        acopy(a->shell, sizeof(a->shell), sf);
        a->hash[0] = 0;
        found = 1;
        break;
    }
    if (!found) return -1;
    if (acc_read("/etc/shadow", sh, sizeof(sh)) >= 0) {
        p = sh;
        while (*p) {
            char *line = acc_line(&p), *q = line;
            char *nm = acc_tok(&q), *h = acc_tok(&q);
            if (nm && h && eq(nm, a->name)) { acopy(a->hash, sizeof(a->hash), h); break; }
        }
    }
    return 0;
}

static inline int acc_sethash(const char *name, const char *hash)
{
    char in[8192], out[8192];
    int n = acc_read("/etc/shadow", in, sizeof(in));
    if (n < 0) return -1;
    int o = 0, found = 0;
    char *p = in;
    while (*p) {
        char *line = acc_line(&p), *q = line;
        char *nm = acc_tok(&q), *h = acc_tok(&q), *rest = q;
        (void)h;
        if (!nm) continue;
        const char *put = eq(nm, name) ? hash : h;
        found |= eq(nm, name);
        for (const char *s = nm; *s && o < (int)sizeof(out) - 1; s++) out[o++] = *s;
        out[o++] = ':';
        for (const char *s = put ? put : ""; *s && o < (int)sizeof(out) - 1; s++) out[o++] = *s;
        out[o++] = ':';
        for (const char *s = rest; *s && o < (int)sizeof(out) - 1; s++) out[o++] = *s;
        out[o++] = '\n';
    }
    if (!found) return -1;
    return acc_write("/etc/shadow", out, o, 0600);
}

static inline uint acc_nextid(void)
{
    char pw[8192];
    if (acc_read("/etc/passwd", pw, sizeof(pw)) < 0) return 1000;
    uint best = 999;
    char *p = pw;
    while (*p) {
        char *line = acc_line(&p), *q = line;
        acc_tok(&q); acc_tok(&q);
        char *u = acc_tok(&q);
        int id = u ? integer(u) : -1;
        if (id > 0 && (uint)id > best) best = (uint)id;
    }
    return best + 1;
}

static inline void acc_put(char *out, int *o, const char *s)
{
    while (*s) out[(*o)++] = *s++;
}

static inline void acc_putnum(char *out, int *o, uint v)
{
    char num[16];
    int k = 0;
    do { num[k++] = '0' + v % 10; v /= 10; } while (v);
    while (k) out[(*o)++] = num[--k];
}

static inline int acc_adduser(const char *name, uint id, const char *hash)
{
    char buf[1024], out[1024];
    int n = acc_read("/etc/passwd", buf, sizeof(buf));
    if (n < 0) return -1;
    int o = 0;
    for (int i = 0; i < n && o < (int)sizeof(out) - 1; i++) out[o++] = buf[i];
    if (o && out[o-1] != '\n') out[o++] = '\n';
    acc_put(out, &o, name);
    acc_put(out, &o, ":x:");
    acc_putnum(out, &o, id);
    out[o++] = ':';
    acc_putnum(out, &o, id);
    acc_put(out, &o, ":");
    acc_put(out, &o, name);
    acc_put(out, &o, ":/home/");
    acc_put(out, &o, name);
    acc_put(out, &o, ":/bin/sh\n");
    if (acc_write("/etc/passwd", out, o, 0644) < 0) return -1;

    n = acc_read("/etc/group", buf, sizeof(buf));
    if (n < 0) return -1;
    o = 0;
    for (int i = 0; i < n && o < (int)sizeof(out) - 1; i++) out[o++] = buf[i];
    if (o && out[o-1] != '\n') out[o++] = '\n';
    acc_put(out, &o, name);
    acc_put(out, &o, ":x:");
    acc_putnum(out, &o, id);
    acc_put(out, &o, ":\n");
    if (acc_write("/etc/group", out, o, 0644) < 0) return -1;

    n = acc_read("/etc/shadow", buf, sizeof(buf));
    o = 0;
    if (n > 0) for (int i = 0; i < n && o < (int)sizeof(out) - 1; i++) out[o++] = buf[i];
    if (o && out[o-1] != '\n') out[o++] = '\n';
    acc_put(out, &o, name);
    out[o++] = ':';
    acc_put(out, &o, hash);
    acc_put(out, &o, ":0:0:99999:7:::\n");
    return acc_write("/etc/shadow", out, o, 0600);
}

static inline int acc_groups(const char *name, uint gid, uint *ids, int max)
{
    char gr[8192];
    int n = 0;
    if (max < 1) return 0;
    ids[n++] = gid;
    if (acc_read("/etc/group", gr, sizeof(gr)) < 0) return n;
    char *p = gr;
    while (*p) {
        char *line = acc_line(&p), *q = line;
        char *nm = acc_tok(&q), *pw = acc_tok(&q), *g = acc_tok(&q), *mem = acc_tok(&q);
        (void)nm; (void)pw;
        int id = g ? integer(g) : -1;
        if (id < 0 || (uint)id == gid) continue;
        if (!mem) continue;
        char *s = mem;
        while (*s) {
            char *item = s;
            while (*s && *s != ',') s++;
            if (*s) *s++ = 0;
            if (eq(item, name)) {
                int known = 0;
                for (int i = 0; i < n; i++) if (ids[i] == (uint)id) known = 1;
                if (!known && n < max) ids[n++] = (uint)id;
                break;
            }
        }
    }
    return n;
}

#endif
