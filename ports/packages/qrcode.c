#include <stdio.h>
#include <string.h>
#include "qrcodegen.h"

int main(int argc,char **argv)
{
	static uint8_t code[qrcodegen_BUFFER_LEN_MAX],work[qrcodegen_BUFFER_LEN_MAX];
	static char text[2954];
	if (argc>2) {
		fputs("usage: qrcode [text]\n",stderr);
		return 2;
	}
	if (argc==2 && strlen(argv[1])<sizeof(text)) strcpy(text,argv[1]);
	else if (argc==1) {
		size_t n=fread(text,1,sizeof(text)-1,stdin);
		if (n && text[n-1]=='\n') text[n-1]=0;
	}
	if (!*text || !qrcodegen_encodeText(text,work,code,qrcodegen_Ecc_LOW,qrcodegen_VERSION_MIN,
	    qrcodegen_VERSION_MAX,qrcodegen_Mask_AUTO,true)) {
		fputs("qrcode: no text, or more than fits in one code\n",stderr);
		return 1;
	}
	int size=qrcodegen_getSize(code);
	for (int y=-2;y<size+2;y+=2) {
		fputs("\033[97;40m",stdout);
		for (int x=-2;x<size+2;x++) {
			int top=!qrcodegen_getModule(code,x,y),bottom=!qrcodegen_getModule(code,x,y+1);
			fputs(top ? bottom ? "█" : "▀" : bottom ? "▄" : " ",stdout);
		}
		puts("\033[0m");
	}
	return 0;
}
