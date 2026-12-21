#include "u.h"
#include "../font/unicode.h"

#define NWIN 4
#define MAXROWS 128
#define LINEW 512
#define PATHW 192
#define UNDO_DEPTH 16
#define UNDO_BYTES 4096
#define SNARF_MAX 8192
#define CMD_MAX 2048
#define SCOL 256
#define SROW 80
#define PIPE_MAX 4096

enum { W_FILE, W_OUT };
enum { U_INS, U_DEL };

struct uop { int kind,row,col,len,off; };
struct win {
	int used,kind;
	char rows[MAXROWS][LINEW];
	ushort length[MAXROWS];
	int nrows;
	char name[PATHW],dir[PATHW],tag[64];
	int row,col,scroll;
	int hassel,sr,sc,er,ec;
	int tagsel,tags,tage;
	struct uop undo[UNDO_DEPTH],redo[UNDO_DEPTH];
	int undon,redon,undoff;
	char undodata[UNDO_BYTES];
	int modified;
	int outfd,pid;
};
struct cell { ushort cp; uchar attr; uchar skip; };

static struct win wins[NWIN];
static int nwins,active=-1;
static int rows=24,cols=80,sized;
static int pane_y[NWIN],pane_h[NWIN];
static char snarf[SNARF_MAX];
static int snarf_len;
static char selbuf[SNARF_MAX];
static char searchbuf[LINEW];
static char cwd[PATHW];
static const char *notice;
static struct cell screen[SROW][SCOL],shown[SROW][SCOL];
static int selwin=-1,seltag,selanchor,selmoved,seldrag,selarow,selacol,selx;
static int quit,redraw=1,fullredraw=1;
static int renaming;
static char renamebuf[PATHW];
static int renamelen,renamepos;
static uchar inbuf[1024];
static int inlen;
static int hitpos(struct win*q,int px,int py,int*orow,int*ocol);

static int clamp(int v,int lo,int hi){return v<lo?lo:v>hi?hi:v;}
static void copybytes(char*d,const char*s,int n){for(int i=0;i<n;i++)d[i]=s[i];}
static void copystr(char*d,int cap,const char*s){int n=0;while(s&&s[n]&&n<cap-1){d[n]=s[n];n++;}d[n]=0;}
static int fmtint(char*d,int v){
	if(v<0){d[0]='-';return 1+fmtint(d+1,-v);}
	char t[12];int n=0;
	do{t[n++]='0'+v%10;v/=10;}while(v);
	for(int i=0;i<n;i++)d[i]=t[n-1-i];
	return n;
}
static int path_join(char*out,int cap,const char*base,const char*name){
	if(!name||!*name||cap<2)return -1;
	int n=0;
	if(name[0]=='/'){
		while(name[n]){
			if(n>=cap-1)return -1;
			out[n]=name[n];n++;
		}
	}else{
		if(base&&base[0]){
			int b=0;
			while(base[b]){
				if(b>=cap-2)return -1;
				out[b]=base[b];b++;
			}
			if(b>0&&out[b-1]!='/'){
				if(b>=cap-1)return -1;
				out[b++]='/';
			}
			n=b;
		}else out[n++]='/';
		int k=0;
		while(name[k]){
			if(n>=cap-1)return -1;
			out[n++]=name[k++];
		}
	}
	out[n]=0;return 0;
}
static int dirname_of(const char*s,char*out,int cap){
	int n=len(s),at=-1;
	for(int i=0;i<n;i++)if(s[i]=='/')at=i;
	if(at<0){if(cap<2)return -1;out[0]='.';out[1]=0;return 0;}
	if(at==0){if(cap<2)return -1;out[0]='/';out[1]=0;return 0;}
	if(at>=cap)return -1;
	for(int i=0;i<at;i++)out[i]=s[i];
	out[at]=0;return 0;
}

static int utf8decode(const char*s,int n,int i,uint*cp){
	uchar c=(uchar)s[i];
	if(c<0x80){*cp=c;return 1;}
	int need;uint v;
	if((c&0xe0)==0xc0){need=2;v=c&0x1f;}
	else if((c&0xf0)==0xe0){need=3;v=c&0x0f;}
	else if((c&0xf8)==0xf0){need=4;v=c&0x07;}
	else{*cp=0xfffd;return 1;}
	for(int k=1;k<need;k++){
		if(i+k>=n||((uchar)s[i+k]&0xc0)!=0x80){*cp=0xfffd;return 1;}
		v=(v<<6)|((uchar)s[i+k]&0x3f);
	}
	*cp=v;return need;
}
static int cpwidth(uint cp){int w=mx_cpwidth((unsigned)cp);return w<1?1:w;}
static int utf8encode(uint cp,char*out){
	if(cp<0x80){out[0]=(char)cp;return 1;}
	if(cp<0x800){out[0]=(char)(0xc0|(cp>>6));out[1]=(char)(0x80|(cp&0x3f));return 2;}
	if(cp<0x10000){out[0]=(char)(0xe0|(cp>>12));out[1]=(char)(0x80|((cp>>6)&0x3f));out[2]=(char)(0x80|(cp&0x3f));return 3;}
	out[0]=(char)(0xf0|(cp>>18));out[1]=(char)(0x80|((cp>>12)&0x3f));out[2]=(char)(0x80|((cp>>6)&0x3f));out[3]=(char)(0x80|(cp&0x3f));return 4;
}
static int row_cells(const char*s,int n){
	int cells=0,i=0;
	while(i<n){
		if(s[i]=='\t'){cells+=8-cells%8;i++;continue;}
		uint cp;int used=utf8decode(s,n,i,&cp);
		cells+=cpwidth(cp);i+=used;
	}
	return cells;
}
static int row_cell_of_byte(const char*s,int n,int pos){
	if(pos<0)pos=0;
	if(pos>n)pos=n;
	int cells=0,i=0;
	while(i<pos){
		if(s[i]=='\t'){cells+=8-cells%8;i++;continue;}
		uint cp;int used=utf8decode(s,n,i,&cp);
		cells+=cpwidth(cp);i+=used;
	}
	return cells;
}
static int row_byte_at_cell(const char*s,int n,int cell){
	if(cell<0)cell=0;
	int cells=0,i=0;
	while(i<n){
		int w=1,used=1;
		if(s[i]=='\t'){w=8-cells%8;used=1;}
		else{uint cp;used=utf8decode(s,n,i,&cp);w=cpwidth(cp);if(used<1)used=1;}
		if(cell<cells+w)return i;
		cells+=w;i+=used;
	}
	return n;
}

static struct win *cur(void){return active>=0&&active<NWIN&&wins[active].used?wins+active:0;}
static void buildtag(struct win*q){
	const char*s=q->kind==W_FILE?"New Cut Paste Snarf Undo Redo Put Look Del":q->kind==W_OUT?"New Snarf Look Del":"New Cut Paste Snarf Undo Redo Put Look Del";
	int n=0;while(*s&&n<63)q->tag[n++]=*s++;q->tag[n]=0;
}
static const char *wname(struct win*q){return q->name[0]?q->name:"(new)";}
static int tagtext(struct win*q,char*buf,int cap){
	int n=0;
	for(int k=0;q->tag[k]&&n<cap-1;k++)buf[n++]=q->tag[k];
	const char*nm=wname(q);
	if(nm[0]&&n<cap-1){
		buf[n++]=' ';
		for(int k=0;nm[k]&&n<cap-1;k++)buf[n++]=nm[k];
	}
	buf[n]=0;return n;
}
static int tagcmds(struct win*q){return len(q->tag);}
static int allocwin(int kind){
	int i=0;
	for(;i<NWIN;i++)if(!wins[i].used)break;
	if(i==NWIN)return -1;
	struct win*q=wins+i;
	q->kind=kind;q->nrows=1;q->length[0]=0;
	q->row=q->col=q->scroll=0;
	q->hassel=q->sr=q->sc=q->er=q->ec=0;
	q->tagsel=q->tags=q->tage=0;
	q->undon=q->redon=q->undoff=0;
	q->modified=0;q->outfd=-1;q->pid=0;
	q->name[0]=q->dir[0]=0;
	buildtag(q);
	q->used=1;nwins++;active=i;
	return i;
}
static void closewin(int i){
	if(i<0||i>=NWIN||!wins[i].used)return;
	struct win*q=wins+i;
	if(q->outfd>=0){close(q->outfd);q->outfd=-1;}
	if(q->pid>0){S(JOBCTL,JOB_CLOSE,q->pid,0);int rc=0;wait(q->pid,&rc);q->pid=0;}
	q->used=0;nwins--;
	if(active==i){
		active=-1;
		for(int k=NWIN-1;k>=0;k--)if(wins[k].used){active=k;break;}
	}
	if(!nwins)quit=1;
	redraw=1;
}

