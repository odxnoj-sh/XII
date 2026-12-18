#include "u.h"
#define LINES 128
#define WIDTH 256
static char lines[LINES][WIDTH], file[192];
static int count, current, dirty, interactive;
static char pending[LINES][WIDTH];
static int getline(int f, char *s)
{
	int n = 0, m, overflow = 0;
	char c;
	while ((m = read(f, &c, 1)) == 1) {
        if(f==0&&interactive){
            if(c==4&&n==0&&!overflow){m=0;break;}
            if(c==8||c==127){if(n&&!overflow){n--;put(1,"\b \b");}continue;}
            if(c=='\r')c='\n';
            if(c!='\n'&&c!='\t'&&((uchar)c<32||(uchar)c>=127))continue;
            send(1,&c,1);
        }
		if (!c || n == WIDTH - 1) overflow = 1;
        else if (!overflow) s[n++] = c;
		if (c == '\n')
			break;
	}
	s[n] = 0;
	return m < 0 ? -1 : overflow ? -2 : n;
}

static void copyline(char *d, const char *s)
{
	while ((*d++ = *s++));
}

static int insert(int at, const char *s)
{
	if (count >= LINES || at < 0 || at > count || len(s) >= WIDTH)
		return -1;
	for (int i = count; i > at; i--)
		copyline(lines[i], lines[i - 1]);
	copyline(lines[at], s);
	count++;
	current = at + 1;
	return 0;
}

static int address(char **s)
{
	char *p = *s;
	if (*p == '.') {
		(*s)++;
		return current;
	}
	if (*p == '$') {
		(*s)++;
		return count;
	}
	if (*p < '0' || *p > '9')
		return -1;
	int n = 0;
	while (*p >= '0' && *p <= '9') {
		if (n > LINES)
			return -2;
		n = n * 10 + *p++ - '0';
	}
	*s = p;
	return n;
}

/* Save through a unique sibling, preserving the previous file on failure. */
static int save(const char *name){
 struct stat st;int exists=stat(name,&st)==0;
 if(exists&&(st.type!=REG||!(st.mode&0200)))return -1;
 char tmp[192];int n=len(name);while(n&&name[n-1]!='/')n--;
 if(n+13>=(int)sizeof(tmp))return -1;
 for(int i=0;i<n;i++)tmp[i]=name[i];
 const char *prefix=".ed-";while(*prefix)tmp[n++]=*prefix++;
 uint pid=S(GETPID,0,0,0);
 for(int i=7;i>=0;i--)tmp[n++]="0123456789abcdef"[(pid>>(4*i))&15];
 tmp[n]=0;
 int f=open(tmp,WR|CREATE|EXCL);if(f<0)return -1;
 int bytes=0,rc=0;
 for(int i=0;i<count;i++){
  int size=len(lines[i]);
  if(send(f,lines[i],size)<0){rc=-1;break;}
  bytes+=size;
  if(i+1<count&&(!size||lines[i][size-1]!='\n')){
   if(send(f,"\n",1)<0){rc=-1;break;}bytes++;
  }
 }
 if(close(f)<0)rc=-1;
 if(!rc&&S(CHMOD,tmp,exists?st.mode&0777:0644,0)==0&&S(RENAME,tmp,name,0)==0)return bytes;
 S(UNLINK,tmp,0,0);return -1;
}
static int command(char *line)
{
	char *p = line;
	int first = address(&p), last = first;
	if (*p == ',') {
		p++;
		last = address(&p);
		if (first == -1)
			first = 1;
		if (last == -1)
			last = count;
	}
	char c = *p;
    if(c) p++;
    if(c!='w'&&*p)return -1;
	if(c=='h'&&first==-1){put(1,"a append, i insert, c change, p print, n numbered print, d delete, w save, q quit, Q discard; . ends input\n");return 0;}
	if (c == 'q' || c == 'Q')
        return first!=-1||(c=='q'&&dirty)?-1:1;
	if (c == 'w') {
        if(first!=-1)return -1;
		while (*p == ' ')
			p++;
		char *name = *p ? p : file;
        if (!*name || len(name) >= (int)sizeof(file)) return -1;
        int bytes=save(name);if(bytes<0)return -1;
		copyline(file, name);
		dirty = 0;
		number(1, bytes);
		put(1, "\n");
		return 0;
	}
	if (c == '=') {
		number(1, last == -1 ? count : last);
		put(1, "\n");
		return 0;
	}
	if (first == -1)
		first = last = current;
	if (first < 0 || last < first || last > count)
		return -1;
    if(c=='a'||c=='i'||c=='c'){
        int at=c=='i'&&first?first-1:last,remove=0;
        if(c=='c'){if(!first)return -1;at=first-1;remove=last-first+1;}
        int n,total=0,error=0;char line[WIDTH];
        if(interactive)put(1,"input (end with .)\n");
        while((n=getline(0,line))!=0){
            if(n==-1)return -1;
            if(n==-2){error=1;continue;}
            if(eq(line,".\n")||eq(line,"."))break;
            if(error||total>=LINES-count+remove){error=1;continue;}
            copyline(pending[total++],line);
        }
        if(error)return -1;
        for(int i=at;i<count-remove;i++)copyline(lines[i],lines[i+remove]);
        count-=remove;
        for(int i=0;i<total;i++)insert(at+i,pending[i]);
        if(!total)current=at<count?at+1:count;
        if(remove||total)dirty=1;
        return 0;
    }
	if (!first)
		return -1;
	if (c == 'p' || c == 'n' || !c) {
        for(int i=first-1;i<last;i++){
            if(c=='n'){number(1,i+1);put(1,"\t");}
            if(put(1,lines[i])<0)return -1;
            if(!len(lines[i])||lines[i][len(lines[i])-1]!='\n')put(1,"\n");
        }
		current = last;
		return 0;
	}
	if (c == 'd') {
		int num = last - first + 1;
		for (int i = first - 1; i < count - num; i++)
			copyline(lines[i], lines[i + num]);
		count -= num;
		current = first <= count ? first : count;
		dirty = 1;
		return 0;
	}
	return -1;
}

int main(int ac, char **av)
{
	if (ac > 2)
		return 2;
	if (ac == 2) {
		if (len(av[1]) >= (int)sizeof(file))
			return 2;
		copyline(file, av[1]);
		int f = open(file, RD);
		if (f >= 0) {
			char s[WIDTH];
			int n;
			while ((n = getline(f, s)) > 0)
				if (insert(count, s) < 0){close(f);put(2,"ed: too many lines\n");return 1;}
			close(f);
			if (n < 0){put(2,"ed: invalid or oversized line\n");return 1;}
        } else {struct stat st;if(stat(file,&st)==0){put(2,"ed: cannot read file\n");return 1;}}
    }
    interactive=S(ISATTY,0,0,0)>0;
    if(interactive)put(1,"ed: line editor; h for help, a to append\n");
    char cmd[WIDTH];
	int n;
	for (;;) {
        if(interactive)put(1,"ed> ");
        n=getline(0,cmd);if(!n)break;
        if(n==-2){put(2,"?\n");continue;}
        if(n<0)break;
		if (cmd[n - 1] == '\n')
			cmd[--n] = 0;
		int r = command(cmd);
		if (r > 0)
			return 0;
		if (r < 0)
			put(2, interactive?"? invalid command or operation; h for help\n":"?\n");
	}
	return n < 0 || dirty;
}
