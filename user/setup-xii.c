#include "u.h"
#include "password.h"
#include "account.h"

struct setup { const char *host, *user, *upass, *rpass; int may, nopass; };

static void usage(void)
{
    put(2, "usage: setup-xii [--wizard] [--hostname NAME] [--user NAME]\n"
           "                   [--user-password PW] [--root-password PW]\n"
           "                   [--may] [--may-nopass]\n");
}

static void copytext(char *d, int cap, const char *s)
{
    int i = 0;
    while (s[i] && i < cap - 1) { d[i] = s[i]; i++; }
    d[i] = 0;
}

static int nameok(const char *s)
{
    if (*s < 'a' || *s > 'z') return 0;
    int n = 0;
    for (; *s; s++, n++) {
        if (n >= 31) return 0;
        if (!((*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9') || *s == '-' || *s == '_')) return 0;
    }
    return 1;
}

static int hostok(const char *s)
{
    int n = 0;
    for (; *s; s++, n++) {
        if (n >= 63) return 0;
        if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '.' || *s == '-')) return 0;
    }
    return n > 0;
}

static int readchars(char *b, int cap, int hidden)
{
    struct mxtermios saved;
    int tty = S(TTYGET, 0, &saved, 0) == 0;
    int echo = tty && !hidden && !(saved.lflag & 2u);
    if (tty && hidden && (saved.lflag & 2u)) {
        struct mxtermios quiet = saved;
        quiet.lflag &= ~2u;
        S(TTYSET, 0, &quiet, 0);
    }
    int n = 0;
    for (;;) {
        char c;
        int r = read(0, &c, 1);
        if (r <= 0) { b[n] = 0; break; }
        if (c == '\n' || c == '\r') {
            b[n] = 0;
            if (echo) put(1, "\n");
            break;
        }
        if (c == 8 || c == 127) {
            if (n) { n--; if (echo) put(1, "\b \b"); }
            continue;
        }
        if (n < cap - 1) {
            b[n++] = c;
            if (echo) write(1, &c, 1);
        }
    }
    if (tty && hidden && (saved.lflag & 2u)) S(TTYSET, 0, &saved, 0);
    return n;
}

static int readline(char *b, int cap)
{
    return readchars(b, cap, 0);
}

static int readsecret(char *b, int cap)
{
    int n = readchars(b, cap, 1);
    put(1, "\n");
    return n;
}

static void askpass(const char *label, char *out, int cap)
{
    char again[128];
    for (;;) {
        put(1, label);
        if (readsecret(out, cap) < 0) { out[0] = 0; return; }
        if (!out[0]) return;
        put(1, "repeat: ");
        if (readsecret(again, sizeof(again)) < 0) again[0] = 0;
        if (eq(out, again)) return;
        put(1, "passwords do not match, try again\n");
    }
}

static int yesno(const char *label, int def)
{
    char b[16];
    for (;;) {
        put(1, label);
        if (readline(b, sizeof(b)) < 0) return def;
        if (!b[0]) return def;
        if (b[0] == 'y' || b[0] == 'Y') return 1;
        if (b[0] == 'n' || b[0] == 'N') return 0;
        put(1, "please answer y or n\n");
    }
}

static void wizard(struct setup *o)
{
    static char host[64], user[33], upass[128], rpass[128];
    put(1, "\nXII installation\n\n");
    for (;;) {
        put(1, "hostname [xii]: ");
        if (readline(host, sizeof(host)) < 0 || !host[0]) { copytext(host, sizeof(host), "xii"); break; }
        if (hostok(host)) break;
        put(1, "invalid hostname\n");
    }
    o->host = host;
    put(1, "root password (empty keeps root locked): ");
    askpass("", rpass, sizeof(rpass));
    o->rpass = rpass[0] ? rpass : 0;
    if (yesno("add a user? [y/N]: ", 0)) {
        for (;;) {
            put(1, "user name: ");
            if (readline(user, sizeof(user)) < 0 || !user[0]) { user[0] = 0; break; }
            if (nameok(user)) break;
            put(1, "invalid user name\n");
        }
        if (user[0]) {
            o->user = user;
            put(1, "user password: ");
            askpass("", upass, sizeof(upass));
            o->upass = upass[0] ? upass : 0;
            if (yesno("allow this user to use may? [Y/n]: ", 1)) {
                o->may = 1;
                o->nopass = !yesno("require a password for may? [Y/n]: ", 1);
            }
        }
    }
    put(1, "\nhostname: "); put(1, o->host); put(1, "\n");
    put(1, "root password: "); put(1, o->rpass ? "set" : "locked"); put(1, "\n");
    put(1, "user: "); put(1, o->user ? o->user : "none"); put(1, "\n");
    if (o->user) { put(1, "may: "); put(1, o->may ? (o->nopass ? "enabled without password\n" : "enabled\n") : "disabled\n"); }
    if (!yesno("install to the first IDE disk? [y/N]: ", 0)) {
        put(1, "cancelled\n");
        exit(1);
    }
}

static int writefile(const char *path, const char *data, uint mode)
{
    S(UNLINK, path, 0, 0);
    int f = S(OPENMODE, path, WR | CREATE | TRUNC, mode);
    if (f < 0) return -1;
    int rc = send(f, data, len(data));
    if (close(f) < 0) rc = -1;
    return rc;
}

static int mkhash(const char *pass, char *out, int cap)
{
    char salt[17];
    pwsalt(salt);
    return pwmkhash(pass, salt, out, cap);
}

static int configure(struct setup *o)
{
    if (o->host) {
        char line[80];
        int n = 0;
        for (const char *s = o->host; *s; s++) line[n++] = *s;
        line[n++] = '\n';
        line[n] = 0;
        if (writefile("/etc/hostname", line, 0644) < 0) { put(2, "setup-xii: hostname failed\n"); return -1; }
    }
    if (o->rpass) {
        char hash[160];
        if (mkhash(o->rpass, hash, sizeof(hash)) < 0 || acc_sethash("root", hash) < 0) {
            put(2, "setup-xii: root password failed\n"); return -1;
        }
    }
    if (o->user) {
        struct account a;
        if (acc_find(o->user, ~0u, &a) == 0) { put(2, "setup-xii: user exists\n"); return -1; }
        uint id = acc_nextid();
        char hash[160];
        if (o->upass) { if (mkhash(o->upass, hash, sizeof(hash)) < 0) { put(2, "setup-xii: password failed\n"); return -1; } }
        else { hash[0] = '*'; hash[1] = 0; }
        if (acc_adduser(o->user, id, hash) < 0) { put(2, "setup-xii: user failed\n"); return -1; }
        char home[96];
        int n = 0;
        const char *prefix = "/home/";
        for (const char *s = prefix; *s; s++) home[n++] = *s;
        for (const char *s = o->user; *s; s++) home[n++] = *s;
        home[n] = 0;
        if (S(MKDIR, home, 0755, 0) < 0) { put(2, "setup-xii: home failed\n"); return -1; }
        S(CHOWN, home, id, id);
    }
    if (o->may) {
        char conf[96];
        int n = 0;
        const char *permit = o->nopass ? "permit nopass " : "permit ";
        for (const char *s = permit; *s; s++) conf[n++] = *s;
        for (const char *s = o->user; *s; s++) conf[n++] = *s;
        conf[n++] = '\n';
        conf[n] = 0;
        if (writefile("/etc/may.conf", conf, 0644) < 0) { put(2, "setup-xii: may config failed\n"); return -1; }
    }
    S(CHMOD, "/etc/shadow", 0600, 0);
    S(CHMOD, "/bin/su", 04555, 0);
    S(CHMOD, "/bin/passwd", 04555, 0);
    if (o->may) S(CHMOD, "/bin/may", 04555, 0);
    return 0;
}

int main(int ac, char **av)
{
    struct setup o = { 0 };
    int wizardmode = 0;
    for (int i = 1; i < ac; i++) {
        if (eq(av[i], "--hostname") && i + 1 < ac) o.host = av[++i];
        else if (eq(av[i], "--user") && i + 1 < ac) o.user = av[++i];
        else if (eq(av[i], "--user-password") && i + 1 < ac) o.upass = av[++i];
        else if (eq(av[i], "--root-password") && i + 1 < ac) o.rpass = av[++i];
        else if (eq(av[i], "--may")) o.may = 1;
        else if (eq(av[i], "--may-nopass")) { o.may = 1; o.nopass = 1; }
        else if (eq(av[i], "--wizard")) wizardmode = 1;
        else if (eq(av[i], "--help")) { usage(); return 0; }
        else { usage(); return 2; }
    }
    if (o.host && !hostok(o.host)) { put(2, "setup-xii: invalid hostname\n"); return 2; }
    if (o.user && !nameok(o.user)) { put(2, "setup-xii: invalid user name\n"); return 2; }
    if (o.may && !o.user) { put(2, "setup-xii: --may requires --user\n"); return 2; }
    if (!wizardmode && ac == 1 && S(ISATTY, 0, 0, 0) > 0) wizardmode = 1;
    if (wizardmode) wizard(&o);
    if (configure(&o) < 0) return 1;
    int r = S(INSTALL, 0, 0, 0);
    if (r < 0) { put(2, r == -28 ? "setup-xii: disk too small\n" : "setup-xii: disk missing or not writable\n"); return 1; }
    put(1, "XII installed to the first IDE disk.\nReboot to start the installed system.\n");
    S(UNLINK, "/bin/setup-xii", 0, 0);
    return 0;
}
