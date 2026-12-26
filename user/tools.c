#include "u.h"
#include "password.h"
#include "account.h"
#include "../font/unicode.h"
#define CMD(n) static int __attribute__((unused)) u_##n(int ac __attribute__((unused)),char **av __attribute__((unused)))
static void nl(void)
{
	put(1, "\n");
}

CMD(sync)
{
	if (ac != 1)
		return 2;
	int f = open("/dev/storectl", WR);
	if (f < 0)
		return 1;
	int rc = send(f, "sync", 4) < 0;
	if (close(f) < 0)
		rc = 1;
	return rc;
}

CMD(true)
{
	return 0;
}

CMD(false)
{
	return 1;
}

CMD(echo)
{
	for (int i = 1; i < ac; i++) {
		if (i > 1 && put(1, " ") < 0)
			return 1;
		if (put(1, av[i]) < 0)
			return 1;
	}
	return put(1, "\n") < 0;
}

CMD(cat)
{
	if (ac == 1)
		return stream(0, 1);
	int r = 0;
	for (int i = 1; i < ac; i++)
		r |= eq(av[i], "-") ? stream(0, 1) : show(av[i]);
	return r;
}

CMD(pwd)
{
	char p[192];
	if (S(GETCWD, p, sizeof(p), 0) < 0)
		return 1;
	return put(1, p) < 0 || put(1, "\n") < 0;
}

CMD(env)
{
	for (char **p = env; *p; p++)
		if (put(1, *p) < 0 || put(1, "\n") < 0)
			return 1;
	return 0;
}

CMD(mkdir)
{
	if(ac==1){put(2,"usage: mkdir path ...\n");return 2;}
	int r=0;
	for(int i=1;i<ac;i++)if(S(MKDIR,av[i],0,0)<0){put(2,"mkdir: ");put(2,av[i]);put(2,": failed\n");r=1;}
	return r;
}

CMD(rmdir)
{
	if(ac==1){put(2,"usage: rmdir path ...\n");return 2;}
	int r=0;
	for(int i=1;i<ac;i++)if(S(RMDIR,av[i],0,0)<0){put(2,"rmdir: ");put(2,av[i]);put(2,": failed\n");r=1;}
	return r;
}

static int report(const char *cmd,const char *path)
{
    put(2,cmd);put(2,": ");put(2,path);put(2,": failed\n");return 1;
}
static int safeleaf(const char *p)
{
    int n=len(p);while(n && p[n-1]=='/')n--;
    int end=n;while(n && p[n-1]!='/')n--;
    return end>n && !(end-n==1&&p[n]=='.') &&
        !(end-n==2&&p[n]=='.'&&p[n+1]=='.');
}
static int lstat(const char *path,struct stat *st)
{
    struct mxstatx x;
    if(S(LSTATX,path,&x,0)<0)return -1;
    *st=x.st;
    return 0;
}
static int remove_tree(const char *arg,int recursive,int force)
{
    char path[192];struct stat st;
    if(!safeleaf(arg)||copystr(path,sizeof(path),arg)<0)return 1;
    int n=len(path);while(n&&path[n-1]=='/')path[--n]=0;
    if(lstat(path,&st)<0)return force?0:1;
    if(st.type!=DIR)return S(UNLINK,path,0,0)<0;
    if(!recursive || st.ino==1)return 1;
    const int base=n;
    for(;;){
        int f=open(path,RD);if(f<0)return 1;
        struct dirent60 d;int rc=readdir(f,&d);close(f);
        if(rc<0)return 1;
        if(rc>0){
            int k=len(d.name);if(k<1||n+k+2>(int)sizeof(path))return 1;
            path[n++]='/';for(int j=0;j<=k;j++)path[n+j]=d.name[j];n+=k;
            if(lstat(path,&st)<0)return 1;
            if(st.type==DIR)continue;
            if(S(UNLINK,path,0,0)<0)return 1;
        }else{
            if(S(RMDIR,path,0,0)<0)return 1;
            if(n==base)return 0;
        }
        while(n>base&&path[n-1]!='/')n--;
        if(n<=base)return 1;
        path[--n]=0;
    }
}
CMD(rm)
{
    int recursive=0,force=0,i=1,r=0;
    for(;i<ac&&av[i][0]=='-'&&av[i][1];i++){
        if(eq(av[i],"--")){i++;break;}
        for(char *p=av[i]+1;*p;p++){
            if(*p=='r'||*p=='R')recursive=1;else if(*p=='f')force=1;
            else return 2;
        }
    }
    if(i==ac)return force?0:2;
    for(;i<ac;i++)if(remove_tree(av[i],recursive,force))r=report("rm",av[i]);
    return r;
}
CMD(ln)
{
    if(ac==4&&eq(av[1],"-s"))return S(SYMLINK,av[3],av[2],0)<0;
    if(ac!=3){put(2,"usage: ln [-s] source destination\n");return 2;}
    return S(LINK,av[1],av[2],0)<0;
}
static int destination(char *out,const char *src,const char *dst)
{
    struct stat s;
    if(stat(dst,&s)==0&&s.type==DIR){
        int end=len(src);while(end&&src[end-1]=='/')end--;
        int start=end;while(start&&src[start-1]!='/')start--;
        char leaf[61];if(end==start||end-start>=61)return -1;
        for(int i=start;i<end;i++)leaf[i-start]=src[i];
        leaf[end-start]=0;
        return join(out,192,dst,leaf);
    }
    return copystr(out,192,dst);
}
CMD(mv)
{
    char dst[192];
    if(ac!=3)return 2;
    if(destination(dst,av[1],av[2])<0||S(RENAME,av[1],dst,0)<0)return report("mv",av[1]);
    return 0;
}
CMD(cp)
{
    char dst[192],tmp[192];struct stat a,b;
    if(ac!=3)return 2;
    if(stat(av[1],&a)<0||(a.type!=REG&&a.type!=INFO)||destination(dst,av[1],av[2])<0)
        return report("cp",av[1]);
    int exists=stat(dst,&b)==0;
    if(exists&&(b.type!=REG||a.ino==b.ino||!(b.mode&0200)))return report("cp",dst);

    int n=len(dst);while(n&&dst[n-1]!='/')n--;
    if(n+20>=(int)sizeof(tmp))return report("cp",dst);
    for(int i=0;i<n;i++)tmp[i]=dst[i];
    const char *prefix=".cp-";while(*prefix)tmp[n++]=*prefix++;
    uint pid=(uint)S(GETPID,0,0,0);
    for(int i=7;i>=0;i--)tmp[n++]= "0123456789abcdef"[(pid>>(i*4))&15];
    tmp[n]=0;
    int f=open(av[1],RD);if(f<0)return report("cp",av[1]);
    int g=open(tmp,WR|CREATE|EXCL);if(g<0){close(f);return report("cp",tmp);}
    int rc=stream(f,g);close(f);close(g);
    if(!rc && S(CHMOD,tmp,(exists?b.mode:a.mode)&0777,0)==0 && S(RENAME,tmp,dst,0)==0)return 0;
    S(UNLINK,tmp,0,0);return report("cp",dst);
}

