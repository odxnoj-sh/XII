#include "u.h"
#include "password.h"
#include "account.h"

static void usage(void)
{
    put(2, "usage: setup-kinix [--hostname NAME] [--user NAME] [--user-password PW]\n"
           "                   [--root-password PW] [--may] [--may-nopass]\n");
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

int main(int ac, char **av)
{
    const char *host = 0, *user = 0, *upass = 0, *rpass = 0;
    int may = 0, nopass = 0;
    for (int i = 1; i < ac; i++) {
        if (eq(av[i], "--hostname") && i + 1 < ac) host = av[++i];
        else if (eq(av[i], "--user") && i + 1 < ac) user = av[++i];
        else if (eq(av[i], "--user-password") && i + 1 < ac) upass = av[++i];
        else if (eq(av[i], "--root-password") && i + 1 < ac) rpass = av[++i];
        else if (eq(av[i], "--may")) may = 1;
        else if (eq(av[i], "--may-nopass")) { may = 1; nopass = 1; }
        else if (eq(av[i], "--help")) { usage(); return 0; }
        else { usage(); return 2; }
    }
    if (host && !hostok(host)) { put(2, "setup-kinix: invalid hostname\n"); return 2; }
    if (user && !nameok(user)) { put(2, "setup-kinix: invalid user name\n"); return 2; }
    if (may && !user) { put(2, "setup-kinix: --may requires --user\n"); return 2; }
    if (host) {
        char line[80];
        int n = 0;
        for (const char *s = host; *s; s++) line[n++] = *s;
        line[n++] = '\n';
        line[n] = 0;
        if (writefile("/etc/hostname", line, 0644) < 0) { put(2, "setup-kinix: hostname failed\n"); return 1; }
    }
    if (rpass) {
        char hash[160];
        if (mkhash(rpass, hash, sizeof(hash)) < 0 || acc_sethash("root", hash) < 0) {
            put(2, "setup-kinix: root password failed\n"); return 1;
        }
    }
    if (user) {
        struct account a;
        if (acc_find(user, ~0u, &a) == 0) { put(2, "setup-kinix: user exists\n"); return 1; }
        uint id = acc_nextid();
        char hash[160];
        if (upass) { if (mkhash(upass, hash, sizeof(hash)) < 0) { put(2, "setup-kinix: password failed\n"); return 1; } }
        else { hash[0] = '*'; hash[1] = 0; }
        if (acc_adduser(user, id, hash) < 0) { put(2, "setup-kinix: user failed\n"); return 1; }
        char home[96];
        int n = 0;
        const char *prefix = "/home/";
        for (const char *s = prefix; *s; s++) home[n++] = *s;
        for (const char *s = user; *s; s++) home[n++] = *s;
        home[n] = 0;
        if (S(MKDIR, home, 0755, 0) < 0) { put(2, "setup-kinix: home failed\n"); return 1; }
        S(CHOWN, home, id, id);
    }
    if (may) {
        char conf[96];
        int n = 0;
        const char *permit = nopass ? "permit nopass " : "permit ";
        for (const char *s = permit; *s; s++) conf[n++] = *s;
        for (const char *s = user; *s; s++) conf[n++] = *s;
        conf[n++] = '\n';
        conf[n] = 0;
        if (writefile("/etc/may.conf", conf, 0644) < 0) { put(2, "setup-kinix: may config failed\n"); return 1; }
    }
    S(CHMOD, "/etc/shadow", 0600, 0);
    S(CHMOD, "/bin/su", 04555, 0);
    S(CHMOD, "/bin/passwd", 04555, 0);
    if (may) S(CHMOD, "/bin/may", 04555, 0);
    if (S(INSTALL, 0, 0, 0) < 0) { put(2, "setup-kinix: failed\n"); return 1; }
    put(1, "Kinix installed to the first IDE disk.\nReboot to start the installed system.\n");
    S(UNLINK, "/bin/setup-kinix", 0, 0);
    return 0;
}