static int chunks(struct win*q,int row);
static int visualrows(struct win*q);
static int bodyrows(struct win*q){
	int i=(int)(q-wins);
	if(i<0||i>=NWIN)return rows>2?rows-2:1;
	int h=pane_h[i]-1;
	return h<1?1:h;
}
static int maxscroll(struct win*q){int n=visualrows(q)-bodyrows(q);return n>0?n:0;}
static int chunks(struct win*q,int row){
	if(row<0||row>=q->nrows)return 1;
	char*lr=q->rows[row];int n=q->length[row];
	int total=row_cells(lr,n);
	if(row==q->row){
		int cc=row_cell_of_byte(lr,n,q->col);
		if(cc+1>total)total=cc+1;
	}
	return total?(total+cols-1)/cols:1;
}
static int visualrows(struct win*q){
	int n=0;for(int r=0;r<q->nrows;r++)n+=chunks(q,r);return n;
}
static int cursor_visual(struct win*q){
	int v=0;
	for(int r=0;r<q->row&&r<q->nrows;r++)v+=chunks(q,r);
	int cell=row_cell_of_byte(q->rows[q->row],q->length[q->row],q->col);
	return v+cell/cols;
}
static void clampcursor(struct win*q){
	if(q->nrows<1)q->nrows=1;
	q->row=clamp(q->row,0,q->nrows-1);
	q->col=clamp(q->col,0,q->length[q->row]);
}
static void ensurecursor(struct win*q){
	clampcursor(q);
	int nr=bodyrows(q);
	int total=visualrows(q),max=total>nr?total-nr:0;
	q->scroll=clamp(q->scroll,0,max);
	int vis=cursor_visual(q);
	if(vis<q->scroll)q->scroll=vis;
	else if(vis>=q->scroll+nr)q->scroll=vis-nr+1;
	q->scroll=clamp(q->scroll,0,max);
}
static void setpos(struct win*q,int row,int col){
	if(q->kind!=W_FILE)return;
	clampcursor(q);
	q->row=clamp(row,0,q->nrows-1);
	q->col=clamp(col,0,q->length[q->row]);
	q->hassel=0;q->tagsel=0;
	ensurecursor(q);
}

static int insert_ok(struct win*q,int row,int col,const char*data,int nlen){
	if(row<0||row>=q->nrows||col<0||col>q->length[row])return 0;
	int nl=0;
	for(int i=0;i<nlen;i++)if(data[i]=='\n')nl++;
	if(q->nrows+nl>MAXROWS)return 0;
	int suffix=q->length[row]-col,seg=0,idx=0;
	while(idx<nlen&&data[idx]!='\n'){seg++;idx++;}
	if(nl==0)return col+seg+suffix<LINEW;
	if(col+seg+suffix>=LINEW)return 0;
	while(idx<nlen){
		idx++;seg=0;while(idx<nlen&&data[idx]!='\n'){seg++;idx++;}
		int need=idx<nlen?seg:seg+suffix;
		if(need>=LINEW)return 0;
	}
	return 1;
}
static int apply_insert(struct win*q,int row,int col,const char*data,int nlen){
	if(!insert_ok(q,row,col,data,nlen))return 0;
	int pos=0;
	while(pos<nlen){
		int seg=pos;while(seg<nlen&&data[seg]!='\n')seg++;
		int nseg=seg-pos;
		if(nseg>0){
			int cur=q->length[row];char*lr=q->rows[row];
			for(int i=cur-1;i>=col;i--)lr[i+nseg]=lr[i];
			copybytes(lr+col,data+pos,nseg);
			q->length[row]=cur+nseg;col+=nseg;
		}
		pos=seg;
		if(pos<nlen&&data[pos]=='\n'){
			int cur=q->length[row];char*lr=q->rows[row];
			for(int r=q->nrows;r>row+1;r--){copybytes(q->rows[r],q->rows[r-1],q->length[r-1]);q->length[r]=q->length[r-1];}
			int suffix=cur-col;
			copybytes(q->rows[row+1],lr+col,suffix);
			q->length[row+1]=suffix;
			q->length[row]=col;
			q->nrows++;row++;col=0;pos++;
		}
	}
	return 1;
}
static int delete_ok(struct win*q,int row,int col,int nlen){
	if(row<0||row>=q->nrows||col<0||col>q->length[row])return 0;
	ushort lens[MAXROWS];int nrows=q->nrows;
	for(int i=0;i<nrows;i++)lens[i]=q->length[i];
	int r=row,c=col,l=nlen;
	while(l>0){
		if(r>=nrows)break;
		if(c>lens[r])c=lens[r];
		if(c<lens[r]){
			int n=lens[r]-c;if(n>l)n=l;
			lens[r]-=n;l-=n;
		}else if(r+1<nrows){
			if((int)lens[r]+lens[r+1]>=LINEW)return 0;
			lens[r]+=lens[r+1];
			for(int i=r+1;i+1<nrows;i++)lens[i]=lens[i+1];
			nrows--;l--;
		}else break;
	}
	return 1;
}
static int apply_delete(struct win*q,int row,int col,int nlen){
	if(!delete_ok(q,row,col,nlen))return 0;
	while(nlen>0){
		int cur=q->length[row];
		if(col<cur){
			int n=cur-col;if(n>nlen)n=nlen;
			char*lr=q->rows[row];
			for(int i=col;i<cur-n;i++)lr[i]=lr[i+n];
			q->length[row]=cur-n;nlen-=n;
		}else if(row+1<q->nrows){
			int n2=q->length[row+1];char*lr=q->rows[row];char*nr=q->rows[row+1];
			copybytes(lr+cur,nr,n2);q->length[row]=cur+n2;
			for(int r=row+1;r+1<q->nrows;r++){copybytes(q->rows[r],q->rows[r+1],q->length[r+1]);q->length[r]=q->length[r+1];}
			q->nrows--;nlen--;
		}else break;
	}
	return 1;
}
static int extract_range(struct win*q,int row,int col,int nlen,char*buf,int cap){
	int n=0,r=row,c=col,left=nlen;
	while(left>0&&r<q->nrows){
		int rl=q->length[r];
		if(c<rl){
			int take=rl-c;if(take>left)take=left;
			for(int i=0;i<take&&n<cap-1;i++)buf[n++]=q->rows[r][c+i];
			left-=take;c+=take;
		}else if(r+1<q->nrows){
			if(n<cap-1)buf[n++]='\n';
			left--;r++;c=0;
		}else break;
	}
	buf[n]=0;return n;
}
static void hist_clear(struct win*q){q->undon=q->redon=q->undoff=0;}
static void record_op(struct win*q,int kind,int row,int col,int nlen,const char*data){
	q->redon=0;
	if(nlen<0||nlen>UNDO_BYTES||q->undon>=UNDO_DEPTH||q->undoff+nlen>UNDO_BYTES){hist_clear(q);return;}
	copybytes(q->undodata+q->undoff,data,nlen);
	q->undo[q->undon++]=(struct uop){kind,row,col,nlen,q->undoff};
	q->undoff+=nlen;
}
static int edit_insert(struct win*q,int row,int col,const char*data,int nlen){
	if(nlen<=0)return 0;
	if(!apply_insert(q,row,col,data,nlen))return 0;
	record_op(q,U_INS,row,col,nlen,data);
	q->modified=1;
	return 1;
}
static int edit_delete(struct win*q,int row,int col,int nlen,const char*data){
	if(nlen<=0)return 0;
	if(!apply_delete(q,row,col,nlen))return 0;
	record_op(q,U_DEL,row,col,nlen,data);
	q->modified=1;
	return 1;
}
static void do_undo(struct win*q){
	if(q->kind!=W_FILE||!q->undon)return;
	struct uop op=q->undo[q->undon-1];
	const char*data=q->undodata+op.off;
	int ok=op.kind==U_INS?apply_delete(q,op.row,op.col,op.len):apply_insert(q,op.row,op.col,data,op.len);
	if(!ok){notice="cannot undo";return;}
	q->undon--;
	if(q->redon<UNDO_DEPTH)q->redo[q->redon++]=op;
	q->modified=1;
	setpos(q,op.row,op.col);
}
static void do_redo(struct win*q){
	if(q->kind!=W_FILE||!q->redon)return;
	struct uop op=q->redo[q->redon-1];
	const char*data=q->undodata+op.off;
	int ok=op.kind==U_INS?apply_insert(q,op.row,op.col,data,op.len):apply_delete(q,op.row,op.col,op.len);
	if(!ok){notice="cannot redo";return;}
	q->redon--;
	if(q->undon<UNDO_DEPTH)q->undo[q->undon++]=op;
	q->modified=1;
	setpos(q,op.row,op.col);
}

