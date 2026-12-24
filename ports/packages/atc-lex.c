#include "include.h"
#undef ECHO
#include "grammar.h"
extern int line;
FILE *yyin;
int yylex(void)
{
	static const struct { const char *name; int token; } words[]={
		{"height",HeightOp},{"width",WidthOp},{"newplane",NewplaneOp},{"update",UpdateOp},
		{"airport",AirportOp},{"line",LineOp},{"exit",ExitOp},{"beacon",BeaconOp}
	};
	char word[16];
	size_t n=0;
	int c;
	while ((c=getc(yyin))!=EOF) {
		if (c=='#') while (c!='\n' && c!=EOF) c=getc(yyin);
		if (c=='\n') line++;
		else if (c!=' ' && c!='\t') break;
	}
	if (c==EOF) return 0;
	if (isdigit(c)) {
		for (yylval.ival=0;isdigit(c);c=getc(yyin)) yylval.ival=yylval.ival*10+c-'0';
		ungetc(c,yyin);
		return ConstOp;
	}
	if (!islower(c)) return c;
	int first=c;
	for (;islower(c) && n<sizeof(word)-1;c=getc(yyin)) word[n++]=c;
	ungetc(c,yyin);
	word[n]=0;
	for (size_t i=0;i<sizeof(words)/sizeof(*words);i++) if (!strcmp(word,words[i].name)) return words[i].token;
	yylval.cval=first;
	return n==1 && strchr("wedcxzaq",first) ? DirOp : first;
}