CMD(touch)
{
	int r = ac == 1;
	for (int i = 1; i < ac; i++) {
        int rc=S(UTIMENS,av[i],0,0);
        if(rc==-2){
            int f=open(av[i],CREATE|WR);
            if(f<0)rc=f;
            else{rc=S(FUTIMENS,f,0,0);close(f);}
        }
        if(rc<0)r=1;
	}
	return r;
}

CMD(chmod)
{
	if (ac != 3 || !*av[1])
		return 1;
	uint m = 0;
	for (char *s = av[1]; *s; s++) {
		if (*s < '0' || *s > '7' || m > 0777)
			return 1;
		m = m * 8 + *s - '0';
	}
	return S(CHMOD, av[2], m, 0) < 0;
}

static void mode(struct stat *s)
{
	char m[11];
	m[0] = s->type == DIR ? 'd' : s->type == DEV ? 'c' : s->type == LNK ? 'l' : s->type == FIFO ? 'p' : '-';
	for (int i = 0; i < 9; i++)
		m[i + 1] = s->mode & (0400 >> i) ? "rwx"[i % 3] : '-';
	m[10] = 0;
	put(1, m);
}

static int listitem(const char *path, const char *name, int l)
{
	if (l) {
		struct stat s;
		if (lstat(path, &s) < 0)
			return 1;
		mode(&s);
		put(1, " ");
		number(1, s.links);
		put(1, " ");
		number(1, s.size);
		put(1, " ");
	}
	put(1, name);
	nl();
	return 0;
}

CMD(ls)
{
	int l = 0, a = 0, i = 1;
	while (i < ac && av[i][0] == '-') {
		for (char *s = av[i] + 1; *s; s++) {
			if (*s == 'l')
				l = 1;
			else if (*s == 'a')
				a = 1;
			else
				return 2;
		}
		i++;
	}
	do {
		const char *path = i < ac ? av[i] : ".";
		struct stat st;
		if ((l || stat(path, &st) < 0) && lstat(path, &st) < 0)
			return 1;
		if (st.type != DIR) {
			if (listitem(path, path, l))
				return 1;
		} else {
			int f = open(path, RD);
			if (f < 0)
				return 1;
			struct dirent60 d;
			int r;
			char p[192];
			if (a) {
				join(p, 192, path, ".");
				listitem(p, ".", l);
				join(p, 192, path, "..");
				listitem(p, "..", l);
			}
			while ((r = readdir(f, &d)) > 0) {
				if (!a && d.name[0] == '.')
					continue;
				if (join(p, 192, path, d.name) < 0 || listitem(p, d.name, l))
					return 1;
			}
			close(f);
			if (r < 0)
				return 1;
		}
	} while (++i < ac);
	return 0;
}

static void octal(int n)
{
	char b[5];b[4]=0;for(int i=3;i>=0;i--){b[i]='0'+(n&7);n>>=3;}put(1,b);
}
static int statformat(const char *format,const char *path)
{
	struct mxstatx x;struct mxtime t[3];struct account a;char b[5],*p=b;
	if(S(STATX,path,&x,t)<0){put(2,"stat: ");put(2,path);put(2,": failed\n");return 1;}
	for(int i=9;i>=0;i-=3)if(p!=b||x.st.mode>>i||!i)*p++='0'+(x.st.mode>>i&7);
	*p=0;
	for(;*format;format++){
		if(*format!='%'||!format[1]){write(1,format,1);continue;}
		switch(*++format){
		case 'n':put(1,path);break;
		case 's':number(1,x.st.size);break;
		case 'a':put(1,b);break;
		case 'A':mode(&x.st);break;
		case 'F':put(1,x.st.type==DIR?"directory":x.st.type==LNK?"symbolic link":x.st.type==FIFO?"fifo":
			x.st.type==DEV?"character special file":"regular file");break;
		case 'u':number(1,x.uid);break;
		case 'g':number(1,x.gid);break;
		case 'U':put(1,acc_find(0,x.uid,&a)<0?"UNKNOWN":a.name);break;
		case 'h':number(1,x.st.links);break;
		case 'i':number(1,x.st.ino);break;
		case 'X':number(1,t[0].lo);break;
		case 'Y':number(1,t[1].lo);break;
		case 'Z':number(1,t[2].lo);break;
		default:write(1,format,1);
		}
	}
	nl();
	return 0;
}
CMD(stat)
{
	const char *format=ac>3&&eq(av[1],"-c")?av[2]:0;
	int bad=0;
	for(;format&&ac>3;ac--,av++)bad|=statformat(format,av[3]);
	if(format)return bad;
	if(ac!=2){put(2,"usage: stat [-c format] file ...\n");return 2;}
	struct mxstatx x;struct mxtime t[3];
	if(S(STATX,av[1],&x,t)<0){put(2,"stat: ");put(2,av[1]);put(2,": failed\n");return 1;}
	const char *type=x.st.type==DIR?"directory":x.st.type==LNK?"symlink":x.st.type==FIFO?"fifo":"regular";
	put(1,"file ");put(1,av[1]);put(1,"\ntype ");put(1,type);put(1,"\ninode ");number(1,x.st.ino);
	put(1,"\nsize ");number(1,x.st.size);put(1,"\nlinks ");number(1,x.st.links);
	put(1,"\nmode ");octal(x.st.mode);put(1,"\nuid ");number(1,x.uid);put(1,"\ngid ");number(1,x.gid);
	put(1,"\natime ");number(1,t[0].lo);put(1,"\nmtime ");number(1,t[1].lo);put(1,"\nctime ");number(1,t[2].lo);nl();return 0;
}

CMD(mem)
{
	return show("/kern/memory");
}

CMD(uptime)
{
	return show("/kern/uptime");
}


CMD(uname)
{
	if (ac == 2 && eq(av[1], "-m"))
		return show("/kern/arch");
	if (ac == 2 && eq(av[1], "-a")) {
		char v[64], h[64], a[64];
		if (readtext("/kern/version", v, 64) < 0 || readtext("/kern/hostname", h, 64) < 0
		    || readtext("/kern/arch", a, 64) < 0)
			return 1;
		put(1, v);
		put(1, " ");
		put(1, h);
		put(1, " ");
		put(1, a);
		nl();
		return 0;
	}
	if (ac != 1)
		return 2;
	put(1, "XII\n");
	return 0;
}