static int load_file_rows(struct win*q,const char*path){
	struct stat st;
	if(stat(path,&st)<0||st.type!=REG)return -1;
	int f=open(path,RD);
	if(f<0)return -1;
	q->nrows=1;q->length[0]=0;
	int row=0,col=0;
	char b[512];int n;
	while((n=read(f,b,sizeof(b)))>0){
		for(int k=0;k<n;k++){
			uchar c=(uchar)b[k];
			if(c=='\r')continue;
			if(c=='\n'){
				if(row+1>=MAXROWS){close(f);return -1;}
				row++;col=0;q->length[row]=0;
			}else{
				if(col>=LINEW-1){close(f);return -1;}
				q->rows[row][col++]=(char)c;q->length[row]=col;
			}
		}
	}
	close(f);
	if(n<0)return -1;
	q->nrows=row+1;
	return 0;
}
static int fail(const char*s){notice=s;redraw=1;return -1;}
static int newfile(const char*path,const char*base,int line){
	char full[PATHW];
	if(path_join(full,sizeof(full),base,path)<0)return fail("invalid path");
	for(int i=0;i<NWIN;i++)if(wins[i].used&&wins[i].kind==W_FILE&&eq(wins[i].name,full)){
		active=i;
		if(line>0){struct win*q=wins+i;q->row=clamp(line-1,0,q->nrows-1);q->col=0;q->hassel=q->tagsel=0;ensurecursor(q);}
		notice=0;return i;
	}
	struct stat st;
	if(stat(full,&st)<0||st.type!=REG)return fail("not a regular file");
	int i=allocwin(W_FILE);
	if(i<0)return fail("window limit");
	struct win*q=wins+i;
	copystr(q->name,sizeof(q->name),full);
	dirname_of(full,q->dir,sizeof(q->dir));
	if(load_file_rows(q,full)<0){q->used=0;nwins--;active=-1;for(int k=NWIN-1;k>=0;k--)if(wins[k].used){active=k;break;}return fail("cannot read file");}
	if(line>0){q->row=clamp(line-1,0,q->nrows-1);q->col=0;ensurecursor(q);}
	notice=0;return i;
}
static int openarg(const char*path){
	char full[PATHW];
	if(path_join(full,sizeof(full),cwd,path)<0)return fail("invalid path");
	struct stat st;
	if(stat(full,&st)==0)return newfile(full,0,0);
	for(int i=0;i<NWIN;i++)if(wins[i].used&&wins[i].kind==W_FILE&&eq(wins[i].name,full)){active=i;return i;}
	int i=allocwin(W_FILE);
	if(i<0)return fail("window limit");
	struct win*q=wins+i;
	copystr(q->name,sizeof(q->name),full);
	dirname_of(full,q->dir,sizeof(q->dir));
	q->nrows=1;q->length[0]=0;
	notice=0;return i;
}
static int newempty(void){	const char*base=(active>=0&&wins[active].used&&wins[active].dir[0])?wins[active].dir:cwd;
	char full[PATHW];full[0]=0;
	for(int k=0;k<100;k++){
		char cand[16];int n=0;
		cand[n++]='n';cand[n++]='e';cand[n++]='w';
		if(k>0){int v=k;char rev[8];int rn=0;while(v){rev[rn++]=(char)('0'+v%10);v/=10;}while(rn)cand[n++]=rev[--rn];}
		cand[n]=0;
		if(path_join(full,sizeof(full),base,cand)<0){full[0]=0;continue;}
		struct stat st={0};
		if(stat(full,&st)==0&&st.type!=0){full[0]=0;continue;}
		int used=0;
		for(int j=0;j<NWIN;j++)if(wins[j].used&&wins[j].kind==W_FILE&&eq(wins[j].name,full))used=1;
		if(!used)break;
		full[0]=0;
	}
	if(!full[0])return fail("no free name");
	int i=allocwin(W_FILE);
	if(i<0)return fail("window limit");
	struct win*q=wins+i;
	copystr(q->name,sizeof(q->name),full);
	dirname_of(full,q->dir,sizeof(q->dir));
	q->nrows=1;q->length[0]=0;
	notice=0;return i;
}
static int putfile(int i){
	struct win*q=wins+i;
	if(q->kind!=W_FILE)return 0;
	char path[PATHW];
	if(q->name[0]=='/')copystr(path,sizeof(path),q->name);
	else if(path_join(path,sizeof(path),q->dir,q->name)<0)return fail("invalid path");
	struct stat st;
	int exists=stat(path,&st)==0;
	if(exists&&(st.type!=REG||!(st.mode&0200)))return fail("cannot write file");
	char tmp[PATHW+16];int n=len(path),slash=-1,p=0;
	for(int k=0;k<n;k++)if(path[k]=='/')slash=k;
	if(slash>=0){if(slash+13>=(int)sizeof(tmp))return fail("path too long");for(int k=0;k<=slash;k++)tmp[p++]=path[k];}
	const char*pre=".apex-";
	for(int k=0;pre[k];k++)tmp[p++]=pre[k];
	uint pid=S(GETPID,0,0,0);
	for(int k=7;k>=0;k--)tmp[p++]="0123456789abcdef"[(pid>>(4*k))&15];
	tmp[p]=0;
	int f=open(tmp,WR|CREATE|EXCL);
	if(f<0)return fail("cannot create temp file");
	int rc=0;
	for(int r=0;r<q->nrows;r++){
		int l=q->length[r];
		if(l>0&&send(f,q->rows[r],l)<0){rc=-1;break;}
		if(r+1<q->nrows&&send(f,"\n",1)<0){rc=-1;break;}
	}
	if(close(f)<0)rc=-1;
	if(!rc&&S(CHMOD,tmp,exists?st.mode&0777:0644,0)==0&&S(RENAME,tmp,path,0)==0){q->modified=0;notice=0;return 1;}
	S(UNLINK,tmp,0,0);return fail("write failed");
}
static int wordchar(uchar c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='.'||c=='/'||c=='-'||c==':'||c=='+'||c=='~';}
static int word_at(struct win*q,int row,int col,char*buf,int cap){
	if(row<0||row>=q->nrows)return 0;
	char*lr=q->rows[row];int n=q->length[row];
	if(col<0||col>=n||!wordchar((uchar)lr[col])){buf[0]=0;return 0;}
	int s=col,e=col+1;
	while(s>0&&wordchar((uchar)lr[s-1]))s--;
	while(e<n&&wordchar((uchar)lr[e]))e++;
	int k=e-s;if(k>cap-1)k=cap-1;
	for(int j=0;j<k;j++)buf[j]=lr[s+j];
	buf[k]=0;return k;
}
static int prev_char_index(const char*s,int n,int pos){
	if(pos<=0)return 0;
	if(pos>n)pos=n;
	pos--;
	while(pos>0&&((uchar)s[pos]&0xc0)==0x80)pos--;
	return pos;
}
static int next_char_index(const char*s,int n,int pos){
	if(pos>=n)return n;
	if(pos<0)pos=0;
	pos++;
	while(pos<n&&((uchar)s[pos]&0xc0)==0x80)pos++;
	return pos;
}

