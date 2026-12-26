/* See LICENSE file for copyright and license details. */
#include <sys/stat.h>

#include <dirent.h>
#include <regex.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "queue.h"
#include "util.h"

enum { Match = 0, NoMatch = 1, Error = 2 };

static int Eflag;
static int Fflag;
static int Hflag;
static int cflag;
static int hflag;
static int iflag;
static int lflag;
static int nflag;
static int oflag;
static int qflag;
static int rflag;
static int sflag;
static int vflag;
static int wflag;
static int xflag;
static int many;
static int printed;
static long after;
static long before;
static long limit = -1;

struct pattern {
	regex_t preg;
	SLIST_ENTRY(pattern) entry;
	char pattern[];
};

static SLIST_HEAD(phead, pattern) phead;

static void
addpattern(const char *pattern, size_t len)
{
	struct pattern *pnode;

	pnode = enmalloc(Error, sizeof(*pnode) + len + 1);
	memcpy(pnode->pattern, pattern, len);
	pnode->pattern[len] = '\0';
	SLIST_INSERT_HEAD(&phead, pnode, entry);
}

static void
addpatterns(const char *list)
{
	const char *end;

	for (; (end = strchr(list, '\n')); list = end + 1)
		addpattern(list, end - list);
	addpattern(list, strlen(list));
}

static void
addpatternfile(FILE *fp)
{
	char *buf = NULL;
	size_t size = 0;
	ssize_t len;

	while ((len = getline(&buf, &size, fp)) > 0)
		addpattern(buf, len - (buf[len - 1] == '\n'));
	if (ferror(fp))
		enprintf(Error, "read error:");
	free(buf);
}

static void
compile(struct pattern *pnode)
{
	const char *s = pnode->pattern;
	char *buf, *p;
	int flags = (Eflag ? REG_EXTENDED : 0) | (iflag ? REG_ICASE : 0);

	p = buf = enmalloc(Error, 2 * strlen(s) + 9);
	if (xflag || wflag)
		p += sprintf(p, "%s%s", xflag ? "^" : "\\<", Eflag ? "(" : "\\(");
	for (; *s; *p++ = *s++)
		if (Fflag && strchr("\\.[*^$", *s))
			*p++ = '\\';
	*p = '\0';
	if (xflag || wflag)
		sprintf(p, "%s%s", Eflag ? ")" : "\\)", xflag ? "$" : "\\>");
	enregcomp(Error, &pnode->preg, buf, flags);
	free(buf);
}

static int
find(const char *s, int eflags, regmatch_t *m)
{
	struct pattern *pnode;
	regmatch_t one;
	const char *p;
	int found = 0;

	SLIST_FOREACH(pnode, &phead, entry) {
		if (Fflag && !xflag && !wflag) {
			if (!(p = (iflag ? strcasestr : strstr)(s, pnode->pattern)))
				continue;
			one.rm_so = p - s;
			one.rm_eo = one.rm_so + strlen(pnode->pattern);
		} else if (regexec(&pnode->preg, s, 1, &one, eflags)) {
			continue;
		}
		if (!found || one.rm_so < m->rm_so ||
		    (one.rm_so == m->rm_so && one.rm_eo > m->rm_eo))
			*m = one;
		found = 1;
		if (!oflag)
			break;
	}
	return found;
}

static void
prefix(const char *str, long n, char sep)
{
	if (!hflag && (many || Hflag))
		printf("%s%c", str, sep);
	if (nflag)
		printf("%ld%c", n, sep);
}

static void
matches(const char *str, const char *s, long n)
{
	regmatch_t m;
	int eflags = 0;

	for (; *s && find(s, eflags, &m); eflags = REG_NOTBOL) {
		if (m.rm_eo > m.rm_so) {
			prefix(str, n, ':');
			printf("%.*s\n", (int)(m.rm_eo - m.rm_so), s + m.rm_so);
			s += m.rm_eo;
		} else {
			s += m.rm_so + (s[m.rm_so] != '\0');
		}
	}
}

static int
grep(FILE *fp, const char *str)
{
	char **old = NULL, *buf = NULL;
	size_t size = 0;
	ssize_t len;
	long c = 0, n, i, shown = 0, left = 0;
	regmatch_t m;
	int result = NoMatch, context = after || before;

	if (before)
		old = encalloc(Error, before, sizeof(*old));
	for (n = 1; limit && (len = getline(&buf, &size, fp)) > 0; n++) {
		if (buf[len - 1] == '\n')
			buf[len - 1] = '\0';
		if (find(buf, 0, &m) != vflag) {
			result = Match;
			c++;
			if (qflag)
				exit(Match);
			if (lflag)
				break;
			if (!cflag) {
				i = MAX(n - before, shown + 1);
				if (context && printed && (i > shown + 1 || !shown))
					puts("--");
				for (; i < n; i++) {
					prefix(str, i, '-');
					puts(old[i % before]);
				}
				if (oflag) {
					if (!vflag)
						matches(str, buf, n);
				} else {
					prefix(str, n, ':');
					puts(buf);
				}
				printed = 1;
				shown = n;
				left = after;
			}
			if (c == limit)
				break;
		} else if (left > 0) {
			prefix(str, n, '-');
			puts(buf);
			shown = n;
			left--;
		}
		if (before) {
			free(old[n % before]);
			old[n % before] = enstrdup(Error, buf);
		}
	}
	for (n++; left > 0 && getline(&buf, &size, fp) > 0; n++, left--) {
		prefix(str, n, '-');
		buf[strcspn(buf, "\n")] = '\0';
		puts(buf);
	}
	if (cflag && !lflag) {
		if (!hflag && (many || Hflag))
			printf("%s:", str);
		printf("%ld\n", c);
	}
	if (lflag && (result == Match) == (lflag == 'l'))
		puts(str);
	if (lflag == 'L')
		result = result == Match ? NoMatch : Match;
	if (ferror(fp)) {
		weprintf("%s: read error:", str);
		result = Error;
	}
	for (i = 0; i < before; i++)
		free(old[i]);
	free(old);
	free(buf);
	return result;
}

