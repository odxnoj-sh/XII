#include "u.h"
#include "../font/unicode.h"
enum { MANY = 1, ONE, PATHLEN = 192 };
struct token {
	char *s;
	int op, fd, source, at;
};
static struct token *words;
static char *pool, **environment;
static int wordcap, poolcap, envcap;
static int nv, status, interrupted, errexit;
static int scriptfd=-1,scriptargc;static char**scriptargv;
static int operator(char c)
{
	return c == '|' || c == '&' || c == ';' || c == '<' || c == '>' || c == '\n';
}

static int namechar(char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')
	    || c == '_';
}

static int wild(int c)
{
	return c == '*' ? MANY : c == '?' ? ONE : c;
}

static int setvar(const char *s)
{
	int n = 0;
	while (s[n] && s[n] != '=') {
		if (!namechar(s[n]))
			return 1;
		n++;
	}
	if (!n || s[n] != '=')
		return 1;
	int i;
	for (i = 0; i < nv; i++) {
		int j = 0;
		while (j < n && s[j] == environment[i][j])
			j++;
		if (j == n && environment[i][j] == '=')
			break;
	}
	char *copy = duplicate(s);
	if (!copy || reserve(&environment, &envcap, nv + 2, sizeof(*environment)) < 0) {
		free(copy);
		return 1;
	}
	env = environment;
	if (i < nv)
		free(environment[i]);
	else
		environment[++nv] = 0;
	environment[i] = copy;
	return 0;
}

static int tokens(char **src, int *end)
{
	char *s = *src;
	int n = 0, d = 0;
	*end = 0;
	while (*s) {
		while (*s == ' ' || *s == '\t')
			s++;
		if (!*s || *s == '#')
			break;
		if (*s == ';' || *s == '\n' || (s[0] == '|' && s[1] == '|') || (s[0] == '&' && s[1] == '&')) {
			*end = *s;
			s += (*s == ';' || *s == '\n') ? 1 : 2;
			break;
		}
		if (reserve(&words, &wordcap, n + 1, sizeof(*words)) < 0)
			return -1;
        int fd = -1;
        char *q = s;
        while (*q >= '0' && *q <= '9') q++;
        if (q != s && (*q == '<' || *q == '>')) {
            if (q != s + 1 || *s > '2') return -1;
            fd = *s - '0';
            s = q;
        }
        if (operator(*s)) {
            int op = *s++, source = -1;
            if (op == '&') return -1;
            if (op == '<' || op == '>') {
                if (fd < 0) fd = op == '<' ? 0 : 1;
                if (op == '>' && *s == '>') { op = 'A'; s++; }
                else if (*s == '&') {
                    s++;
                    if (*s < '0' || *s > '2') return -1;
                    source = *s++ - '0';
                    if (*s && *s != ' ' && *s != '\t' && !operator(*s)) return -1;
                    op = 'D';
                }
            }
            words[n++] = (struct token) { 0, op, fd, source, 0 };
            continue;
        }
		words[n++] = (struct token) { 0, 0, 0, 0, d };
		int quote = 0;
		while (*s && (quote || (*s != ' ' && *s != '\t' && !operator(*s)))) {
			char c = *s++;int expand=!quote;
			if (!quote && (c == '\'' || c == '"')) {
				quote = c;
				continue;
			}
			if (quote && c == quote) {
				quote = 0;
				continue;
			}
			if (c == '\\' && quote != '\'') {
 expand=0;
				if (!*s)
					return -1;
				if(quote!='"'||*s=='"'||*s=='\\'||*s=='$')c = *s++;
			} else if (c == '$' && quote != '\'') {
				char key[256], value[16];
				char *v;
				int j = 0;
				if (*s == '?' || *s=='#' || *s=='$') {
 char special=*s;
					s++;
					int a = special=='?'?status:special=='#'?scriptargc-1:S(GETPID,0,0,0), k = 15;
					value[k] = 0;
					do {
						value[--k] = '0' + a % 10;
						a /= 10;
					} while (a);
					v = value + k;
				} else {
					int brace=*s=='{';if(brace)s++;
					while (namechar(*s)) {
						if (j == 255)
							return -1;
						key[j++] = *s++;
					}
					if(brace&&(*s++!='}'||!j))return -1;
					key[j] = 0;
					v = j==1&&key[0]>='0'&&key[0]<='9'?(key[0]-'0'<scriptargc?scriptargv[key[0]-'0']:""):j?getenv(key):"$";
				}
				if (v && reserve(&pool, &poolcap, d + len(v) + 2, 1) < 0)
					return -1;
				for (; v && *v; v++)
					pool[d++] = quote ? *v : wild(*v);
				continue;
			}
			if (reserve(&pool, &poolcap, d + 2, 1) < 0)
				return -1;
			pool[d++] = expand ? wild(c) : c;
		}
		if (quote || reserve(&pool, &poolcap, d + 1, 1) < 0)
			return -1;
		pool[d++] = 0;
	}
	if (*s == '#') {
		while (*s && *s != '\n')
			s++;
		if (*s) {
			*end = '\n';
			s++;
		}
	}
	for (int i = 0; i < n; i++)
		if (!words[i].op)
			words[i].s = pool + words[i].at;
	*src = s;
	return n;
}

