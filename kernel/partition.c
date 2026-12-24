#include "k.h"

static void start(struct buf *b,uint disk,const char *part)
{
	num(b,disk); word(b," "); word(b,part); word(b," ");
}
void diskline(struct buf *b,uint disk,uint mib,const char *driver,const char *model)
{
	char name[41];
	int n=0;
	for (int i=0;i<40 && model[i];i++) {
		name[i]=model[i];
		if (name[i]<33 || name[i]>126) name[i]=' '; else n=i+1;
	}
	name[n]=0;
	start(b,disk,"disk"); num(b,mib); word(b," MiB "); word(b,driver);
	if (n) { word(b," "); word(b,name); }
	word(b,"\n");
}
void partline(struct buf *b,uint disk,uint part,uint mib,const char *label)
{
	if (part) { num(b,disk); word(b," "); num(b,part); word(b," "); }
	else start(b,disk,"free");
	num(b,mib); word(b," MiB"); if (*label) { word(b," "); word(b,label); }
	word(b,"\n");
}
static const char *mbrtype(uint type)
{
	switch (type) {
	case 0x01: case 0x04: case 0x06: case 0x0b: case 0x0c: case 0x0e: return "FAT";
	case 0x05: case 0x0f: case 0x85: return "extended";
	case 0x07: return "Windows data";
	case 0x81: return "XII";
	case 0x82: return "Linux swap";
	case 0x83: return "Linux filesystem";
	case 0xee: return "GPT";
	}
	return "other";
}
void mbrlines(struct buf *b,uint disk,const uchar *mbr)
{
	if (mbr[510]!=0x55 || mbr[511]!=0xaa) return;
	for (int i=0;i<4;i++) {
		const uchar *p=mbr+446+i*16;
		uint sectors;
		memcpy(&sectors,p+12,4);
		if (p[4] && sectors) partline(b,disk,i+1,sectors/2048,mbrtype(p[4]));
	}
}