CMD(ps)
{
	int f = open("/proc", RD);
	if (f < 0)
		return 1;
	put(1, "PID COMMAND\n");
	struct dirent60 d;
	while (readdir(f, &d) > 0) {
		char dir[64], p[96], s[512];
		join(dir, 64, "/proc", d.name);
		join(p, 96, dir, "cmdline");
		if (readtext(p, s, sizeof(s)) >= 0) {
			put(1, d.name);
			put(1, " ");
			put(1, s);
			nl();
		}
	}
	close(f);
	return 0;
}

CMD(kill)
{
 if(ac<2){put(2,"usage: kill pid ...\n");return 2;}
 int rc=0;
 for(int i=1;i<ac;i++){
  int pid=integer(av[i]);
  if(pid<=1||S(KILL,pid,15,0)<0)rc=report("kill",av[i]);
 }
 return rc;
}

CMD(sleep)
{
	int n = ac == 2 ? integer(av[1]) : -1;
	return n < 0 || n > 21474836 || S(SLEEP, n * 100, 0, 0) < 0;
}

CMD(test)
{
	if (ac == 2)
		return !*av[1];
	if (ac == 3) {
		struct stat s;
		if (eq(av[1], "-n"))
			return !*av[2];
		if (eq(av[1], "-z"))
			return !!*av[2];
		if (stat(av[2], &s) < 0)
			return 1;
		if (eq(av[1], "-e"))
			return 0;
		if (eq(av[1], "-f"))
			return s.type != REG;
		if (eq(av[1], "-d"))
			return s.type != DIR;
	}
	if (ac == 4 && eq(av[2], "="))
		return !eq(av[1], av[3]);
	return 2;
}

CMD(wc)
{
	int i = 1, opt = 0;
	if (i < ac && av[i][0] == '-') {
		if (eq(av[i], "-c"))
			opt = 'c';
		else if (eq(av[i], "-l"))
			opt = 'l';
		else
			return 2;
		i++;
	}
	int f = i < ac ? open(av[i], RD) : 0;
	if (f < 0 || ac > i + 1)
		return 1;
	uint chars = 0, lines = 0, words = 0;
	int inword = 0, n;
	char b[512];
	while ((n = read(f, b, sizeof(b))) > 0) {
		chars += n;
		for (int j = 0; j < n; j++) {
			lines += b[j] == '\n';
			if (b[j] > ' ') {
				words += !inword;
				inword = 1;
			} else
				inword = 0;
		}
	}
	if (!opt || opt == 'l')
		number(1, lines);
	if (!opt) {
		put(1, " ");
		number(1, words);
		put(1, " ");
	}
	if (!opt || opt == 'c')
		number(1, chars);
	if (i < ac) {
		put(1, " ");
		put(1, av[i]);
	}
	nl();
	return n < 0;
}

struct reader {
	int f, at, n;
	char data[512];
};
static int readline(struct reader *r, char *s, int cap)
{
	int n = 0;
	for (;;) {
		if (r->at == r->n) {
			r->n = read(r->f, r->data, sizeof(r->data));
			r->at = 0;
			if (r->n < 0)
				return -1;
			if (!r->n)
				break;
		}
		char c = r->data[r->at++];
		if (n + 1 == cap)
			return -1;
		s[n++] = c;
		if (c == '\n')
			break;
	}
	s[n] = 0;
	return n;
}

struct atom {
	uchar bits[32];
	int star;
};
static struct atom pattern[128];
static int atoms, anchor, endanchor;
static void patternbit(struct atom *a, uchar c)
{
	a->bits[c / 8] |= 1u << (c % 8);
}

static int compile(const char *p)
{
	if (*p == '^') {
		anchor = 1;
		p++;
	}
	while (*p) {
		if (*p == '$' && !p[1]) {
			endanchor = 1;
			break;
		}
		if (atoms == 128)
			return -1;
		struct atom *a = pattern + atoms++;
		if (*p == '[') {
			p++;
			int invert = *p == '^';
			if (invert)
				p++;
			if (*p == ']')
				patternbit(a, *p++);
			while (*p && *p != ']') {
				uchar lo = *p++, hi = lo;
				if (*p == '-' && p[1] && p[1] != ']') {
					hi = p[1];
					p += 2;
					if (hi < lo)
						return -1;
				}
				for (int j = lo; j <= hi; j++)
					patternbit(a, j);
			}
			if (*p++ != ']')
				return -1;
			if (invert)
				for (int i = 0; i < 32; i++)
					a->bits[i] ^= 255;
		} else if (*p == '.') {
			p++;
			for (int i = 0; i < 32; i++)
				a->bits[i] = 255;
		} else {
			if (*p == '\\' && !*++p)
				return -1;
			patternbit(a, *p++);
		}
		if (*p == '*') {
			a->star = 1;
			p++;
		}
	}
	return 0;
}

static int matches(char *s)
{
	uchar state[129] = { 1 }, next[129];
	for (int pos = 0;; pos++) {
		if (!anchor)
			state[0] = 1;
		for (int j = 0; j < atoms; j++)
			if (pattern[j].star && state[j])
				state[j + 1] = 1;
		int end = !s[pos] || s[pos] == '\n';
		if (state[atoms] && (!endanchor || end))
			return 1;
		if (end)
			return 0;
		for (int j = 0; j <= atoms; j++)
			next[j] = 0;
		uchar c = s[pos];
		for (int j = 0; j < atoms; j++)
			if (state[j] && (pattern[j].bits[c / 8] & (1u << (c % 8))))
				next[pattern[j].star ? j : j + 1] = 1;
		for (int j = 0; j <= atoms; j++)
			state[j] = next[j];
	}
}

CMD(grep)
{
	int i = 1, numbered = i < ac && eq(av[i], "-n");
	i += numbered;
	if (i >= ac || ac > i + 2)
		return 2;
	if (compile(av[i++]) < 0)
		return 2;
	struct reader r = {.f = i < ac ? open(av[i], RD) : 0 };
	char line[1024];
	int n, k = 0, found = 0;
	while ((n = readline(&r, line, sizeof(line))) > 0) {
		k++;
		if (matches(line)) {
			if (numbered) {
				number(1, k);
				put(1, ":");
			}
			put(1, line);
			found = 1;
		}
	}
	return n < 0 ? 2 : !found;
}

static int ends(int ac, char **av, int tail)
{
	int i = 1, count = 10;
	if (i < ac && eq(av[i], "-n")) {
		if (i + 1 >= ac)
			return 2;
		count = integer(av[i + 1]);
		i += 2;
	}
	if (count < 0 || ac > i + 1)
		return 2;
	struct reader r = {.f = i < ac ? open(av[i], RD) : 0 };
	if (r.f < 0)
		return 1;
	if (!count)
		return 0;
	char line[1024];
	static char ring[64][1024];
	if (tail && count > 64)
		return 2;
	int k = 0, n = 0;
	while ((tail || k < count) && (n = readline(&r, line, sizeof(line))) > 0) {
		if (tail)
			copystr(ring[k % count], 1024, line);
		else
			put(1, line);
		k++;
	}
	if (tail)
		for (int j = k > count ? k - count : 0; j < k; j++)
			put(1, ring[j % count]);
	return n < 0;
}