struct cmd {
	int av, first, nr;
};
static int builtin(char **v)
{
	if (eq(v[0], "cd"))
		return S(CHDIR, v[1] ? v[1] : getenv("HOME"), 0, 0) < 0;
	if (eq(v[0], "export")) {
		int r = 0;
		for (int i = 1; v[i]; i++)
			r |= setvar(v[i]);
		return r;
	}
	if (eq(v[0], "exit"))
		exit(v[1] ? integer(v[1]) : status);
	return -1;
}

struct redirect { char *path; int op, fd, source; };
static int redir(struct cmd *c, struct redirect *r)
{
    for (int i = c->first; i < c->first + c->nr; i++) {
        int j = r[i].fd;
        if (r[i].op == 'D') {
            if (dup(r[i].source, j) < 0) return -1;
            continue;
        }
        int f = open(r[i].path, r[i].op == '<' ? RD :
                     WR | CREATE | (r[i].op == 'A' ? APPEND : TRUNC));
        if (f < 0) return -1;
        if (f != j) {
            int rc = dup(f, j);
            close(f);
            if (rc < 0) return -1;
        }
    }
    return 0;
}

static struct cmd *cmds;
static struct redirect *redirects;
static char **args, **found;
static int *pids, cmdcap, redircap, argcap, foundcap, pidcap, argcount, foundcount;
static int addarg(char *s)
{
	if (reserve(&args, &argcap, argcount + 1, sizeof(*args)) < 0)
		return -1;
	args[argcount++] = s;
	return 0;
}
static char *plain(char *s)
{
	for (char *p = s; *p; p++)
		if (*p == MANY || *p == ONE)
			*p = *p == MANY ? '*' : '?';
	return s;
}
static int matches(const char *p, const char *end, const char *s)
{
	const char *star = 0, *again = 0;
	while (*s) {
		if (p < end && *p == MANY) { star = ++p; again = s; continue; }
		if (p < end && (*p == ONE || *p == *s)) { p++; s++; continue; }
		if (!star)
			return 0;
		p = star;
		s = ++again;
	}
	while (p < end && *p == MANY)
		p++;
	return p == end;
}
static int expandpath(char *path, int used, const char *pat)
{
	if (!*pat) {
		struct stat st;
		char *copy;
		if (stat(path, &st) < 0)
			return 0;
		if (reserve(&found, &foundcap, foundcount + 1, sizeof(*found)) < 0 || !(copy = duplicate(path)))
			return -1;
		found[foundcount++] = copy;
		return addarg(copy);
	}
	const char *end = pat;
	int any = 0;
	for (; *end && *end != '/'; end++)
		any |= *end == MANY || *end == ONE;
	if (!any) {
		int n = end - pat + (*end == '/');
		if (used + n >= PATHLEN)
			return 0;
		copybytes(path + used, pat, n);
		path[used + n] = 0;
		return expandpath(path, used + n, pat + n);
	}
	path[used] = 0;
	int fd = open(used ? path : ".", RD), r = 0;
	struct dirent60 d;
	if (fd < 0)
		return 0;
	while (!r && readdir(fd, &d) > 0) {
		int n = len(d.name);
		if ((d.name[0] == '.' && *pat != '.') || !matches(pat, end, d.name) || used + n + 1 >= PATHLEN)
			continue;
		copybytes(path + used, d.name, n);
		if (*end)
			path[used + n++] = '/';
		path[used + n] = 0;
		r = expandpath(path, used + n, end + !!*end);
	}
	close(fd);
	return r;
}
static int globword(char *s)
{
	int first = argcount;
	for (char *p = s; *p; p++)
		if (*p == MANY || *p == ONE) {
			char path[PATHLEN] = "";
			if (expandpath(path, 0, s) < 0)
				return -1;
			break;
		}
	if (argcount == first)
		return addarg(plain(s));
	for (int i = first + 1; i < argcount; i++) {
		char *p = args[i];
		int j = i;
		for (; j > first && cmp(args[j - 1], p) > 0; j--)
			args[j] = args[j - 1];
		args[j] = p;
	}
	return 0;
}
static int nextcmd(int k)
{
	if (reserve(&cmds, &cmdcap, k + 1, sizeof(*cmds)) < 0 || reserve(&pids, &pidcap, k + 1, sizeof(*pids)) < 0)
		return -1;
	cmds[k] = (struct cmd) { argcount, 0, 0 };
	return 0;
}
static int pipeline(struct token *t, int n)
{
	int k = 0, nr = 0;
	while (foundcount)
		free(found[--foundcount]);
	argcount = 0;
	if (nextcmd(0) < 0)
		goto memory;
	for (int i = 0; i < n; i++) {
		struct cmd *c = cmds + k;
		if (!t[i].op) {
			if (globword(t[i].s) < 0)
				goto memory;
		} else if (t[i].op == '|') {
			if (argcount == c->av)
				return 2;
			if (addarg(0) < 0 || nextcmd(++k) < 0)
				goto memory;
		} else {
            struct token op = t[i];
            char *path = 0;
            if (op.op != 'D') {
                if (++i == n || t[i].op) return 2;
                path = plain(t[i].s);
            }
            if (!c->nr) c->first = nr;
            if (reserve(&redirects, &redircap, nr + 1, sizeof(*redirects)) < 0) goto memory;
            redirects[nr++] = (struct redirect){path, op.op, op.fd, op.source};
            c->nr++;
		}
	}
	if (argcount == cmds[k].av)
		return 2;
	if (addarg(0) < 0)
		goto memory;
	if (!k && (eq(args[0], "cd") || eq(args[0], "exit") || eq(args[0], "export"))) {
		int save[3] = { dup(0, -1), dup(1, -1), dup(2, -1) };
		int r = 1;
		if (save[0] >= 0 && save[1] >= 0 && save[2] >= 0 && redir(cmds, redirects) == 0)
			r = builtin(args);
		for (int i = 0; i < 3; i++)
			if (save[i] >= 0) {
				dup(save[i], i);
				close(save[i]);
			}
		return r;
	}
	int prev = -1, launched = 0, rc = 1;
	S(JOBCTL, JOB_BEGIN, 0, 0);
	for (int i = 0; i <= k; i++) {
		int pp[2] = { -1, -1 };
		if (i < k && S(PIPE, pp, 0, 0) < 0)
			break;
		int p = fork();
		char **av = args + cmds[i].av;
		if (!p) {
 if(scriptfd>2)close(scriptfd);
			if (prev >= 0 && prev != 0) {
				if (dup(prev, 0) < 0)
					exit(126);
				close(prev);
			}
			if (pp[1] >= 0) {
				if (pp[0] != 0 || prev < 0)
					close(pp[0]);
				if (pp[1] != 1) {
					if (dup(pp[1], 1) < 0)
						exit(126);
					close(pp[1]);
				}
			}
			if (redir(cmds + i, redirects) < 0) {
				put(2, "redirection failed\n");
				exit(1);
			}
			int r = builtin(av);
			if (r >= 0)
				exit(r);
			run(av, env);
			put(2, av[0]);
			put(2, ": cannot execute\n");
			exit(127);
		}
		if (prev >= 0)
			close(prev);
		prev = pp[0];
		if (pp[1] >= 0)
			close(pp[1]);
		if (p < 0)
			break;
		pids[launched++] = p;
	}
	if (launched < k + 1) {
		if (prev >= 0)
			close(prev);
		for (int i = 0; i < launched; i++)
			S(KILL, pids[i], 0, 0);
	}
	for (int i = 0; i < launched; i++)
		if (wait(pids[i], &rc) != pids[i])
			rc = 1;
	if (S(JOBCTL, JOB_END, 0, 0) > 0) {
		interrupted = 1;
		put(1, "^C\n");
		return 130;
	}
	return launched == k + 1 ? rc : 1;
memory:
	put(2, "sh: out of memory\n");
	return 2;
}

