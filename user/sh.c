#include "u.h"
#include "../font/unicode.h"
#define WORDS 96
#define STAGES 12
struct token {
	char *s;
	int op, fd, source;
};
static char pool[3072], vars[20][128], *environment[21];
static unsigned char pattern[sizeof(pool)];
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

static int setvar(const char *s)
{
	int n = 0;
	while (s[n] && s[n] != '=') {
		if (!namechar(s[n]))
			return 1;
		n++;
	}
	if (!n || s[n] != '=' || len(s) >= 128)
		return 1;
	int i;
	for (i = 0; i < nv; i++) {
		int j = 0;
		while (j < n && s[j] == vars[i][j])
			j++;
		if (j == n && vars[i][j] == '=')
			break;
	}
	if (i == 20)
		return 1;
	if (i == nv)
		nv++;
	environment[i] = vars[i];
	for (int j = 0; (vars[i][j] = s[j]); j++);
	return 0;
}

static int tokens(char **src, struct token *t, int *end)
{
	char *s = *src, *d = pool, *limit = pool + sizeof(pool) - 1;
	int n = 0;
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
		if (n >= WORDS)
			return -1;
        /* An unquoted adjacent IO number is syntax, not an argument.
         * Support standard descriptors only; reject larger IO numbers. */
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
            t[n++] = (struct token) { 0, op, fd, source };
            continue;
        }
		t[n++] = (struct token) { d, 0, 0, 0 };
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
				char key[128], value[16];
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
						if (j == 127)
							return -1;
						key[j++] = *s++;
					}
					if(brace&&(*s++!='}'||!j))return -1;
					key[j] = 0;
					v = j==1&&key[0]>='0'&&key[0]<='9'?(key[0]-'0'<scriptargc?scriptargv[key[0]-'0']:""):j?getenv(key):"$";
				}
				if (v)
					while (*v) {
						if (d >= limit)
							return -1;
						pattern[d-pool]=!quote&&(*v=='*'||*v=='?');*d++ = *v++;
					}
				continue;
			}
			if (d >= limit)
				return -1;
			pattern[d-pool]=expand&&(c=='*'||c=='?');*d++ = c;
		}
		if (quote || d >= limit)
			return -1;
		*d++ = 0;
	}
	if (*s == '#') {
		while (*s && *s != '\n')
			s++;
		if (*s) {
			*end = '\n';
			s++;
		}
	}
	*src = s;
	return n;
}