static int body_extract(struct win*q,char*buf,int cap){
	int n=0;
	if(!q->hassel){buf[0]=0;return 0;}
	for(int r=q->sr;r<=q->er;r++){
		if(r<0||r>=q->nrows)continue;
		int l=q->length[r];
		int sc=r==q->sr?q->sc:0,ec=r==q->er?q->ec:l;
		if(sc<0)sc=0;
		if(sc>l)sc=l;
		if(ec<sc)ec=sc;
		if(ec>l)ec=l;
		if(r>q->sr&&n<cap-1)buf[n++]='\n';
		for(int k=sc;k<ec&&n<cap-1;k++)buf[n++]=q->rows[r][k];
	}
	buf[n]=0;return n;
}
static int body_selection_len(struct win*q){
	if(!q->hassel)return 0;
	int n=0;
	for(int r=q->sr;r<=q->er;r++){
		if(r<0||r>=q->nrows)continue;
		int l=q->length[r];
		int sc=r==q->sr?q->sc:0,ec=r==q->er?q->ec:l;
		if(sc<0)sc=0;
		if(sc>l)sc=l;
		if(ec<sc)ec=sc;
		if(ec>l)ec=l;
		if(r>q->sr)n++;
		n+=ec-sc;
	}
	return n;
}
static int tag_extract(struct win*q,char*buf,int cap){
	if(!q->tagsel){buf[0]=0;return 0;}
	char full[PATHW+80];int flen=tagtext(q,full,sizeof(full));
	int s=clamp(q->tags,0,flen),e=clamp(q->tage,0,flen);
	int n=0;for(int k=s;k<e&&n<cap-1;k++)buf[n++]=full[k];
	buf[n]=0;return n;
}
static int sel_extract(struct win*q,char*buf,int cap){
	if(q->hassel)return body_extract(q,buf,cap);
	return tag_extract(q,buf,cap);
}
static void snarf_selection(struct win*q){
	int n=sel_extract(q,snarf,sizeof(snarf));
	if(n>0)snarf_len=n;
}
static int delete_selection_edit(struct win*q){
	if(!q->hassel||q->kind!=W_FILE)return 0;
	int n=body_selection_len(q);
	if(n<=0)return 0;
	int row=q->sr,col=q->sc;
	body_extract(q,selbuf,sizeof(selbuf));
	if(!apply_delete(q,row,col,n)){notice="line too long";return 0;}
	record_op(q,U_DEL,row,col,n,selbuf);
	q->modified=1;setpos(q,row,col);
	return 1;
}
static void cut_selection(struct win*q){
	if(q->kind==W_FILE&&q->hassel){
		int n=body_selection_len(q);
		if(n<=0)return;
		int stored=body_extract(q,selbuf,sizeof(selbuf));
		int row=q->sr,col=q->sc;
		if(!apply_delete(q,row,col,n)){notice="line too long";return;}
		record_op(q,U_DEL,row,col,n,selbuf);
		q->modified=1;setpos(q,row,col);
		if(stored>0){copybytes(snarf,selbuf,stored);snarf_len=stored;}
		notice=0;return;
	}
	int n=sel_extract(q,selbuf,sizeof(selbuf));
	if(n<=0)return;
	copybytes(snarf,selbuf,n);snarf_len=n;
	q->hassel=0;q->tagsel=0;
	notice=0;
}
static void paste_clipboard(struct win*q){
	if(snarf_len<=0)return;
	if(q->kind==W_FILE){
		if(q->hassel&&!delete_selection_edit(q))return;
		int r=q->row,c=q->col;
		if(!edit_insert(q,r,c,snarf,snarf_len)){notice="cannot paste";return;}
		for(int k=0;k<snarf_len;k++){if(snarf[k]=='\n'){r++;c=0;}else c++;}
		setpos(q,r,c);
		notice=0;
	}
}
static int cmdeq(const char*s,int nlen,const char*cmd){
	int n=0;while(cmd[n])n++;
	if(nlen!=n)return 0;
	for(int k=0;k<nlen;k++)if(s[k]!=cmd[k])return 0;
	return 1;
}
static int do_look(struct win*q,const char*term,int tlen){
	if(tlen<=0||tlen>=LINEW)return 0;
	for(int k=0;k<tlen;k++)searchbuf[k]=term[k];
	searchbuf[tlen]=0;
	int maxr=q->nrows-1;
	if(maxr<0)return 0;
	int startr=q->row,startc=q->col,wraprow,wrapcol;
	if(startr<0)startr=0;
	if(startr>maxr)startr=maxr;
	int slen=q->length[startr];if(startc<0)startc=0;if(startc>slen)startc=slen;
	wraprow=startr;wrapcol=startc;
	if(q->hassel){
		startr=q->er;startc=q->ec;wraprow=q->sr;wrapcol=q->sc;
		if(startr<0)startr=0;
	if(startr>maxr)startr=maxr;
		slen=q->length[startr];if(startc<0)startc=0;if(startc>slen)startc=slen;
		if(wraprow<0)wraprow=0;
		if(wraprow>maxr)wraprow=maxr;
		int wl=q->length[wraprow];if(wrapcol<0)wrapcol=0;if(wrapcol>wl)wrapcol=wl;
	}
	int found=0,fr=0,fc=0;
	for(int pass=0;pass<2&&!found;pass++){
		int r0=pass==0?startr:0;
		int r1=pass==0?maxr:wraprow;
		int c0=pass==0?startc:0;
		int c1=pass==0?q->length[maxr]:wrapcol;
		if(r1<r0&&pass==0)continue;
		for(int r=r0;r<=r1&&!found;r++){
			int l=q->length[r];char*lr=q->rows[r];
			int from=r==r0?c0:0;
			int to=r==r1?c1:l;
			if(from<0)from=0;
			if(from>l)from=l;
			if(to>l)to=l;
			for(int p=from;p+tlen<=to;p++){
				int ok=1;
				for(int k=0;k<tlen;k++)if(lr[p+k]!=term[k]){ok=0;break;}
				if(ok){found=1;fr=r;fc=p;break;}
			}
		}
	}
	if(!found){notice="not found";return 0;}
	q->hassel=1;q->sr=fr;q->sc=fc;q->er=fr;q->ec=fc+tlen;q->tagsel=0;
	q->row=fr;q->col=fc;ensurecursor(q);
	notice=0;return 1;
}
static void look_context(struct win*q){
	char text[LINEW];int n=0;
	if(q->hassel)n=body_extract(q,text,sizeof(text));
	if(n<=0&&q->tagsel){n=tag_extract(q,text,sizeof(text));if(cmdeq(text,n,"Look"))n=0;}
	if(n<=0&&q->kind==W_FILE){int wc=q->col;if(wc>=q->length[q->row]&&wc>0)wc--;n=word_at(q,q->row,wc,text,sizeof(text));}
	if(n<=0&&searchbuf[0]){int k=0;while(searchbuf[k]&&k<LINEW-1){text[k]=searchbuf[k];k++;}text[k]=0;n=k;}
	if(n<=0&&snarf_len>0){n=snarf_len;if(n>LINEW-1)n=LINEW-1;for(int k=0;k<n;k++)text[k]=snarf[k];}
	if(n<=0){notice="no search text";return;}
	for(int k=0;k<n;k++)if(text[k]=='\n'){n=k;break;}
	if(n>0)do_look(q,text,n);
}
static int runbuiltin(struct win*q,const char*s,int nlen){
	int i=(int)(q-wins);
	if(cmdeq(s,nlen,"New")){newempty();return 1;}
	if(cmdeq(s,nlen,"Cut")){cut_selection(q);return 1;}
	if(cmdeq(s,nlen,"Paste")){paste_clipboard(q);return 1;}
	if(cmdeq(s,nlen,"Snarf")){snarf_selection(q);notice=0;return 1;}
	if(cmdeq(s,nlen,"Undo")){if(q->kind==W_FILE)do_undo(q);return 1;}
	if(cmdeq(s,nlen,"Redo")){if(q->kind==W_FILE)do_redo(q);return 1;}
	if(cmdeq(s,nlen,"Put")){if(q->kind==W_FILE)putfile(i);return 1;}
	if(cmdeq(s,nlen,"Look")){look_context(q);return 1;}
	if(cmdeq(s,nlen,"Del")){closewin(i);return 1;}
	return 0;
}
static void newoutrow(struct win*q){
	if(q->nrows<MAXROWS){q->nrows++;q->length[q->nrows-1]=0;return;}
	for(int r=0;r+1<MAXROWS;r++){copybytes(q->rows[r],q->rows[r+1],q->length[r+1]);q->length[r]=q->length[r+1];}
	q->length[MAXROWS-1]=0;
}
static void out_append(struct win*q,const char*s,int n){
	int row=q->nrows-1,col=q->length[row];
	for(int i=0;i<n;i++){
		uchar c=(uchar)s[i];
		if(c=='\r'){col=0;continue;}
		if(c=='\n'){newoutrow(q);row=q->nrows-1;col=0;continue;}
		if(c==8){if(col>0)col--;continue;}
		if(c=='\t'){
			do{q->rows[row][col++]=' ';}while(col%8&&col<LINEW-1);
			q->length[row]=col;continue;
		}
		if(c<32)continue;
		if(col>=LINEW-1){newoutrow(q);row=q->nrows-1;col=0;}
		q->rows[row][col++]=(char)c;
		if(col>q->length[row])q->length[row]=col;
	}
	q->row=row;q->col=col;
	q->scroll=visualrows(q);
	q->hassel=q->tagsel=0;
}
static void runcommand(struct win*q,const char*s,int nlen){
	if(nlen<=0||nlen>=CMD_MAX)return;
	char cmd[CMD_MAX];
	for(int k=0;k<nlen;k++)cmd[k]=s[k];
	cmd[nlen]=0;
	int p[2];
	if(S(PIPE,p,0,0)<0){notice="pipe failed";return;}
	int pid=fork();
	if(pid==0){
		close(p[0]);
		if(q->dir[0])S(CHDIR,q->dir,0,0);
		int null=open("/dev/null",RD);
		if(null>=0){dup(null,0);if(null>0)close(null);}
		dup(p[1],1);dup(p[1],2);
		for(int j=3;j<32;j++)close(j);
		char*args[]={"sh","-c",cmd,0};
		exec("/bin/sh",args,env);
		put(2,"apex: exec failed\n");exit(127);
	}
	close(p[1]);
	if(pid<0){close(p[0]);notice="fork failed";return;}
	int i=allocwin(W_OUT);
	if(i<0){close(p[0]);S(JOBCTL,JOB_CLOSE,pid,0);int rc=0;wait(pid,&rc);notice="window limit";return;}
	struct win*o=wins+i;
	int n=0;while(cmd[n]&&n<PATHW-1&&cmd[n]!='\n'){o->name[n]=cmd[n];n++;}
	o->name[n]=0;
	copystr(o->dir,sizeof(o->dir),q->dir);
	o->outfd=p[0];o->pid=pid;
	o->nrows=1;o->length[0]=0;
}
static void execute_text(struct win*q,const char*s,int nlen){
	int a=0,b=nlen;
	while(a<b&&(s[a]==' '||s[a]=='\t'||s[a]=='\n'||s[a]=='\r'))a++;
	while(b>a&&(s[b-1]==' '||s[b-1]=='\t'||s[b-1]=='\n'||s[b-1]=='\r'))b--;
	if(b<=a)return;
	if(runbuiltin(q,s+a,b-a))return;
	runcommand(q,s+a,b-a);
}