CMD(head)
{
	return ends(ac, av, 0);
}

CMD(tail)
{
	return ends(ac, av, 1);
}

CMD(sort)
{
	if(ac>2)return 2;
	static char lines[128][256];
	int order[128];
	struct reader r={.f=ac==2?open(av[1],RD):0};
	if(r.f<0)return 1;
	int n=0,k;char s[256];
	while((k=readline(&r,s,sizeof(s)))>0){
		if(n==128){if(ac==2)close(r.f);return 1;}
		copystr(lines[n],sizeof(lines[n]),s);int j=n;
		while(j&&cmp(lines[order[j-1]],s)>0){order[j]=order[j-1];j--;}
		order[j]=n++;
	}
	if(ac==2)close(r.f);
	if(k<0)return 1;
	for(int i=0;i<n;i++)if(put(1,lines[order[i]])<0)return 1;
	return 0;
}

CMD(uniq)
{
	if(ac>2)return 2;
	struct reader r = {.f = ac > 1 ? open(av[1], RD) : 0 };
	if(r.f<0)return 1;
	char prev[1024] = { 0 }, s[1024];
	int n;
	while ((n = readline(&r, s, 1024)) > 0)
		if (!eq(s, prev)) {
			if(put(1,s)<0){if(ac>1)close(r.f);return 1;}
			copystr(prev, 1024, s);
		}
	if(ac>1)close(r.f);
	return n < 0;
}

CMD(cut)
{
	char delim = '\t';
	int field = 0, i = 1;
	while (i < ac && av[i][0] == '-') {
		char op = av[i][1];
		char *s = av[i] + 2;
		if (!*s) {
			if (++i == ac)
				return 2;
			s = av[i];
		}
		if (op == 'd' && len(s) == 1)
			delim = *s;
		else if (op == 'f')
			field = integer(s);
		else
			return 2;
		i++;
	}
	if (field < 1)
		return 2;
	struct reader r = {.f = i < ac ? open(av[i], RD) : 0 };
	char line[1024];
	int n;
	while ((n = readline(&r, line, 1024)) > 0) {
		int k = 1, has = 0;
		for (int j = 0; j < n; j++)
			has |= line[j] == delim;
		for (int j = 0; j < n; j++) {
			if (line[j] == delim)
				k++;
			else if (line[j] == '\n' || k == field || !has)
				send(1, line + j, 1);
		}
	}
	return n < 0;
}

static int charset(const char *s, uchar *b)
{
	int n = 0;
	while (*s) {
		uchar lo = *s++, hi = lo;
		if (*s == '-' && s[1]) {
			hi = s[1];
			s += 2;
			if (hi < lo)
				return -1;
		}
		for (int i = lo; i <= hi; i++) {
			if (n == 256)
				return -1;
			b[n++] = i;
		}
	}
	return n;
}

CMD(tr)
{
	if (ac != 3)
		return 2;
	uchar src[256], dst[256], map[256], buf[512];
	int a = charset(av[1], src), b = charset(av[2], dst);
	if (a < 0 || b <= 0)
		return 2;
	for (int i = 0; i < 256; i++)
		map[i] = i;
	for (int i = 0; i < a; i++)
		map[src[i]] = dst[i < b ? i : b - 1];
	int n;
	while ((n = read(0, buf, sizeof(buf))) > 0) {
		for (int i = 0; i < n; i++)
			buf[i] = map[buf[i]];
		if (send(1, buf, n) < 0)
			return 1;
	}
	return n < 0;
}

CMD(tee)
{
	int f[21], n, opened = 0, rc = 1;
	if (ac > 22)
		return 1;
	for (int i = 1; i < ac; i++) {
		int fd = open(av[i], WR | CREATE | TRUNC);
		if (fd < 0)
			goto done;
		f[opened++] = fd;
	}
	char b[512];
	while ((n = read(0, b, sizeof(b))) > 0) {
		if (send(1, b, n) < 0)
			goto done;
		for (int i = 0; i < opened; i++)
			if (send(f[i], b, n) < 0)
				goto done;
	}
	rc = n < 0;
 done:
	while (opened)
		close(f[--opened]);
	return rc;
}

static uchar counted[8192];
static int tree(const char *p,int du,int depth,uint *total)
{
	struct stat s;
	if(depth>40||stat(p,&s)<0)return 1;
	uint sum=s.size;
	if(du&&s.type==REG&&s.links>1){
		if(s.ino<0||s.ino>=(int)(sizeof(counted)*8))return 1;
		uchar mask=1u<<(s.ino%8);
		if(counted[s.ino/8]&mask){*total=0;return 0;}
		counted[s.ino/8]|=mask;
	}
	if(!du){if(put(1,p)<0||put(1,"\n")<0)return 1;}
	if(s.type==DIR){
		int f=open(p,RD);if(f<0)return 1;
		struct dirent60 d;int r;
		while((r=readdir(f,&d))>0){
			char child[192];uint v;
			if(join(child,sizeof(child),p,d.name)<0||tree(child,du,depth+1,&v)){close(f);return 1;}
			sum+=v;
		}
		close(f);if(r<0)return 1;
	}
	if(du){number(1,sum);put(1," ");put(1,p);nl();}
	*total=sum;return 0;
}
CMD(find){if(ac>2)return 2;uint total;return tree(ac==2?av[1]:".",0,0,&total);}
CMD(du){if(ac>2)return 2;for(uint i=0;i<sizeof(counted);i++)counted[i]=0;uint total;return tree(ac==2?av[1]:".",1,0,&total);}

CMD(od)
{
	if(ac>2)return 2;
	int f=ac==2?open(av[1],RD):0;if(f<0)return 1;
	int n;uchar b[16];const char *h="0123456789abcdef";
	while((n=read(f,b,sizeof(b)))>0){
		for(int i=0;i<n;i++){char v[]={h[b[i]>>4],h[b[i]&15],' '};if(send(1,v,3)<0){if(ac==2)close(f);return 1;}}
		if(put(1,"\n")<0){if(ac==2)close(f);return 1;}
	}
	if(ac==2&&close(f)<0)return 1;
	return n<0;
}

CMD(cmp)
{
	if(ac!=3)return 2;
	int x=open(av[1],RD);if(x<0)return 2;
	int y=open(av[2],RD);if(y<0){close(x);return 2;}
	char a,b;int n,m,result=0;
	do{
		n=read(x,&a,1);m=read(y,&b,1);
		if(n<0||m<0){result=2;break;}
		if(n!=m||(n&&a!=b)){result=1;break;}
	}while(n);
	if(close(x)<0||close(y)<0)return 2;
	return result;
}

