/* Resolve an HTTP Location into a separate output buffer. */
static int urlappend(char **out,char *end,const char *first,const char *last)
{
    if(last-first>end-*out)return -1;
    while(first<last)*(*out)++=*first++;
    return 0;
}
static int httpredirect(char *dst,int cap,const char *base,const char *ref)
{
    const char *scheme=base,*authority,*path,*query,*fragment,*p,*stop;
    char *out=dst,*end=dst+cap-1;
    for(p=ref;*p&&*p!='#';p++)if((unsigned char)*p<=32||(unsigned char)*p>=127)return -1;
    fragment=p;
    for(p=ref;p<fragment&&*p!='/'&&*p!='?'&&*p!=':';p++);
    if(p<fragment&&*p==':'){
        if(p+1==fragment||p[1]!='/'||p+2==fragment||p[2]!='/')return -1;
        scheme=ref;ref=p+1;
    }
    for(p=scheme;*p&&*p!=':';p++);
    if(!*p||urlappend(&out,end,scheme,p+1))return -1;
    authority=(fragment-ref>=2&&ref[0]=='/'&&ref[1]=='/')?ref: p+1;
    p=authority+2;
    while(*p&&*p!='/'&&*p!='?'&&*p!='#')p++;
    if(p==authority+2||urlappend(&out,end,authority,p))return -1;
    path=p;
    while(*p&&*p!='?'&&*p!='#')p++;
    query=p;
    if(authority==ref)ref=path;
    char *root=out;
    for(stop=ref;stop<fragment&&*stop!='?';stop++);
    if(stop==ref){
        if(urlappend(&out,end,path,query))return -1;
        if(ref==fragment){ref=query;while(*ref&&*ref!='#')ref++;fragment=ref;ref=query;}
    }else{
        if(*ref!='/'){
            p=query;
            while(p>path&&p[-1]!='/')p--;
            if(urlappend(&out,end,path,p))return -1;
            if(out==root){if(out==end)return -1;*out++='/';}
        }
        if(urlappend(&out,end,ref,stop))return -1;
        ref=stop;
    }
    if(out==root){if(out==end)return -1;*out++='/';}
    /* Remove literal dot segments before appending the query. */
    char *read=root,*write=root;
    while(read<out){
        char *segment=++read;
        while(read<out&&*read!='/')read++;
        int n=read-segment;
        if((n==1&&segment[0]=='.')||(n==2&&segment[0]=='.'&&segment[1]=='.')){
            if(n==2&&write>root){while(write>root&&write[-1]!='/')write--;if(write>root)write--;}
            if(read==out)*write++='/';
        }else{
            *write++='/';
            while(segment<read)*write++=*segment++;
        }
    }
    out=write;
    if(urlappend(&out,end,ref,fragment))return -1;
    *out=0;return 0;
}