static int tagword_at(struct win*q,int px,char*buf,int cap,int*ws,int*we){
	char full[PATHW+80];int flen=tagtext(q,full,sizeof(full));
	*ws=*we=0;
	int ci=px;
	if(ci<0||ci>=flen||full[ci]==' '||full[ci]=='\t')return 0;
	int s=ci,e=ci+1;
	while(s>0&&full[s-1]!=' '&&full[s-1]!='\t')s--;
	while(e<flen&&full[e]!=' '&&full[e]!='\t')e++;
	*ws=s;*we=e;
	int n=e-s;if(n>cap-1)n=cap-1;
	for(int k=0;k<n;k++)buf[k]=full[s+k];
	buf[n]=0;return n;
}
static int tag_command_at(struct win*q,int px,char*buf,int cap){
	int ws,we;int n=tagword_at(q,px,buf,cap,&ws,&we);
	if(n<=0)return 0;
	if(ws>=tagcmds(q)){buf[0]=0;return 0;}
	return n;
}
static void execute_at(int i,int x,int y){
	struct win*q=wins+i;
	char text[CMD_MAX];int n=0;
	if(y==pane_y[i]){
		if(q->tagsel){
			int ci=clamp(x,0,PATHW+79);
			if(ci>=q->tags&&ci<q->tage)n=tag_extract(q,text,sizeof(text));
		}
		if(n<=0){
			char w[PATHW];int ws,we;
			n=tagword_at(q,x,w,sizeof(w),&ws,&we);
			if(n>0&&ws>=tagcmds(q))n=0;
			if(n>0)for(int k=0;k<n;k++)text[k]=w[k];
		}
	}else if(y>pane_y[i]){
		if(q->hassel)n=body_extract(q,text,sizeof(text));
		else{
			int row,col;
			if(!hitpos(q,x,y,&row,&col))return;
			n=word_at(q,row,col,text,sizeof(text));
		}
	}
	if(n>0)execute_text(q,text,n);
}
static int openword(struct win*q,int row,int col){
	char word[PATHW];
	if(word_at(q,row,col,word,sizeof(word))<=0)return 0;
	int n=len(word),line=0,colon=-1;
	for(int k=0;k<n;k++)if(word[k]==':')colon=k;
	if(colon>0&&colon<n-1){
		int ok=1,val=0;
		for(int k=colon+1;k<n;k++){if(word[k]<'0'||word[k]>'9'){ok=0;break;}if(val<100000)val=val*10+word[k]-'0';}
		if(ok){word[colon]=0;line=val;}
	}
	char path[PATHW];
	if(path_join(path,sizeof(path),q->dir,word)<0)return 0;
	struct stat st;
	if(stat(path,&st)<0||st.type!=REG)return 0;
	return newfile(path,0,line)>=0;
}
static int right_look(int i,int x,int y){
	struct win*q=wins+i;
	char text[CMD_MAX];int n=0;
	if(y==pane_y[i]){
		if(q->tagsel){
			int ci=clamp(x,0,PATHW+79);
			if(ci>=q->tags&&ci<q->tage)n=tag_extract(q,text,sizeof(text));
		}
		if(n<=0){
			char w[PATHW];int ws,we;
			n=tagword_at(q,x,w,sizeof(w),&ws,&we);
			if(n>0){
				struct stat st;char path[PATHW];
				if(path_join(path,sizeof(path),q->dir,w)==0&&stat(path,&st)==0&&st.type==REG)return newfile(path,0,0)>=0;
				for(int k=0;k<n;k++)text[k]=w[k];
			}
		}
	}else if(y>pane_y[i]){
		if(q->hassel)n=body_extract(q,text,sizeof(text));
		else{
			int row,col;
			int hit=hitpos(q,x,y,&row,&col);
			if(!hit)return 0;
			if(openword(q,row,col))return 1;
			n=word_at(q,row,col,text,sizeof(text));
		}
	}
	if(n<=0)return 0;
	for(int k=0;k<n;k++)if(text[k]=='\n'){n=k;break;}
	if(n<=0)return 0;
	do_look(q,text,n);return 1;
}

static int hitpos(struct win*q,int px,int py,int*orow,int*ocol){
	int i=(int)(q-wins);
	int nr=bodyrows(q);
	if(nr<=0){*orow=0;*ocol=0;return 0;}
	int total=visualrows(q),c=cols;
	int first=clamp(q->scroll,0,total>nr?total-nr:0);
	int yoff=py-(pane_y[i]+1);
	int vis=yoff>=0?yoff:0;
	int target=first+vis;
	if(target<0)target=0;
	if(target>=total){
		int row=q->nrows-1;
		*orow=row;*ocol=q->length[row];return 0;
	}
	int k=0;
	for(int row=0;row<q->nrows;row++){
		int ch=chunks(q,row);
		if(target<k+ch){
			int part=target-k;
			int cell=px<0?0:px;
			int cellpos=part*c+cell;
			int l=q->length[row];
			int totalcells=row_cells(q->rows[row],l);
			if(cellpos>totalcells)cellpos=totalcells;
			*orow=row;
			*ocol=row_byte_at_cell(q->rows[row],l,cellpos);
			return 1;
		}
		k+=ch;
	}
	*orow=q->nrows-1;*ocol=q->length[q->nrows-1];return 0;
}

static void start_tagsel(int i,int x){
	struct win*q=wins+i;
	char full[PATHW+80];int flen=tagtext(q,full,sizeof(full));
	int ci=clamp(x,0,flen);
	int ws=ci,we=ci;
	if(ci<flen&&full[ci]!=' '&&full[ci]!='\t'){
		ws=ci;we=ci+1;
		while(ws>0&&full[ws-1]!=' '&&full[ws-1]!='\t')ws--;
		while(we<flen&&full[we]!=' '&&full[we]!='\t')we++;
	}
	q->tagsel=1;q->tags=ws;q->tage=we;
	seltag=1;selwin=i;selanchor=ci;selmoved=0;seldrag=1;selx=x;
}
static void start_bodysel(int i,int x,int y){
	struct win*q=wins+i;
	q->tagsel=0;q->hassel=0;
	int row,col;hitpos(q,x,y,&row,&col);
	selwin=i;seltag=0;selarow=row;selacol=col;selanchor=0;selmoved=0;seldrag=1;selx=x;
	if(q->kind==W_FILE){q->row=row;q->col=col;ensurecursor(q);}
}
static void update_sel(int x,int y){
	if(selwin<0||selwin>=NWIN||!wins[selwin].used){seldrag=0;selwin=-1;return;}
	struct win*q=wins+selwin;
	selx=x;
	if(seltag){
		char full[PATHW+80];int flen=tagtext(q,full,sizeof(full));
		int ci=clamp(x,0,flen);
		if(ci!=selanchor)selmoved=1;
		if(selmoved){
			q->hassel=0;
			int a=selanchor,b=ci;
			if(b<a){q->tags=b;q->tage=a+1;}
			else{q->tags=a;q->tage=b;}
			if(q->tags>flen)q->tags=flen;
			if(q->tage>flen)q->tage=flen;
			if(q->tage<q->tags)q->tage=q->tags;
			if(q->tags==q->tage&&q->tags<flen)q->tage=q->tags+1;
		}
	}else{
		int row,col;hitpos(q,x,y,&row,&col);
		if(row!=selarow||col!=selacol)selmoved=1;
		if(!selmoved)q->hassel=0;
		else{
			if(row<selarow||(row==selarow&&col<selacol)){q->sr=row;q->sc=col;q->er=selarow;q->ec=selacol;}
			else{q->sr=selarow;q->sc=selacol;q->er=row;q->ec=col;}
			q->hassel=!(q->sr==q->er&&q->sc==q->ec);
		}
	}
}
static void finish_sel(int cancel){
	int wastag=seltag,moved=selmoved,wi=selwin,px=selx;
	char cmd[CMD_MAX];int n=0;
	if(wastag&&!moved&&!cancel&&wi>=0&&wi<NWIN&&wins[wi].used)n=tag_command_at(wins+wi,px,cmd,sizeof(cmd));
	if(wi>=0&&wi<NWIN&&wins[wi].used){
		struct win*q=wins+wi;
		if(cancel){q->hassel=0;q->tagsel=0;}
		else if(!wastag&&!moved)q->hassel=0;
		else if(wastag&&q->tags==q->tage)q->tagsel=0;
	}
	if(wastag&&wi>=0&&wi<NWIN&&wins[wi].used){
		if(n>0){wins[wi].tagsel=0;execute_text(wins+wi,cmd,n);}
	}
	seldrag=0;selwin=-1;seltag=0;
}