static int pathpart(char *p, int base)
{
	int n = len(p);
	while (n > 1 && p[n - 1] == '/')
		n--;
	int k = n;
	while (k > 0 && p[k - 1] != '/')
		k--;
	if (!n)
		put(1, ".");
	else if (n == 1 && *p == '/')
		put(1, "/");
	else if (base)
		send(1, p + k, n - k);
	else if (!k)
		put(1, ".");
	else {
		while (k > 1 && p[k - 1] == '/')
			k--;
		send(1, p, k);
	}
	nl();
	return 0;
}

CMD(basename)
{
	return ac == 2 ? pathpart(av[1], 1) : 2;
}

CMD(dirname)
{
	return ac == 2 ? pathpart(av[1], 0) : 2;
}

CMD(printf)
{
	if(ac<2)return 2;
	int i=2;
	for(char *s=av[1];*s;s++){
		if(*s=='%'){
			if(s[1]=='s'){if(i<ac&&put(1,av[i++])<0)return 1;s++;}
			else if(s[1]=='%'){if(put(1,"%")<0)return 1;s++;}
			else return 2;
		}else if(*s=='\\'){
			if(!s[1])return 2;
			if(s[1]>='0'&&s[1]<='7'){
				char o=0;
				for(int k=0;k<3&&s[1]>='0'&&s[1]<='7';k++)o=o*8+*++s-'0';
				if(send(1,&o,1)<0)return 1;
				continue;
			}
			char c=s[1];const char *v=c=='e'?"\033":c=='n'?"\n":c=='t'?"\t":c=='r'?"\r":c=='b'?"\b":c=='a'?"\a":c=='v'?"\v":c=='f'?"\f":c=='\\'?"\\":0;
			if(!v)return 2;
			if(put(1,v)<0)return 1;
			s++;
		}else if(send(1,s,1)<0)return 1;
	}
	return i==ac?0:2;
}

static int prettytrace(void){
 struct reader r={.f=open("/kern/trace",RD)};if(r.f<0)return 1;char line[192];int n;
 while((n=readline(&r,line,sizeof(line)))>0){char*v[8];int k=0;char*p=line;while(*p&&k<8){v[k++]=p;while(*p&&*p!=' '&&*p!='\n')p++;if(*p)*p++=0;}
 if(k==2){put(1,v[0]);put(1," ");put(1,v[1]);nl();continue;}
 if(k!=8)continue;
 if(eq(v[3],"syscall_exit")){put(1,v[4]);put(1," = ");put(1,v[5]);nl();}
 else if(eq(v[3],"syscall_enter")){put(1,v[4]);put(1,"(");for(int i=5;i<8;i++){if(i!=5)put(1,", ");uint x=0;for(char*q=v[i];*q;q++)x=x*10+*q-'0';char h[11]="0x00000000";for(int j=9;j>=2;j--){h[j]="0123456789abcdef"[x&15];x>>=4;}put(1,h);}put(1,")\n");}}
 close(r.f);return n<0;
}
CMD(trace)
{
	int mode=0,first=1;if(ac>1&&eq(av[1],"-s")){mode=1;first++;}else if(ac>1&&eq(av[1],"-r")){mode=2;first++;}
	if (ac <= first)
		return 2;
	int f = open("/kern/tracectl", WR);
	if (f < 0 || send(f, "next", 4) < 0) {
		if (f >= 0)
			close(f);
		put(2, "trace: unavailable\n");
		return 1;
	}
	int p = fork();
	if (!p) {
		close(f);
		run(av + first, env);
		exit(127);
	}
	int s = 1;
	if (p > 0 && wait(p, &s) >= 0) {
		if (mode==1?show("/kern/tracesummary"):mode==2?show("/kern/trace"):prettytrace())
			s = 1;
	}
	if (send(f, "off", 3) < 0)
		s = 1;
	close(f);
	return s;
}

static char *value(char *s, const char *key)
{
	while (*s) {
		char *p = s;
		int i = 0;
		while (key[i] && key[i] == *p)
			p++, i++;
		if (!key[i] && *p == ' ') {
			char *v = ++p;
			while (*p && *p != '\n')
				p++;
			*p = 0;
			return v;
		}
		while (*s && *s != '\n')
			s++;
		if (*s)
			s++;
	}
	return 0;
}

#ifdef XII_AMD64
typedef unsigned long long memval;
#define MEMVAL_MAX (~0ULL)
#else
typedef unsigned memval;
#define MEMVAL_MAX (~0U)
#endif
static int memnumber(const char *s,memval *v)
{
	memval n=0;
	if(!s||!*s)return -1;
	for(;*s;s++){
		unsigned d=*s-'0';
		if(d>9||n>(MEMVAL_MAX-d)/10)return -1;
		n=n*10+d;
	}
	*v=n;return 0;
}
static void memprint(memval v,int unit)
{
	static const char *units[]={"B","KiB","MiB","GiB","TiB"};
	memval scale=1;int u=unit;
	while(u<4&&v/scale>=1024){scale*=1024;u++;}
	memval q=v/scale,r=v%scale;char digits[24];int n=24;
	do{digits[--n]='0'+q%10;q/=10;}while(q);
	send(1,digits+n,24-n);
	if(u){put(1,".");char d=(char)('0'+r*10/scale);send(1,&d,1);}
	put(1," ");put(1,units[u]);
}
CMD(free)
{
	if(ac!=1)return 2;
	char raw[256],a[256],b[256],c[256];memval total,used,avail;
	if(readtext("/kern/memory",raw,sizeof(raw))<0||copystr(a,sizeof(a),raw)<0||copystr(b,sizeof(b),raw)<0||
	   copystr(c,sizeof(c),raw)<0||memnumber(value(a,"total"),&total)<0||
	   memnumber(value(b,"allocated"),&used)<0||memnumber(value(c,"free"),&avail)<0||
	   used>total||avail>total-used)return 1;
	put(1,"total ");memprint(total,0);nl();put(1,"allocated ");memprint(used,0);nl();put(1,"free ");memprint(avail,0);nl();
	return 0;
}
CMD(df)
{
	if(ac!=1)return 2;
	char raw[512],a[512];memval total,avail;const char *name="disk";int unit=1;
	if(readtext("/kern/files",raw,sizeof(raw))<0||copystr(a,sizeof(a),raw)<0)return 1;
	if(memnumber(value(a,"capacity_kib"),&total)<0||memnumber(value(raw,"free_kib"),&avail)<0){
		name="memory";unit=0;
		if(readtext("/kern/memory",raw,sizeof(raw))<0||copystr(a,sizeof(a),raw)<0||
		   memnumber(value(a,"total"),&total)<0||memnumber(value(raw,"free"),&avail)<0)return 1;
	}
	if(avail>total)return 1;
	put(1,"root on ");put(1,name);put(1,"\ntotal ");memprint(total,unit);
	put(1,"\nused ");memprint(total-avail,unit);put(1,"\nfree ");memprint(avail,unit);nl();
	return 0;
}
static int artwidth(const char *s, int *len)
{
	unsigned char c0 = (unsigned char)*s;
	unsigned cp;
	int need, i;
	if (c0 < 0x80) {
		*len = 1;
		return 1;
	}
	need = c0 >= 0xf0 ? 4 : c0 >= 0xe0 ? 3 : c0 >= 0xc0 ? 2 : 0;
	if (!need) {
		*len = 1;
		return 1;
	}
	cp = c0 & (need == 4 ? 7 : need == 3 ? 0xf : 0x1f);
	for (i = 1; i < need; i++) {
		unsigned char c = (unsigned char)s[i];
		if (!c || (c & 0xc0) != 0x80) {
			*len = 1;
			return 1;
		}
		cp = (cp << 6) | (c & 0x3f);
	}
	if (cp < (need == 4 ? 0x10000U : need == 3 ? 0x800U : 0x80U) || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) {
		*len = 1;
		return 1;
	}
	*len = need;
	return mx_cpwidth(cp);
}