static int line(char *s)
{
	int sep = 0;
	interrupted = 0;
	while (*s) {
		int next = 0, n = tokens(&s, &next);
		if (n < 0) {
			status = 2;
			return errexit;
		}
		if (n && !(sep == '&' && status) && !(sep == '|' && !status)) {
			status = pipeline(words, n);
			if (interrupted)
				return errexit;

			if (errexit && status && next != '&' && next != '|')
				return 1;
		}
		if (n || next != '\n')
			sep = next;
	}
	return 0;
}


static int options(int ac, char **av, int *command, int *force)
{
	int i = 1;
	*command = *force = 0;
	for (; i < ac; i++) {
		char *p = av[i];
		if (eq(p, "--")) { i++; break; }
		if (p[0] != '-' || !p[1]) break;
		for (p++; *p; p++) {
			if (*p == 'e') errexit = 1;
			else if (*p == 'c') *command = 1;
			else if (*p == 'i') *force = 1;
			else return -1;
		}
		if (*command) { i++; break; }
	}
	if ((*command && (i == ac || *force)) || (*force && (i != ac || errexit)))
		return -1;
	return i;
}

#define PLEN 2
static char **hist, *input;
static int histn, histcap, inputcap;
static void back(int n)
{
	while (n-- > 0)
		put(1, "\b");
}
static int utf8_decode_at(const char *s, int n, int *len)
{
	mxutf8 st;
	unsigned cp = 0;
	mxutf8_init(&st);
	for (int i = 0; i < n && i < 4; i++) {
		int r = mxutf8_feed(&st, (uchar)s[i], &cp);
		if (r == MXU_DONE) {
			*len = i + 1;
			return mx_cpwidth(cp);
		}
		if (r == MXU_INVALID) {
			*len = i + 1;
			return 1;
		}
		if (r == MXU_REPROCESS) {
			*len = i > 0 ? i : 1;
			return 1;
		}
	}
	*len = n > 0 ? n : 1;
	return 1;
}