static void filekey(int i,uchar k){
	struct win*q=wins+i;
	if(q->kind!=W_FILE)return;
	if(k==KEY_PGUP||k==KEY_PGDN){
		int page=bodyrows(q)-1;if(page<1)page=1;
		int total=visualrows(q),nr=bodyrows(q),max=total>nr?total-nr:0;
		q->scroll=clamp(q->scroll+(k==KEY_PGUP?-page:page),0,max);
		return;
	}
	if(k==KEY_LEFT||k==2){
		q->hassel=0;q->tagsel=0;
		if(q->col>0)q->col=prev_char_index(q->rows[q->row],q->length[q->row],q->col);
		else if(q->row>0){q->row--;q->col=q->length[q->row];}
		ensurecursor(q);return;
	}
	if(k==KEY_RIGHT||k==6){
		q->hassel=0;q->tagsel=0;
		int l=q->length[q->row];
		if(q->col<l)q->col=next_char_index(q->rows[q->row],l,q->col);
		else if(q->row+1<q->nrows){q->row++;q->col=0;}
		ensurecursor(q);return;
	}
	if(k==KEY_UP||k==16){
		q->hassel=0;q->tagsel=0;
		if(q->row>0){
			int cell=row_cell_of_byte(q->rows[q->row],q->length[q->row],q->col);
			q->row--;
			q->col=row_byte_at_cell(q->rows[q->row],q->length[q->row],cell);
		}
		ensurecursor(q);return;
	}
	if(k==KEY_DOWN||k==14){
		q->hassel=0;q->tagsel=0;
		if(q->row+1<q->nrows){
			int cell=row_cell_of_byte(q->rows[q->row],q->length[q->row],q->col);
			q->row++;
			q->col=row_byte_at_cell(q->rows[q->row],q->length[q->row],cell);
		}
		ensurecursor(q);return;
	}
	if(k==KEY_HOME||k==1){q->hassel=0;q->tagsel=0;q->col=0;ensurecursor(q);return;}
	if(k==KEY_END||k==5){q->hassel=0;q->tagsel=0;q->col=q->length[q->row];ensurecursor(q);return;}
	if(k==3){snarf_selection(q);return;}
	if(k==24){cut_selection(q);return;}
	if(k==22){paste_clipboard(q);return;}
	if(k==19){putfile(i);return;}
	if(k==26){do_undo(q);return;}
	if(k==25){do_redo(q);return;}
	if(k==8||k==127||k==KEY_DEL){
		q->tagsel=0;
		if(q->hassel){delete_selection_edit(q);return;}
		if(k==KEY_DEL){
			int l=q->length[q->row];
			if(q->col<l){
				int p=next_char_index(q->rows[q->row],l,q->col);
				int n=p-q->col;char data[8];
				extract_range(q,q->row,q->col,n,data,sizeof(data));
				if(edit_delete(q,q->row,q->col,n,data)){q->col=clamp(q->col,0,q->length[q->row]);ensurecursor(q);}
				else notice="cannot delete";
			}else if(q->row+1<q->nrows){
				if(edit_delete(q,q->row,q->col,1,"\n"))ensurecursor(q);
				else notice="cannot delete";
			}
		}else{
			if(q->col>0){
				int l=q->length[q->row];
				int p=prev_char_index(q->rows[q->row],l,q->col);
				int n=q->col-p;char data[8];
				extract_range(q,q->row,p,n,data,sizeof(data));
				if(edit_delete(q,q->row,p,n,data)){q->col=p;ensurecursor(q);}
				else notice="cannot delete";
			}else if(q->row>0){
				int prow=q->row-1;int pl=q->length[prow];
				if(edit_delete(q,prow,pl,1,"\n")){q->row=prow;q->col=pl;ensurecursor(q);}
				else notice="cannot delete";
			}
		}
		return;
	}
	if(k==11){
		q->tagsel=0;
		if(q->hassel){delete_selection_edit(q);return;}
		int l=q->length[q->row];
		if(q->col<l){
			int n=l-q->col;
			extract_range(q,q->row,q->col,n,selbuf,sizeof(selbuf));
			if(edit_delete(q,q->row,q->col,n,selbuf))ensurecursor(q);else notice="cannot delete";
		}else if(q->row+1<q->nrows){
			if(edit_delete(q,q->row,q->col,1,"\n"))ensurecursor(q);else notice="cannot delete";
		}
		return;
	}
	if(k==21){
		q->tagsel=0;
		if(q->hassel){delete_selection_edit(q);return;}
		if(q->col>0){
			int n=q->col;
			extract_range(q,q->row,0,n,selbuf,sizeof(selbuf));
			if(edit_delete(q,q->row,0,n,selbuf)){q->col=0;ensurecursor(q);}else notice="cannot delete";
		}
		return;
	}
	if(k==23){
		q->tagsel=0;
		if(q->hassel){delete_selection_edit(q);return;}
		int start=q->col;char*lr=q->rows[q->row];
		while(start>0&&(lr[start-1]==' '||lr[start-1]=='\t'))start--;
		while(start>0&&lr[start-1]!=' '&&lr[start-1]!='\t')start--;
		if(start<q->col){
			int n=q->col-start;
			extract_range(q,q->row,start,n,selbuf,sizeof(selbuf));
			if(edit_delete(q,q->row,start,n,selbuf)){q->col=start;ensurecursor(q);}else notice="cannot delete";
		}
		return;
	}
	if(k=='\n'||k=='\r'){
		if(q->hassel&&!delete_selection_edit(q))return;
		if(edit_insert(q,q->row,q->col,"\n",1))setpos(q,q->row+1,0);
		else notice="buffer full";
		return;
	}
	if(k=='\t'){
		if(q->hassel&&!delete_selection_edit(q))return;
		if(edit_insert(q,q->row,q->col,"\t",1))setpos(q,q->row,q->col+1);
		else notice="line too long";
		return;
	}
	if(k>=32&&k<127){
		if(q->hassel&&!delete_selection_edit(q))return;
		char ch=(char)k;
		if(edit_insert(q,q->row,q->col,&ch,1))setpos(q,q->row,q->col+1);
		else notice="line too long";
	}
}
static void intext(const char*s,int n){
	if(renaming){
		if(renamelen+n>=PATHW)return;
		for(int i=renamelen;i>renamepos;i--)renamebuf[i+n-1]=renamebuf[i-1];
		for(int i=0;i<n;i++)renamebuf[renamepos+i]=s[i];
		renamelen+=n;renamepos+=n;renamebuf[renamelen]=0;
		return;
	}
	struct win*q=cur();
	if(!q||q->kind!=W_FILE)return;
	if(q->hassel&&!delete_selection_edit(q))return;
	int r=q->row,c=q->col;
	if(!edit_insert(q,r,c,s,n)){notice="line too long";return;}
	for(int k=0;k<n;k++){if(s[k]=='\n'){r++;c=0;}else c++;}
	setpos(q,r,c);
}
static void rename_start(void){
	struct win*q=cur();
	if(!q||q->kind!=W_FILE)return;
	copystr(renamebuf,sizeof(renamebuf),q->name);
	renamelen=len(renamebuf);renamepos=renamelen;renaming=1;
}
static void rename_apply(void){
	struct win*q=cur();
	if(q&&q->kind==W_FILE&&renamelen>0){
		char full[PATHW];
		if(path_join(full,sizeof(full),q->dir,renamebuf)<0)notice="invalid path";
		else{
			int clash=0;
			for(int i=0;i<NWIN;i++)
				if(i!=active&&wins[i].used&&wins[i].kind==W_FILE&&eq(wins[i].name,full))clash=1;
			struct stat st;
			if(clash)notice="name already open";
			else if(stat(full,&st)==0&&st.type==DIR)notice="is a directory";
			else{
				copystr(q->name,sizeof(q->name),full);
				dirname_of(full,q->dir,sizeof(q->dir));
				notice=0;
			}
		}
	}
	renaming=0;
}
static void rename_key(int k){
	if(k==27){renaming=0;return;}
	if(k=='\n'||k=='\r'){rename_apply();return;}
	if(k==8||k==127){
		if(renamepos>0){
			for(int i=renamepos-1;i<renamelen-1;i++)renamebuf[i]=renamebuf[i+1];
			renamelen--;renamepos--;renamebuf[renamelen]=0;
		}
		return;
	}
	if(k==KEY_LEFT){if(renamepos>0)renamepos--;return;}
	if(k==KEY_RIGHT){if(renamepos<renamelen)renamepos++;return;}
	if(k==KEY_HOME){renamepos=0;return;}
	if(k==KEY_END){renamepos=renamelen;return;}
	if(k>=32&&k<127&&renamelen<PATHW-1){
		for(int i=renamelen;i>renamepos;i--)renamebuf[i]=renamebuf[i-1];
		renamebuf[renamepos++]=(char)k;renamelen++;renamebuf[renamelen]=0;
	}
}
static const char *helptext=
	"apex keys\n"
	"\n"
	"left click   place the cursor; drag to select\n"
	"middle click run the selection, tag command or word\n"
	"right click  open file:line or search for the word\n"
	"wheel        scroll the pane\n"
	"\n"
	"ctrl-c snarf   ctrl-x cut     ctrl-v paste\n"
	"ctrl-s put     ctrl-z undo    ctrl-y redo\n"
	"ctrl-k kill line  ctrl-u kill to start  ctrl-w kill word\n"
	"ctrl-r rename  ctrl-g help  ctrl-q quit\n"
	"arrows move, home/end jump, backspace/delete remove\n"
	"\n"
	"tag commands: New Cut Paste Snarf Undo Redo Put Look Del\n"
	"output panes: New Snarf Look Del\n"
	"\n"
	"a word like file:12 opens at that line\n"
	"the full manual is man apex\n";