static char *cpuname(char *s)
{
	char *out = s;
	for (char *p = s; p && *p && !starts(p, " w/ ") && !starts(p, " with ") && !starts(p, " @ ");) {
		int mark = starts(p, "(R)") ? 3 : starts(p, "(TM)") ? 4 : 0;
		p += mark;
		if (!mark)
			*out++ = *p++;
	}
	if (s)
		*out = 0;
	return s;
}
CMD(fetch)
{
	int no = ac == 2 && eq(av[1], "-n"), only = ac == 2 && eq(av[1], "-l");
	int vertical = ac == 2 && eq(av[1], "-v");
	if (ac > 1 && !no && !only && !vertical)
		return 2;
	if (only) {
		int f = open("/usr/share/misc/mascot", RD);
		if(f<0)f=open("/usr/share/misc/mascot-default",RD);
        if(f<0)return 1;
        int rc=stream(f,1);close(f);return rc;
	}
	char host[64], vers[64], arch[32], cpu[128], up[96], mem[256], os[64];
	char *v[] = { 0, 0, 0, 0, 0, 0, 0, 0, 0 };
	const char *label[] =
	    { "", "os:", "kernel:", "arch:", "cpu:", "uptime:", "memory:", "shell:", "procs:" };
	char userhost[128];
	char ident[80];char *u=readtext("/kern/identity",ident,80)<0?0:value(ident,"user");
	if (u && readtext("/kern/hostname", host, 64) >= 0 && len(u) + len(host) + 2 <= 128) {
		copystr(userhost, 128, u);
		int n = len(u);
		userhost[n++] = '@';
		copystr(userhost + n, 128 - n, host);
		v[0] = userhost;
	}
	if (readtext("/etc/version", os, 64) >= 0)
		v[1] = os;
	if (readtext("/kern/version", vers, 64) >= 0)
		v[2] = vers;
	if (readtext("/kern/arch", arch, 32) >= 0)
		v[3] = arch;
	if (readtext("/kern/cpu", cpu, 128) >= 0) {
		v[4] = cpuname(value(cpu, "model"));
		if (!v[4])
			v[4] = value(cpu, "vendor");
	}
	if (readtext("/kern/uptime", up, 96) >= 0)
		v[5] = value(up, "seconds");
	if (readtext("/kern/memory", mem, 256) >= 0)
		v[6] = mem;
	v[7] = getenv("SHELL");
	int f = open("/proc", RD), count = 0;
	if (f >= 0) {
		struct dirent60 d;
		while (readdir(f, &d) > 0)
			count++;
		close(f);
		v[8] = "";
	}
	char art[2048];
	int width = 0;
	if (no || (readtext("/usr/share/misc/mascot",art,sizeof(art))<=0 &&
               readtext("/usr/share/misc/mascot-default",art,sizeof(art))<=0))art[0]=0;
	for (char *p = art; *p;) {
		int n = 0;
		while (*p && *p != '\n') {
			int len;
			n += artwidth(p, &len);
			p += len;
		}
		if (n > width)
			width = n;
		if (*p)
			p++;
	}
	if (vertical && *art) {

		for (char *q = art; *q;) {
			char *start = q;
			while (*q && *q != '\n')
				q++;
			send(1, start, q - start);
			nl();
			if (*q)
				q++;
		}
		width = 0;
		art[0] = 0;
	}
	char *p = art;
	for (int i = 0; i < 9 || *p; i++) {
		int n = 0;
		if (i >= 2) {
			if (*p) {
				put(1, " ");
				n++;
			}
			while (*p && *p != '\n') {
				int len, w = artwidth(p, &len);
				send(1, p, len);
				p += len;
				n += w;
			}
			if (*p)
				p++;
		}
		if (i < 9 && v[i]) {
			if (width)
				while (n++ < width + 4)
					put(1, " ");
			put(1, label[i]);
			if (i) {
				for (int j = len(label[i]); j < 8; j++)
					put(1, " ");
			}
			if (i == 8)
				number(1, count);
			else if(i==6){char duplicate[256];copystr(duplicate,256,mem);char*a=value(duplicate,"allocated"),*t=value(mem,"total");memval used,all;if(!memnumber(a,&used)&&!memnumber(t,&all)){memprint(used,0);put(1," / ");memprint(all,0);}}
 else put(1, v[i]);
			if (i == 5)
				put(1, " s");

		}
		nl();
	}
	return 0;
}