static int
grepfile(const char *path, int depth)
{
	struct dirent *de;
	struct stat st;
	char *name;
	FILE *fp;
	DIR *dir;
	int m, match = NoMatch;

	if (rflag && !(depth ? lstat : stat)(path, &st)) {
		if (S_ISDIR(st.st_mode)) {
			if (!(dir = opendir(path))) {
				if (!sflag)
					weprintf("opendir %s:", path);
				return Error;
			}
			while ((de = readdir(dir))) {
				if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
					continue;
				name = enmalloc(Error, strlen(path) + strlen(de->d_name) + 2);
				sprintf(name, "%s%s%s", path,
				        path[strlen(path) - 1] == '/' ? "" : "/", de->d_name);
				m = grepfile(name, depth + 1);
				if (m == Error || (match != Error && m == Match))
					match = m;
				free(name);
			}
			closedir(dir);
			return match;
		}
		if (depth && !S_ISREG(st.st_mode))
			return NoMatch;
	}
	if (!(fp = fopen(path, "r"))) {
		if (!sflag)
			weprintf("fopen %s:", path);
		return Error;
	}
	match = grep(fp, path);
	if (fshut(fp, path))
		match = Error;
	return match;
}

static void
usage(void)
{
	enprintf(Error, "usage: %s [-EFHLchilnoqrsvwx] [-A num] [-B num] [-C num] "
	         "[-m num] [-e pattern] [-f file] [pattern] [file ...]\n", argv0);
}

int
main(int argc, char *argv[])
{
	struct pattern *pnode;
	int m, given = 0, match = NoMatch;
	FILE *fp;
	char *arg;

	SLIST_INIT(&phead);

	ARGBEGIN {
	case 'A':
		after = enstrtonum(Error, EARGF(usage()), 0, INT_MAX);
		break;
	case 'B':
		before = enstrtonum(Error, EARGF(usage()), 0, INT_MAX);
		break;
	case 'C':
		after = before = enstrtonum(Error, EARGF(usage()), 0, INT_MAX);
		break;
	ARGNUM:
		after = before = ARGNUMF();
		break;
	case 'E':
		Eflag = 1;
		Fflag = 0;
		break;
	case 'F':
		Fflag = 1;
		Eflag = 0;
		break;
	case 'G':
		Eflag = Fflag = 0;
		break;
	case 'H':
		Hflag = 1;
		hflag = 0;
		break;
	case 'a':
		break;
	case 'e':
		addpatterns(EARGF(usage()));
		given = 1;
		break;
	case 'f':
		arg = EARGF(usage());
		if (!(fp = fopen(arg, "r")))
			enprintf(Error, "fopen %s:", arg);
		addpatternfile(fp);
		efshut(fp, arg);
		given = 1;
		break;
	case 'h':
		hflag = 1;
		Hflag = 0;
		break;
	case 'c':
		cflag = 1;
		break;
	case 'L':
	case 'l':
		lflag = ARGC();
		break;
	case 'm':
		limit = enstrtonum(Error, EARGF(usage()), 0, LONG_MAX);
		break;
	case 'n':
		nflag = 1;
		break;
	case 'o':
		oflag = 1;
		break;
	case 'q':
		qflag = 1;
		break;
	case 'i':
	case 'y':
		iflag = 1;
		break;
	case 'R':
	case 'r':
		rflag = 1;
		break;
	case 's':
		sflag = 1;
		break;
	case 'v':
		vflag = 1;
		break;
	case 'w':
		wflag = 1;
		break;
	case 'x':
		xflag = 1;
		break;
	default:
		usage();
	} ARGEND

	if (!given) {
		if (!argc)
			usage();
		addpatterns(*argv++);
		argc--;
	}
	if (oflag)
		after = before = 0;
	if (!Fflag || xflag || wflag)
		SLIST_FOREACH(pnode, &phead, entry)
			compile(pnode);
	many = argc > 1 || rflag;
	if (!argc && rflag)
		match = grepfile(".", 0);
	else if (!argc)
		match = grep(stdin, "<stdin>");
	for (; *argv; argv++) {
		m = strcmp(*argv, "-") ? grepfile(*argv, 0) : grep(stdin, "<stdin>");
		if (m == Error || (match != Error && m == Match))
			match = m;
	}

	if (fshut(stdin, "<stdin>") | fshut(stdout, "<stdout>"))
		match = Error;

	return match;
}