static void helpwindow(void){
	char base[PATHW];base[0]=0;
	if(active>=0&&wins[active].used&&wins[active].dir[0])copystr(base,sizeof(base),wins[active].dir);
	else copystr(base,sizeof(base),cwd);
	int i=allocwin(W_OUT);
	if(i<0){notice="window limit";return;}
	struct win*q=wins+i;
	copystr(q->name,sizeof(q->name),"apex help");
	copystr(q->dir,sizeof(q->dir),base);
	out_append(q,helptext,len(helptext));
}

static void gclear(void){
	for(int y=0;y<rows;y++)for(int x=0;x<cols;x++)screen[y][x]=(struct cell){' ',0,0};
}
static void gput(int y,int x,uint cp,int attr,int w){
	if(y<0||y>=rows||x<0||x>=cols)return;
	if(cp>0xffff)cp=0xfffd;
	screen[y][x]=(struct cell){(ushort)cp,(uchar)attr,0};
	for(int k=1;k<w&&x+k<cols;k++)screen[y][x+k]=(struct cell){0,(uchar)attr,1};
}
static void gs(int y,int x,const char*s,int attr,int maxx){
	int i=0,n=len(s);
	while(i<n&&x<maxx){
		uint cp;int used=utf8decode(s,n,i,&cp);int w=cpwidth(cp);
		gput(y,x,cp,attr,w);
		x+=w;i+=used;
	}
}
static void drawtag(struct win*q,int y,int isactive,int maxx){
	char full[PATHW+80];int n=tagtext(q,full,sizeof(full));
	for(int k=0;k<n&&k<maxx;k++){
		int sel=q->tagsel&&k>=q->tags&&k<q->tage;
		int attr=isactive?!sel:sel;
		gput(y,k,(uchar)full[k],attr,1);
	}
}
static void drawchunk(struct win*q,int row,int part,int y,int maxx){
	int l=q->length[row];char*lr=q->rows[row];
	int start=part*maxx,end=start+maxx;
	int sels=-1,sele=-1;
	if(q->hassel&&row>=q->sr&&row<=q->er){
		int a=row==q->sr?q->sc:0,b=row==q->er?q->ec:l;
		if(a<0)a=0;
		if(a>l)a=l;
		if(b<a)b=a;
		if(b>l)b=l;
		int ca=row_cell_of_byte(lr,l,a),cb=row_cell_of_byte(lr,l,b);
		if(cb>ca){sels=ca;sele=cb;}
	}
	int cell=0,i=0;
	while(i<l){
		uint cp=0;int w=1,used=1;
		if(lr[i]=='\t'){w=8-cell%8;used=1;cp=' ';}
		else{used=utf8decode(lr,l,i,&cp);w=cpwidth(cp);if(used<1)used=1;}
		int inv=sels>=0&&cell>=sels&&cell<sele;
		if(cell+w>start&&cell<end){
			int dc=cell<start?start:cell;
			int dw=w-(dc-cell);
			if(dc+dw>end)dw=end-dc;
			if(dw>0){
				if(lr[i]=='\t')for(int k=0;k<dw;k++)gput(y,dc+k,' ',inv,1);
				else if(dw==w)gput(y,dc,cp,inv,w);
				else for(int k=0;k<dw;k++)gput(y,dc+k,' ',inv,1);
			}
		}
		cell+=w;i+=used;
	}
}
static void drawbody(struct win*q,int y0,int nrows){
	int total=visualrows(q);
	if(nrows<1)return;
	int first=clamp(q->scroll,0,total>nrows?total-nrows:0);
	int k=0;
	for(int row=0;row<q->nrows;row++){
		int ch=chunks(q,row);
		if(k+ch<=first){k+=ch;continue;}
		for(int part=0;part<ch;part++,k++){
			if(k<first)continue;
			if(k>=first+nrows)return;
			drawchunk(q,row,part,y0+(k-first),cols);
		}
	}
}
static void drawstatus(int y){
	for(int x=0;x<cols;x++)gput(y,x,' ',1,1);
	const char*msg=notice;
	char buf[PATHW+80];
	if(renaming){
		int n=0;const char*p="rename: ";
		while(*p&&n<(int)sizeof(buf)-1)buf[n++]=*p++;
		for(int k=0;k<renamelen&&n<(int)sizeof(buf)-1;k++)buf[n++]=renamebuf[k];
		buf[n]=0;msg=buf;
	}
	if(!msg){
		struct win*q=cur();
		if(q){
			int n=0;const char*p=q->name;while(*p&&n<PATHW-1)buf[n++]=*p++;
			if(n<(int)sizeof(buf)-1)buf[n++]=' ';
			n+=fmtint(buf+n,q->row+1);
			buf[n++]=':';
			n+=fmtint(buf+n,q->col+1);
			if(q->modified){const char*m=" *";while(*m&&n<(int)sizeof(buf)-1)buf[n++]=*m++;}
			buf[n]=0;msg=buf;
		}else msg="apex";
	}
	gs(y,0,msg,1,cols);
}
static void layout(void){
	int avail=rows-1;if(avail<1)avail=1;
	int n=0;for(int i=0;i<NWIN;i++)if(wins[i].used)n++;
	int y=0,left=n;
	for(int i=0;i<NWIN;i++){
		pane_y[i]=pane_h[i]=0;
		if(!wins[i].used)continue;
		int h=left>1?avail/left:avail-y;
		if(h<2)h=2;
		if(y+h>avail)h=avail-y;
		if(h<0)h=0;
		pane_y[i]=y;pane_h[i]=h;y+=h;left--;
	}
}
static void render(void){
	gclear();
	layout();
	for(int i=0;i<NWIN;i++){
		if(!wins[i].used)continue;
		struct win*q=wins+i;
		int y=pane_y[i],h=pane_h[i];
		if(h<1)continue;
		drawtag(q,y,i==active,cols);
		if(h>1)drawbody(q,y+1,h-1);
	}
	drawstatus(rows-1);
}
static char obuf[8192];
static int olen;
static void oflush(void){
	int off=0;
	while(off<olen){
		int n=olen-off;if(n>PIPE_MAX)n=PIPE_MAX;
		int w=write(1,obuf+off,n);
		if(w<=0)break;
		off+=w;
	}
	olen=0;
}
static void oputc(int c){
	if(olen==(int)sizeof(obuf))oflush();
	obuf[olen++]=(char)c;
}
static void oput(const char*s){while(*s)oputc(*s++);}
static void onum(int v){char t[12];int n=fmtint(t,v);for(int i=0;i<n;i++)oputc(t[i]);}
static int cursorpos(int*cy,int*cx){
	if(renaming){
		*cy=rows-1;
		*cx=clamp(8+renamepos,0,cols-1);
		return 1;
	}
	struct win*q=cur();
	if(!q)return 0;
	int i=(int)(q-wins);
	int nr=bodyrows(q);
	int total=visualrows(q);
	int first=clamp(q->scroll,0,total>nr?total-nr:0);
	int vis=cursor_visual(q);
	int y=pane_y[i]+1+vis-first;
	if(y<pane_y[i]+1)y=pane_y[i]+1;
	if(y>=pane_y[i]+pane_h[i])y=pane_y[i]+pane_h[i]-1;
	q->row=clamp(q->row,0,q->nrows-1);
	q->col=clamp(q->col,0,q->length[q->row]);
	int cell=row_cell_of_byte(q->rows[q->row],q->length[q->row],q->col);
	*cy=y;*cx=cell%cols;
	return 1;
}
static void present(void){
	for(int y=0;y<rows;y++){
		int diff=fullredraw,last=-1;
		for(int x=0;x<cols;x++){
			struct cell*c=&screen[y][x];
			if(c->cp!=shown[y][x].cp||c->attr!=shown[y][x].attr||c->skip!=shown[y][x].skip)diff=1;
			if(c->cp!=' '&&c->cp!=0)last=x;
		}
		if(!diff)continue;
		oput("\033[");onum(y+1);oputc(';');onum(1);oputc('H');
		int attr=-1;
		for(int x=0;x<=last;x++){
			struct cell*c=&screen[y][x];
			if(c->skip)continue;
			if(c->attr!=attr){oput(c->attr?"\033[7m":"\033[27m");attr=c->attr;}
			char u[4];int n=utf8encode(c->cp,u);
			for(int k=0;k<n;k++)oputc(u[k]);
		}
		oput("\033[K");
		for(int x=0;x<cols;x++)shown[y][x]=screen[y][x];
	}
	int cy,cx;
	if(cursorpos(&cy,&cx)){oput("\033[");onum(cy+1);oputc(';');onum(cx+1);oputc('H');}
	oflush();
	fullredraw=0;
}

