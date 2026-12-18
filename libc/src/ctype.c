#include <ctype.h>
int isupper(int c){return c>='A'&&c<='Z';} int islower(int c){return c>='a'&&c<='z';}
int isalpha(int c){return isupper(c)||islower(c);} int isdigit(int c){return c>='0'&&c<='9';}
int isalnum(int c){return isalpha(c)||isdigit(c);} int isspace(int c){return c==' '||(c>=9&&c<=13);}
int isxdigit(int c){return isdigit(c)||(c>='a'&&c<='f')||(c>='A'&&c<='F');}
int isprint(int c){return c>=32&&c<=126;} int isgraph(int c){return c>=33&&c<=126;}
int iscntrl(int c){return (c>=0&&c<32)||c==127;} int ispunct(int c){return isgraph(c)&&!isalnum(c);}
int isblank(int c){return c==' '||c=='\t';} int tolower(int c){return isupper(c)?c+32:c;} int toupper(int c){return islower(c)?c-32:c;}