static int utf8_seq_valid(const char *s, int n)
{
	mxutf8 st;
	unsigned cp = 0;
	mxutf8_init(&st);
	for (int i = 0; i < n; i++) {
		int r = mxutf8_feed(&st, (uchar)s[i], &cp);
		if (r != MXU_PENDING)
			return r == MXU_DONE && i == n - 1;
	}
	return 0;
}
static int buf_cells(const char *b, int from, int to)
{
	int cells = 0, i = from;
	while (i < to) {
		int len;
		cells += utf8_decode_at(b + i, to - i, &len);
		i += len > 0 ? len : 1;
	}
	return cells;
}
static int prev_cp_len(const char *b, int pos)
{
	int start, len;
	if (pos <= 0)
		return 0;
	start = pos - 1;
	while (start > 0 && ((uchar)b[start] & 0xc0) == 0x80 && pos - start < 4)
		start--;
	utf8_decode_at(b + start, pos - start, &len);
	return len == pos - start ? len : 1;
}
static int next_cp_len(const char *b, int pos, int n)
{
	int len;
	if (pos >= n)
		return 0;
	utf8_decode_at(b + pos, n - pos, &len);
	return len > 0 ? len : 1;
}
static void redraw(const char *b, int n, int pos, int oldcells, int oldend)
{
	back(PLEN + oldcells);
	put(1, "# ");
	send(1, b, n);
	int cells = buf_cells(b, 0, n);
	int end = cells > oldend ? cells : oldend;
	for (int i = cells; i < end; i++)
		put(1, " ");
	back(end - buf_cells(b, 0, pos));
}
static void remember(const char *s)
{
	if (!*s)
		return;
	if (reserve(&hist, &histcap, histn + 1, sizeof(*hist)) == 0 && (hist[histn] = duplicate(s)))
		histn++;
}
static int recall(const char *s)
{
	int n = len(s);
	if (reserve(&input, &inputcap, n + 1, 1) < 0)
		return 0;
	copybytes(input, s, n + 1);
	return n;
}
static int insert(int n, int pos, const char *s, int size)
{
	if (reserve(&input, &inputcap, n + size + 1, 1) < 0)
		return 0;
	for (int i = n; i > pos; i--)
		input[i + size - 1] = input[i - 1];
	copybytes(input + pos, s, size);
	return size;
}
static int typed(int n, int *pos, const char *s, int size)
{
	int oldcells = buf_cells(input, 0, *pos), oldend = buf_cells(input, 0, n);
	size = insert(n, *pos, s, size);
	*pos += size;
	if (*pos == n + size)
		send(1, s, size);
	else
		redraw(input, n + size, *pos, oldcells, oldend);
	return n + size;
}
static int edit(int f)
{
	int n = 0, pos = 0, hindex = histn, pending = 0;
	recall("");
	for (;;) {
		char c;
		if (pending > 0) {
			c = (char)(pending - 1);
			pending = 0;
		} else if (read(f, &c, 1) != 1) {
			input[n] = 0;
			return 0;
		}
		uchar k = (uchar) c;
		if (k == '\n') {
			put(1, "\n");
			input[n] = 0;
			remember(input);
			return 1;
		}
		if (k == 3) {
			status=130;
			put(1, "^C\n");
			return -2;
		}
		if (k == 4) {
			if (!n)
				return 0;
			if (pos < n) {
				int oldcells = buf_cells(input, 0, pos), oldend = buf_cells(input, 0, n);
				int len = next_cp_len(input, pos, n);
				for (int i = pos; i < n - len; i++)
					input[i] = input[i + len];
				n -= len;
				redraw(input, n, pos, oldcells, oldend);
			}
			continue;
		}
		if (k == 8 || k == 127) {
			if (pos) {
				int oldcells = buf_cells(input, 0, pos), oldend = buf_cells(input, 0, n);
				int len = prev_cp_len(input, pos);
				for (int i = pos - len; i < n - len; i++)
					input[i] = input[i + len];
				n -= len;
				pos -= len;
				redraw(input, n, pos, oldcells, oldend);
			}
			continue;
		}
		if (k == KEY_LEFT) {
			if (pos) {
				int len = prev_cp_len(input, pos);
				int oldcells = buf_cells(input, 0, pos), oldend = buf_cells(input, 0, n);
				pos -= len;
				redraw(input, n, pos, oldcells, oldend);
			}
			continue;
		}
		if (k == KEY_RIGHT) {
			if (pos < n) {
				int len = next_cp_len(input, pos, n);
				int oldcells = buf_cells(input, 0, pos), oldend = buf_cells(input, 0, n);
				pos += len;
				redraw(input, n, pos, oldcells, oldend);
			}
			continue;
		}
		if (k == KEY_HOME || k == 1) {
			int oldcells = buf_cells(input, 0, pos), oldend = buf_cells(input, 0, n);
			pos = 0;
			redraw(input, n, pos, oldcells, oldend);
			continue;
		}
		if (k == KEY_END || k == 5) {
			int oldcells = buf_cells(input, 0, pos), oldend = buf_cells(input, 0, n);
			pos = n;
			redraw(input, n, pos, oldcells, oldend);
			continue;
		}
		if (k == KEY_DEL) {
			if (pos < n) {
				int oldcells = buf_cells(input, 0, pos), oldend = buf_cells(input, 0, n);
				int len = next_cp_len(input, pos, n);
				for (int i = pos; i < n - len; i++)
					input[i] = input[i + len];
				n -= len;
				redraw(input, n, pos, oldcells, oldend);
			}
			continue;
		}
		if (k == KEY_UP) {
			if (hindex > 0) {
				int oldcells = buf_cells(input, 0, pos), oldend = buf_cells(input, 0, n);
				pos = n = recall(hist[--hindex]);
				redraw(input, n, pos, oldcells, oldend);
			}
			continue;
		}
		if (k == KEY_DOWN) {
			int oldcells = buf_cells(input, 0, pos), oldend = buf_cells(input, 0, n);
			if (hindex < histn)
				hindex++;
			pos = n = recall(hindex < histn ? hist[hindex] : "");
			redraw(input, n, pos, oldcells, oldend);
			continue;
		}
		if (k == 11) {
			int oldcells = buf_cells(input, 0, pos), oldend = buf_cells(input, 0, n);
			n = pos;
			redraw(input, n, pos, oldcells, oldend);
			continue;
		}
		if (k == 21) {
			int oldcells = buf_cells(input, 0, pos), oldend = buf_cells(input, 0, n);
			n = pos = 0;
			redraw(input, n, pos, oldcells, oldend);
			continue;
		}
		if (k == 12) {
			put(1, "\f");
			put(1, "# ");
			send(1, input, n);
			back(buf_cells(input, 0, pos));
			continue;
		}
		if (k == 23) {
			int oldcells = buf_cells(input, 0, pos), oldend = buf_cells(input, 0, n);
			int start = pos;
			while (start && input[start - 1] == ' ')
				start--;
			while (start && input[start - 1] != ' ')
				start--;
			for (int i = start; i < n - (pos - start); i++)
				input[i] = input[i + (pos - start)];
			n -= pos - start;
			pos = start;
			redraw(input, n, pos, oldcells, oldend);
			continue;
		}
		if(k=='\t') k=c=' ';
		if (k >= 0xc0) {
			char seq[4];
			int slen = 1, need = k >= 0xf0 ? 3 : k >= 0xe0 ? 2 : 1, valid = 1;
			seq[0] = c;
			for (int i = 0; i < need; i++) {
				char nc;
				if (read(f, &nc, 1) != 1) {
					valid = 0;
					break;
				}
				if (((uchar)nc & 0xc0) != 0x80) {
					valid = 0;
					pending = (uchar)nc + 1;
					break;
				}
				seq[slen++] = nc;
			}
			if (valid && !utf8_seq_valid(seq, slen))
				valid = 0;
			if (!valid)
				continue;
			n = typed(n, &pos, seq, slen);
			continue;
		}
		if (k >= 32 && k < 127)
			n = typed(n, &pos, &c, 1);
	}
}
int main(int ac, char **av)
{
	for (char **p = env; *p; p++)
		setvar(*p);
	int command, force, i = options(ac, av, &command, &force);
	if (i < 0) {
		put(2, "sh: invalid options or missing command\n");
		return 2;
	}
	if (command) {
		scriptargc = i + 1 < ac ? ac - i - 1 : 1;
		scriptargv = i + 1 < ac ? av + i + 1 : av;
		line(av[i]);
		return status;
	}
	scriptargc = i < ac ? ac - i : 1;
	scriptargv = i < ac ? av + i : av;
	int f = i < ac ? open(av[i], RD) : 0;
	if (f < 0)
		return 1;
	scriptfd = f;
	int interactive = force || (i == ac && !errexit && S(ISATTY,0,0,0));
	struct mxtermios raw, cooked;
	int tty = interactive && !S(TTYGET, 0, &raw, 0);
	if (tty) {
		raw.lflag = 0;
		cooked = raw;
		cooked.lflag = 3;
	}
	if(interactive&&!force)S(JOBCTL,JOB_REGISTER,1,0);
	for (;;) {
		if (interactive) {
			if (tty)
				S(TTYSET, 0, &raw, 0);
			put(1, "# ");
			int r = edit(f);
			if (r == 0)
				return status;
			if (tty)
				S(TTYSET, 0, &cooked, 0);
			if (r > 0) {
				line(input);
				if (tty && status >= 128)
					put(1, "\033[?1049l\033[?25h\033[m");
			}
			continue;
		}
		int n = 0, r;
		char c;
		while ((r = read(f, &c, 1)) == 1 && c != '\n') {
			if (reserve(&input, &inputcap, n + 2, 1) < 0) {
				put(2, "sh: out of memory\n");
				return 2;
			}
			input[n++] = c;
		}
		if (n) {
			input[n] = 0;
			if (line(input))
				return status;
		}
		if (r != 1)
			return status;
	}
}