struct cmd {
	char *av[97];
	int first, nr;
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

static char paths[8192];static int pathused;
static int matches(const char *p,const char *end,const char *s){
 const char *star=0,*again=0;
 while(*s){if(p<end&&pattern[p-pool]&&*p=='*'){star=++p;again=s;continue;}
 if(p<end&&((pattern[p-pool]&&*p=='?')||*p==*s)){p++;s++;continue;}
 if(!star)return 0;
 p=star;s=++again;}
 while(p<end&&pattern[p-pool]&&*p=='*')p++;
 return p==end;
}
static int expandpath(char **av,int *argc,char *path,int used,const char *pat,int depth){
 if(depth>=20)return -1;
 if(!*pat){struct stat st;if(stat(path,&st)<0)return 0;
 if(*argc==96||pathused+used+1>(int)sizeof(paths))return -1;
 char *d=paths+pathused;av[(*argc)++]=d;pathused+=used+1;for(int i=0;i<=used;i++)d[i]=path[i];return 0;}
 const char *end=pat;int wild=0;while(*end&&*end!='/'){wild|=pattern[end-pool];end++;}
 if(!wild){int n=end-pat+(*end=='/');if(n+used>=192)return -1;for(int j=0;j<n;j++)path[used+j]=pat[j];path[used+n]=0;return expandpath(av,argc,path,used+n,pat+n,depth+1);}
 path[used]=0;int fd=open(used?path:".",RD);if(fd<0)return 0;
 struct dirent60 d;int r=0;while(readdir(fd,&d)>0){if((d.name[0]=='.'&&*pat!='.')||!matches(pat,end,d.name))continue;
 int n=len(d.name);if(used+n+2>192){r=-1;break;}for(int j=0;j<n;j++)path[used+j]=d.name[j];if(*end)path[used+n++]='/';path[used+n]=0;
 if(expandpath(av,argc,path,used+n,end+!!*end,depth+1)<0){r=-1;break;}}
 close(fd);return r;
}
static int globword(char **av,int *argc,char *s){
 int wild=0,first=*argc;for(char*p=s;*p;p++)wild|=pattern[p-pool];
 if(wild){char path[192]={0};if(expandpath(av,argc,path,0,s,0)<0)return -1;}
 if(*argc==first){if(first==96)return -1;av[(*argc)++]=s;}
 for(int i=first+1;i<*argc;i++){char*p=av[i];int j=i;while(j>first&&cmp(av[j-1],p)>0){av[j]=av[j-1];j--;}av[j]=p;}return 0;
}
static int pipeline(struct token *t, int n)
{
	struct cmd cmds[STAGES] = { 0 };
	struct redirect redirects[WORDS];
	int k = 0, a = 0, nr = 0;pathused=0;
	for (int i = 0; i < n; i++) {
		struct cmd *c = cmds + k;
		if (!t[i].op) {
			if(globword(c->av,&a,t[i].s)<0){put(2,"sh: expansion too large\n");return 2;}
		} else if (t[i].op == '|') {
			if (!a || ++k == STAGES)
				return 2;
			a = 0;
		} else {
            struct token op = t[i];
            char *path = 0;
            if (op.op != 'D') {
                if (++i == n || t[i].op) return 2;
                path = t[i].s;
            }
            if (!c->nr) c->first = nr;
            redirects[nr++] = (struct redirect){path, op.op, op.fd, op.source};
            c->nr++;
		}
	}
	if (!a)
		return 2;
	if (!k && (eq(cmds->av[0], "cd") || eq(cmds->av[0], "exit") || eq(cmds->av[0], "export"))) {
		int save[3] = { dup(0, -1), dup(1, -1), dup(2, -1) };
		int r = 1;
		if (save[0] >= 0 && save[1] >= 0 && save[2] >= 0 && redir(cmds, redirects) == 0)
			r = builtin(cmds->av);
		for (int i = 0; i < 3; i++)
			if (save[i] >= 0) {
				dup(save[i], i);
				close(save[i]);
			}
		return r;
	}
	int prev = -1, pids[STAGES], launched = 0, rc = 1;
	S(JOBCTL, JOB_BEGIN, 0, 0);
	for (int i = 0; i <= k; i++) {
		int pp[2] = { -1, -1 };
		if (i < k && S(PIPE, pp, 0, 0) < 0)
			break;
		int p = fork();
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
			int r = builtin(cmds[i].av);
			if (r >= 0)
				exit(r);
			run(cmds[i].av, env);
			put(2, cmds[i].av[0]);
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
}

/* Return nonzero when a noninteractive errexit shell must stop. */
static int line(char *s)
{
	int sep = 0;
	interrupted = 0;
	while (*s) {
		struct token t[WORDS];
		int next = 0, n = tokens(&s, t, &next);
		if (n < 0) {
			status = 2;
			return errexit;
		}
		if (n && !(sep == '&' && status) && !(sep == '|' && !status)) {
			status = pipeline(t, n);
			if (interrupted)
				return errexit;
			/* A status used by && or || is being tested, not fatal. */
			if (errexit && status && next != '&' && next != '|')
				return 1;
		}
		if (n || next != '\n')
			sep = next;
	}
	return 0;
}

/* The supported option subset: -e, -c (also -ec/-ce), -i and --. */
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
#define HIST 8
static char hist[HIST][1024];
static int histn;
static void hcopy(char *d, const char *s)
{
	while ((*d++ = *s++));
}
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
/* Strict validation: a sequence is valid only when the incremental
 * decoder consumes exactly n bytes as one complete code point. */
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
	if (histn == HIST) {
		for (int i = 1; i < HIST; i++)
			hcopy(hist[i - 1], hist[i]);
		histn--;
	}
	hcopy(hist[histn++], s);
}
static int edit(int f, char *buf)
{
	int n = 0, pos = 0, hindex = histn, overflow = 0, pending = 0;
	for (;;) {
		char c;
		if (pending > 0) {
			c = (char)(pending - 1);
			pending = 0;
		} else if (read(f, &c, 1) != 1) {
			buf[n] = 0;
			return 0;
		}
		uchar k = (uchar) c;
		if (k == '\n') {
			put(1, "\n");
			if(overflow){put(2,"line too long\n");status=2;return -2;}
			buf[n] = 0;
			remember(buf);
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
				int oldcells = buf_cells(buf, 0, pos), oldend = buf_cells(buf, 0, n);
				int len = next_cp_len(buf, pos, n);
				for (int i = pos; i < n - len; i++)
					buf[i] = buf[i + len];
				n -= len;
				redraw(buf, n, pos, oldcells, oldend);
			}
			continue;
		}
		if (k == 8 || k == 127) {
			if (pos) {
				int oldcells = buf_cells(buf, 0, pos), oldend = buf_cells(buf, 0, n);
				int len = prev_cp_len(buf, pos);
				for (int i = pos - len; i < n - len; i++)
					buf[i] = buf[i + len];
				n -= len;
				pos -= len;
				redraw(buf, n, pos, oldcells, oldend);
			}
			continue;
		}
		if (k == KEY_LEFT) {
			if (pos) {
				int len = prev_cp_len(buf, pos);
				int oldcells = buf_cells(buf, 0, pos), oldend = buf_cells(buf, 0, n);
				pos -= len;
				redraw(buf, n, pos, oldcells, oldend);
			}
			continue;
		}
		if (k == KEY_RIGHT) {
			if (pos < n) {
				int len = next_cp_len(buf, pos, n);
				int oldcells = buf_cells(buf, 0, pos), oldend = buf_cells(buf, 0, n);
				pos += len;
				redraw(buf, n, pos, oldcells, oldend);
			}
			continue;
		}
		if (k == KEY_HOME || k == 1) {
			int oldcells = buf_cells(buf, 0, pos), oldend = buf_cells(buf, 0, n);
			pos = 0;
			redraw(buf, n, pos, oldcells, oldend);
			continue;
		}
		if (k == KEY_END || k == 5) {
			int oldcells = buf_cells(buf, 0, pos), oldend = buf_cells(buf, 0, n);
			pos = n;
			redraw(buf, n, pos, oldcells, oldend);
			continue;
		}
		if (k == KEY_DEL) {
			if (pos < n) {
				int oldcells = buf_cells(buf, 0, pos), oldend = buf_cells(buf, 0, n);
				int len = next_cp_len(buf, pos, n);
				for (int i = pos; i < n - len; i++)
					buf[i] = buf[i + len];
				n -= len;
				redraw(buf, n, pos, oldcells, oldend);
			}
			continue;
		}
		if (k == KEY_UP) {
			if (hindex > 0) {
				int oldcells = buf_cells(buf, 0, pos), oldend = buf_cells(buf, 0, n);
				hindex--;
				hcopy(buf, hist[hindex]);
				n = len(buf);
				pos = n;
				redraw(buf, n, pos, oldcells, oldend);
			}
			continue;
		}
		if (k == KEY_DOWN) {
			int oldcells = buf_cells(buf, 0, pos), oldend = buf_cells(buf, 0, n);
			if (hindex < histn - 1) {
				hindex++;
				hcopy(buf, hist[hindex]);
			} else {
				hindex = histn;
				buf[0] = 0;
			}
			n = len(buf);
			pos = n;
			redraw(buf, n, pos, oldcells, oldend);
			continue;
		}
		if (k == 11) {
			int oldcells = buf_cells(buf, 0, pos), oldend = buf_cells(buf, 0, n);
			n = pos;
			redraw(buf, n, pos, oldcells, oldend);
			continue;
		}
		if (k == 21) {
			int oldcells = buf_cells(buf, 0, pos), oldend = buf_cells(buf, 0, n);
			n = pos = 0;
			redraw(buf, n, pos, oldcells, oldend);
			continue;
		}
		if (k == 12) {
			put(1, "\f");
			put(1, "# ");
			send(1, buf, n);
			back(buf_cells(buf, 0, pos));
			continue;
		}
		if (k == 23) {
			int oldcells = buf_cells(buf, 0, pos), oldend = buf_cells(buf, 0, n);
			int start = pos;
			while (start && buf[start - 1] == ' ')
				start--;
			while (start && buf[start - 1] != ' ')
				start--;
			for (int i = start; i < n - (pos - start); i++)
				buf[i] = buf[i + (pos - start)];
			n -= pos - start;
			pos = start;
			redraw(buf, n, pos, oldcells, oldend);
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
			if (n + slen > 1023) {
				overflow = 1;
				continue;
			}
			if (pos == n) {
				for (int i = 0; i < slen; i++)
					buf[n++] = seq[i];
				pos += slen;
				send(1, seq, slen);
			} else {
				int oldcells = buf_cells(buf, 0, pos), oldend = buf_cells(buf, 0, n);
				for (int i = n; i > pos; i--)
					buf[i + slen - 1] = buf[i - 1];
				for (int i = 0; i < slen; i++)
					buf[pos + i] = seq[i];
				n += slen;
				pos += slen;
				redraw(buf, n, pos, oldcells, oldend);
			}
			continue;
		}
		if (k >= 0x80)
			continue;
		if (k >= 32 && k < 127) {
			if (n >= 1023){overflow=1;continue;}
			if (pos == n) {
				buf[n++] = k;
				pos++;
				send(1, &c, 1);
			} else {
				int oldcells = buf_cells(buf, 0, pos), oldend = buf_cells(buf, 0, n);
				for (int i = n; i > pos; i--)
					buf[i] = buf[i - 1];
				buf[pos] = k;
				n++;
				pos++;
				redraw(buf, n, pos, oldcells, oldend);
			}
		}
	}
}
int main(int ac, char **av)
{
	for (char **p = env; *p; p++)
		setvar(*p);
	env = environment;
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
	char buf[1024];
	if(interactive&&!force)S(JOBCTL,JOB_REGISTER,1,0);
	for (;;) {
		if (interactive) {
			put(1, "# ");
			int r = edit(f, buf);
			if (r == 0)
				return status;
			if (r > 0)
				line(buf);
			continue;
		}
		int n = 0, overflow = 0;
		char c = 0;
		int r;
		while ((r = read(f, &c, 1)) == 1) {
			if (c == '\n')
				break;
			if (n == 1023)
				overflow = 1;
			else
				buf[n++] = c;
		}
		buf[n] = 0;
		if (overflow) {
			put(2, "line too long\n");
			status = 2;
			if (errexit) return status;
		} else if (line(buf))
			return status;
		if (r != 1)
			return status;
	}
}
