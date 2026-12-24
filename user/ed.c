#include "u.h"
static char **lines, *input, file[192];
static int count, room, inputroom, current, dirty, interactive;
static int getline(void)
{
	int n = 0, m, bad = 0;
	char c = 0;
	while (c != '\n' && (m = read(0, &c, 1)) == 1) {
        if(interactive&&c!='\n'&&c!='\t'&&((uchar)c<32||(uchar)c>=127))continue;
		if (reserve(&input, &inputroom, n + 2, 1) < 0)
			return -1;
		if (!c) bad = 1;
		else input[n++] = c;
	}
	if (!n)
		return m < 0 ? -1 : 0;
	input[n] = 0;
	return bad ? -2 : n;
}

static int insert(int at, char **from, int n)
{
	if (reserve(&lines, &room, count + n, sizeof(*lines)) < 0)
		return -1;
	for (int i = count - 1; i >= at; i--)
		lines[i + n] = lines[i];
	copybytes(lines + at, from, n * sizeof(*lines));
	count += n;
	current = at + n;
	return 0;
}

static void delete(int at, int n)
{
	for (int i = at; i < at + n; i++)
		free(lines[i]);
	for (int i = at; i + n < count; i++)
		lines[i] = lines[i + n];
	count -= n;
}

static int load(void)
{
	int size;
	char *text = readfile(file, &size), *end = text + size;
	if (!text)
		return -1;
	for (char *s = text; s < end;) {
		char *line, *e = s;
		while (e < end && *e && *e++ != '\n') ;
		if (e < end && !*e)
			return -1;
		if (!(line = malloc(e - s + 1)))
			return -1;
		copybytes(line, s, e - s);
		line[e - s] = 0;
		if (insert(count, &line, 1) < 0)
			return -1;
		s = e;
	}
	free(text);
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
		if (n > 100000000)
			return -2;
		n = n * 10 + *p++ - '0';
	}
	*s = p;
	return n;
}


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
		copystr(file, sizeof(file), name);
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
        int n,total=0,error=0,cap=0;char**fresh=0,*line;
        if(interactive)put(1,"input (end with .)\n");
        while((n=getline())!=0&&n!=-1){
            if(n==-2)error=1;
            if(eq(input,".\n")||eq(input,"."))break;
            if(error)continue;
            if(reserve(&fresh,&cap,total+1,sizeof(*fresh))<0||!(line=duplicate(input)))error=1;
            else fresh[total++]=line;
        }
        if(error||n==-1||reserve(&lines,&room,count+total,sizeof(*lines))<0){
            while(total)free(fresh[--total]);
            free(fresh);return -1;
        }
        delete(at,remove);
        insert(at,fresh,total);
        free(fresh);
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
		delete(first - 1, last - first + 1);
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
		copystr(file, sizeof(file), av[1]);
		struct stat st;
		if (stat(file, &st) == 0 && load() < 0) {
			put(2, "ed: cannot read file\n");
			return 1;
		}
	}
    interactive=S(ISATTY,0,0,0)>0;
    if(interactive)put(1,"ed: line editor; h for help, a to append\n");
	int n;
	for (;;) {
        if(interactive)put(1,"ed> ");
        n=getline();if(!n)break;
        if(n==-2){put(2,"?\n");continue;}
        if(n<0)break;
		if (input[n - 1] == '\n')
			input[--n] = 0;
		int r = command(input);
		if (r > 0)
			return 0;
		if (r < 0)
			put(2, interactive?"? invalid command or operation; h for help\n":"?\n");
	}
	return n < 0 || dirty;
}