static void filekey(int i,uchar k);
static void insize(int r,int c){
	if(r<2)r=2;
	if(c<8)c=8;
	if(r>SROW)r=SROW;
	if(c>SCOL)c=SCOL;
	rows=r;cols=c;sized=1;redraw=1;fullredraw=1;
}
static void inmouse(int b,int x,int y,int release){
	int i=-1;
	for(int k=0;k<NWIN;k++)if(wins[k].used&&y>=pane_y[k]&&y<pane_y[k]+pane_h[k]){i=k;break;}
	if(i<0)return;
	active=i;
	if(b&64){
		int n=bodyrows(wins+i);
		int max=visualrows(wins+i)-n;if(max<0)max=0;
		wins[i].scroll=clamp(wins[i].scroll+((b&1)?3:-3),0,max);
		return;
	}
	int btn=b&3;
	if(b&32){
		if(seldrag&&!release)update_sel(x,y);
		return;
	}
	if(!release){
		if(btn==0){
			if(y==pane_y[i])start_tagsel(i,x);
			else if(y>pane_y[i])start_bodysel(i,x,y);
		}else if(btn==1)execute_at(i,x,y);
		else if(btn==2)right_look(i,x,y);
	}else{
		if(btn==0&&seldrag)finish_sel(0);
	}
}
static void inkey(int k){
	struct win*q=cur();
	if(renaming){rename_key(k);return;}
	if(!q)return;
	if(k==17){
		int mod=0;
		for(int i=0;i<NWIN;i++)if(wins[i].used&&wins[i].kind==W_FILE&&wins[i].modified)mod=1;
		if(mod)notice="modified buffers";
		else quit=1;
		return;
	}
	if(k==18){rename_start();return;}
	if(k==7){helpwindow();return;}
	if(q->kind==W_FILE){filekey(active,(uchar)k);return;}
	if(k==KEY_PGUP)q->scroll=clamp(q->scroll-bodyrows(q),0,maxscroll(q));
	else if(k==KEY_PGDN)q->scroll=clamp(q->scroll+bodyrows(q),0,maxscroll(q));
	else if(k==KEY_UP)q->scroll=clamp(q->scroll-1,0,maxscroll(q));
	else if(k==KEY_DOWN)q->scroll=clamp(q->scroll+1,0,maxscroll(q));
}
static int parsenum(const uchar*p,int n,int*at){
	int v=0;
	while(*at<n&&p[*at]>='0'&&p[*at]<='9'){v=v*10+p[*at]-'0';(*at)++;}
	return v;
}
static void csi(const uchar*p,int n,uchar final){
	if(n>0&&p[0]=='<'){
		int at=1;
		int b=parsenum(p,n,&at);
		if(at<n&&p[at]==';')at++;
		int x=parsenum(p,n,&at);
		if(at<n&&p[at]==';')at++;
		int y=parsenum(p,n,&at);
		if(final=='M'||final=='m')inmouse(b,x-1,y-1,final=='m');
		return;
	}
	int nums[4],nn=0,at=0;
	while(at<n&&nn<4){
		nums[nn++]=parsenum(p,n,&at);
		if(at<n&&p[at]==';')at++;
		else break;
	}
	if(final=='t'&&nn>=3&&nums[0]==8){insize(nums[1],nums[2]);return;}
	if(final=='A')inkey(KEY_UP);
	else if(final=='B')inkey(KEY_DOWN);
	else if(final=='C')inkey(KEY_RIGHT);
	else if(final=='D')inkey(KEY_LEFT);
	else if(final=='H')inkey(KEY_HOME);
	else if(final=='F')inkey(KEY_END);
}
static void feed(const uchar*data,int n){
	if(n>(int)sizeof(inbuf)-inlen)n=sizeof(inbuf)-inlen;
	for(int k=0;k<n;k++)inbuf[inlen++]=data[k];
	int i=0;
	while(i<inlen){
		uchar c=inbuf[i];
		if(c==27){
			if(i+1>=inlen)break;
			if(inbuf[i+1]!='['){i++;continue;}
			int j=i+2;
			while(j<inlen&&!(inbuf[j]>=0x40&&inbuf[j]<=0x7e))j++;
			if(j>=inlen)break;
			csi(inbuf+i+2,j-(i+2),inbuf[j]);
			i=j+1;
			continue;
		}
		if(c>=0xc0){
			int need=(c&0xe0)==0xc0?2:(c&0xf0)==0xe0?3:(c&0xf8)==0xf0?4:1;
			if(need==1){i++;continue;}
			if(i+need>inlen)break;
			int ok=1;
			for(int k=1;k<need;k++)if((inbuf[i+k]&0xc0)!=0x80)ok=0;
			if(ok){intext((char*)inbuf+i,need);i+=need;}
			else i++;
			continue;
		}
		i++;
		inkey(c);
	}
	int left=inlen-i;
	for(int k=0;k<left;k++)inbuf[k]=inbuf[i+k];
	inlen=left;
	redraw=1;
}

int main(int ac,char**av){
	if(S(GETCWD,cwd,sizeof(cwd),0)<0){cwd[0]='/';cwd[1]=0;}
	int givensize=0;
	for(int i=1;i<ac;i++){
		if(eq(av[i],"-g")&&i+1<ac){
			char*s=av[++i];int r=0,c=0;
			while(*s>='0'&&*s<='9')r=r*10+*s++-'0';
			if(*s=='x'||*s=='X')s++;
			while(*s>='0'&&*s<='9')c=c*10+*s++-'0';
			if(r>0&&c>0){insize(r,c);givensize=1;}
		}else openarg(av[i]);
	}
	if(!nwins)newempty();
	layout();
	oput("\033[?9001h\033[?1000h\033[?1006h");
	if(!givensize)oput("\033[18t");
	oflush();
	if(!givensize){
		for(int t=0;t<100&&!sized;t++){
			if(S(READY,0,RD,0)>0){
				char b[128];int n=read(0,b,sizeof(b));
				if(n>0)feed((uchar*)b,n);
			}else S(SLEEP,1,0,0);
		}
	}
	while(!quit){
		int did=0;
		if(S(READY,0,RD,0)>0){
			char b[256];int n=read(0,b,sizeof(b));
			if(n<=0)break;
			feed((uchar*)b,n);did=1;
		}
		for(int i=0;i<NWIN;i++){
			struct win*q=wins+i;
			if(!q->used||q->outfd<0)continue;
			if(S(READY,q->outfd,RD,0)>0){
				char b[512];int n=read(q->outfd,b,sizeof(b));
				if(n<=0){
					close(q->outfd);q->outfd=-1;
					if(q->pid>0){int rc=0;wait(q->pid,&rc);q->pid=0;}
				}else out_append(q,b,n);
				did=1;redraw=1;
			}
		}
		if(redraw){render();present();redraw=0;}
		if(!did&&!quit)S(SLEEP,1,0,0);
	}
	oput("\033[27m\033[?1006l\033[?1000l\033[?9001l\033[");onum(rows);oput(";1H\n");
	oflush();
	for(int i=0;i<NWIN;i++)if(wins[i].used)closewin(i);
	return 0;
}