CMD(whoami)
{
    (void)av;
    if (ac != 1) return 2;
    struct account a;
    if (acc_find(0, (uint)S(GETCRED, 2, 0, 0), &a) < 0) return 1;
    put(1, a.name); nl();
    return 0;
}
CMD(id)
{
    uint uid = (uint)S(GETCRED, 2, 0, 0), gid = (uint)S(GETCRED, 3, 0, 0);
    uint euid = (uint)S(GETCRED, 0, 0, 0), egid = (uint)S(GETCRED, 1, 0, 0);
    struct account a;
    if (ac == 2 && (eq(av[1], "-un") || eq(av[1], "-nu"))) {
        if (acc_find(0, euid, &a) < 0) return 1;
        put(1, a.name); nl();
        return 0;
    }
    if (ac == 2 && (eq(av[1], "-u") || eq(av[1], "-g") || eq(av[1], "-G"))) {
        number(1, av[1][1] == 'u' ? euid : egid); nl();
        return 0;
    }
    if (ac != 1) { put(2, "usage: id [-u | -g | -G | -un]\n"); return 2; }
    put(1, "uid "); number(1, uid); nl();
    put(1, "euid "); number(1, euid); nl();
    put(1, "gid "); number(1, gid); nl();
    put(1, "egid "); number(1, egid); nl();
    if (acc_find(0, uid, &a) == 0) { put(1, "user "); put(1, a.name); nl(); }
    return 0;
}
CMD(tty){(void)ac;(void)av;char name[16];if(S(TTYNAME,0,name,sizeof(name))<0){put(1,"not a tty\n");return 1;}put(1,name);nl();return 0;}
CMD(date){(void)av;if(ac!=1)return 2;char b[64];if(readtext("/kern/rtc",b,sizeof(b))<0)return 1;if(eq(b,"clock unavailable")){put(2,"date: clock unavailable\n");return 1;}put(1,b);nl();return 0;}
CMD(clear){(void)ac;(void)av;return put(1,"\033[2J\033[H")<0;}
CMD(man){char path[96];if(ac!=2){put(2,"usage: man topic\n");return 2;}int valid=1;for(char*p=av[1];*p;p++)if(*p=='/')valid=0;if(valid&&join(path,96,"/usr/share/man",av[1])==0&&!show(path))return 0;put(2,"man: no entry for ");put(2,av[1]);nl();return 1;}
static int helpmanual(const char *name)
{
	char path[96];
	if (join(path, sizeof(path), "/usr/share/man", name) != 0)
		return 0;
	int f = open(path, RD);
	if (f < 0)
		return 0;
	close(f);
	return 1;
}

static void helpword(int *col, const char *name, int mark)
{
	int width = len(name) + mark;
	if (*col && *col + 2 + width > 78) {
		nl();
		*col = 0;
	}
	if (*col) {
		put(1, "  ");
		*col += 2;
	}
	put(1, name);
	if (mark)
		put(1, "*");
	*col += width;
}

static char helpnames[160][61];

CMD(help)
{
	if (ac == 2)
		return u_man(ac, av);
	if (ac != 1) {
		put(2, "usage: help [topic]\n");
		return 2;
	}
	put(1, "XII commands\n");
	put(1, "* = manual page; use \"help NAME\" or \"man NAME\" to read it.\n");
	int setup = open("/bin/setup-xii", RD);
	if (setup >= 0) {
		close(setup);
		put(1, "To install XII, run \"setup-xii\".\n");
	}
	nl();
	int count = 0, f = open("/bin", RD);
	struct dirent60 d;
	while (f >= 0 && readdir(f, &d) > 0 && count < 160) {
		int i = 0;
		while (i < 60 && d.name[i]) {
			helpnames[count][i] = d.name[i];
			i++;
		}
		helpnames[count][i] = 0;
		count++;
	}
	if (f >= 0)
		close(f);
	for (int i = 0; i < count; i++) {
		int min = i;
		for (int j = i + 1; j < count; j++)
			if (cmp(helpnames[j], helpnames[min]) < 0)
				min = j;
		if (min != i) {
			char tmp[61];
			copystr(tmp, sizeof(tmp), helpnames[i]);
			copystr(helpnames[i], sizeof(helpnames[i]), helpnames[min]);
			copystr(helpnames[min], sizeof(helpnames[min]), tmp);
		}
	}
	int col = 0;
	for (int i = 0; i < count; i++) {
		helpword(&col, helpnames[i], helpmanual(helpnames[i]));
	}
	nl();
	const char *builtins[] = { "cd", "exit", "export" };
	put(1, "\nShell builtins:");
	for (uint i = 0; i < sizeof(builtins) / sizeof(builtins[0]); i++) {
		put(1, i ? "  " : " ");
		put(1, builtins[i]);
		if (helpmanual(builtins[i]))
			put(1, "*");
	}
	nl();
	return 0;
}
CMD(yes){while(1){if(ac==1){if(put(1,"y\n")<0)return 1;}else if(u_echo(ac,av))return 1;}}
CMD(strings){int f=ac>1?open(av[1],RD):0;char b[256],first[4];int r,k=0;while((r=read(f,b,256))>0)for(int i=0;i<r;i++){char c=b[i];if(c>=32&&c<127){if(k<4){first[k++]=c;if(k==4)send(1,first,4);}else send(1,&c,1);}else{if(k==4)nl();k=0;}}if(k==4)nl();return r<0;}
CMD(more){if(!S(ISATTY,1,0,0))return u_cat(ac,av);char name[16];if(S(TTYNAME,1,name,sizeof(name))<0)return 1;
	int f=ac>1?open(av[1],RD):0,k=open(name,RD),rows=0,r;char b,key=0;
	struct mxtermios saved,raw;S(TTYGET,1,&saved,0);raw=saved;raw.lflag=0;S(TTYSET,1,&raw,0);
	while(key!='q'&&(r=read(f,&b,1))>0){send(1,&b,1);if(b=='\n'&&++rows==23){put(1,"--More--");if(read(k,&key,1)!=1)key='q';put(1,"\r        \r");rows=0;}}
	S(TTYSET,1,&saved,0);return key!='q'&&r<0;}
static int tickvalue(uint *t)
{
	char b[96];
	if (readtext("/kern/uptime", b, sizeof(b)) < 0)
		return -1;
	char *s = value(b, "ticks");
	if (!s || !*s)
		return -1;
	uint n = 0;
	for (; *s; s++) {
		if (*s < '0' || *s > '9' || n > (0xffffffffu - (*s - '0')) / 10)
			return -1;
		n = n * 10 + (*s - '0');
	}
	*t = n;
	return 0;
}
CMD(time)
{
	uint start, end;
	if (ac < 2)
		return 2;
	if (tickvalue(&start) < 0)
		return 1;
	int p = fork(), rc;
	if (!p) {
		run(av + 1, env);
		exit(127);
	}
	if (p < 0 || wait(p, &rc) != p || tickvalue(&end) < 0)
		return 1;
	put(2, "elapsed_ticks ");
	number(2, end - start);
	put(2, "\n");
	return rc;
}
CMD(panic)
{
	if (ac != 1) {
		put(2, "usage: panic\n");
		return 2;
	}
	int f = open("/kern/power", WR);
	if (f >= 0) {
		int rc = send(f, "panic", 5) < 0;
		if (close(f) < 0)
			rc = 1;
		if (!rc)
			return 0;
	}
	put(2, "panic: disabled (build with PANIC_TEST=1)\n");
	return 1;
}
CMD(shutdown){(void)ac;(void)av;int f=open("/kern/power",WR);return f<0||put(f,"halt")<0;}
CMD(reboot){(void)ac;(void)av;int f=open("/kern/power",WR);return f<0||put(f,"reboot")<0;}
static int readpass(const char *prompt, char *out, int cap)
{
    put(2, prompt);
    int n = acc_type(out, cap, 1);
    put(2, "\n");
    return n;
}
CMD(passwd)
{
    uint ruid = (uint)S(GETCRED, 2, 0, 0);
    int privileged = ruid == 0;
    struct account self, target;
    if (acc_find(0, ruid, &self) < 0) { put(2, "passwd: unknown user\n"); return 1; }
    const char *name = ac > 1 ? av[1] : self.name;
    if (ac > 2) { put(2, "usage: passwd [user]\n"); return 2; }
    if (acc_find(name, ~0u, &target) < 0) { put(2, "passwd: no such user\n"); return 1; }
    if (!privileged && !eq(name, self.name)) { put(2, "passwd: permission denied\n"); return 1; }
    if (!privileged) {
        char old[128];
        if (target.hash[0] == '*' || !target.hash[0]) { put(2, "passwd: password locked\n"); return 1; }
        readpass("Current password: ", old, sizeof(old));
        if (pwcheck(old, target.hash) < 0) { put(2, "passwd: incorrect password\n"); return 1; }
    }
    char first[128], second[128], salt[17], hash[160];
    if (readpass("New password: ", first, sizeof(first)) < 0) return 1;
    if (!first[0]) { put(2, "passwd: empty password\n"); return 1; }
    readpass("Repeat password: ", second, sizeof(second));
    if (!eq(first, second)) { put(2, "passwd: passwords do not match\n"); return 1; }
    pwsalt(salt);
    if (pwmkhash(first, salt, hash, sizeof(hash)) < 0 || acc_sethash(name, hash) < 0) {
        put(2, "passwd: cannot update password\n"); return 1;
    }
    put(1, "password updated\n");
    return 0;
}
CMD(su)
{
    const char *name = "root", *command = 0;
    int named = 0;
    for (int i = 1; i < ac; i++) {
        if (eq(av[i], "-c") && i + 1 < ac) command = av[++i];
        else if (!named && av[i][0] != '-') { name = av[i]; named = 1; }
        else { put(2, "usage: su [-c command] [user]\n"); return 2; }
    }
    struct account a;
    if (acc_find(name, ~0u, &a) < 0) { put(2, "su: no such user\n"); return 1; }
    if ((uint)S(GETCRED, 2, 0, 0) != 0) {
        char pass[128];
        if (a.hash[0] == '*' || !a.hash[0]) { put(2, "su: password locked\n"); return 1; }
        readpass("Password: ", pass, sizeof(pass));
        if (pwcheck(pass, a.hash) < 0) { put(2, "su: incorrect password\n"); return 1; }
    }
    char **envp = acc_become(&a);
    if (!envp) { put(2, "su: cannot change user\n"); return 1; }
    char *args[4] = { envp[2] + 6 };
    if (command) { args[1] = "-c"; args[2] = (char *)command; }
    exec(args[0], args, envp);
    put(2, "su: cannot execute shell\n");
    return 1;
}
CMD(login)
{
    (void)ac; (void)av;
    if (S(GETCRED, 0, 0, 0)) { put(2, "login: only root can start a session\n"); return 1; }
    for (;;) {
        char host[65], name[33], pass[128];
        struct account a;
        int n = S(HOSTNAME, host, sizeof(host), 0);
        if (n >= 0) put(1, host);
        put(1, " login: ");
        if (acc_type(name, sizeof(name), 0) < 0) return 1;
        if (!name[0]) continue;
        readpass("Password: ", pass, sizeof(pass));
        if (acc_find(name, ~0u, &a) < 0 || pwcheck(pass, a.hash) < 0) {
            S(SLEEP, 200, 0, 0);
            put(1, "wrong name or password\n");
            continue;
        }
        char **envp = acc_login(&a);
        if (!envp) return 1;
        char *args[] = { envp[2] + 6, 0 };
        exec(args[0], args, envp);
        put(2, "login: cannot execute shell\n");
        return 1;
    }
}
static int maypermit(const char *user, const char *cmd, int *nopass)
{
    char *p = readfile("/etc/may.conf", 0);
    if (!p) return 0;
    while (*p) {
        char *line = acc_line(&p), *w[16];
        int nw = 0;
        char *s = line;
        while (*s && nw < 16) {
            while (*s == ' ' || *s == '\t') s++;
            if (!*s) break;
            w[nw++] = s;
            while (*s && *s != ' ' && *s != '\t') s++;
            if (*s) *s++ = 0;
        }
        if (nw < 2 || w[0][0] == '#' || !eq(w[0], "permit")) continue;
        int np = 0, k = 1;
        for (; k < nw; k++) {
            if (eq(w[k], "nopass")) { np = 1; continue; }
            if (eq(w[k], "keepenv") || eq(w[k], "persist") || eq(w[k], "setenv")) continue;
            break;
        }
        if (k >= nw || w[k][0] == ':') continue;
        if (!eq(w[k], user)) continue;
        k++;
        if (k + 1 < nw && eq(w[k], "as")) { if (!eq(w[k+1], "root")) continue; k += 2; }
        if (k + 1 < nw && eq(w[k], "cmd")) { if (!eq(w[k+1], cmd)) continue; }
        *nopass = np;
        return 1;
    }
    return 0;
}
CMD(may)
{
    if (ac < 2) { put(2, "usage: may command [args]\n"); return 2; }
    uint ruid = (uint)S(GETCRED, 2, 0, 0), euid = (uint)S(GETCRED, 0, 0, 0);
    struct account a;
    if (acc_find(0, ruid, &a) < 0) { put(2, "may: unknown user\n"); return 1; }
    if (euid != 0) { put(2, "may: not setuid root\n"); return 1; }
    int nopass = 0;
    if (!maypermit(a.name, av[1], &nopass)) { put(2, "may: not permitted\n"); return 1; }
    if (!nopass) {
        char pass[128];
        if (a.hash[0] == '*' || !a.hash[0]) { put(2, "may: password locked\n"); return 1; }
        readpass("may: password: ", pass, sizeof(pass));
        if (pwcheck(pass, a.hash) < 0) { put(2, "may: incorrect password\n"); return 1; }
    }
    const char *cmd = av[1];
    char path[192];
    if (cmd[0] != '/') {
        const char *dirs[] = { "/bin/", "/usr/local/bin/", 0 };
        for (int i = 0; dirs[i]; i++) {
            int n = 0;
            for (const char *s = dirs[i]; *s; s++) path[n++] = *s;
            for (const char *s = cmd; *s && n < 190; s++) path[n++] = *s;
            path[n] = 0;
            if (S(STAT, path, &(struct stat){0}, 0) >= 0) { cmd = path; break; }
        }
    }
    if (S(SETCRED, 1, 0, 0) < 0) { put(2, "may: cannot set group\n"); return 1; }
    uint ids[1] = { 0 };
    S(SETGROUPS, 1, ids, 0);
    exec(cmd, av + 1, env);
    put(2, "may: cannot execute command\n");
    return 1;
}
int main(int ac, char **av)
{
	int r = PROGRAM(ac, av);
	return r;
}
