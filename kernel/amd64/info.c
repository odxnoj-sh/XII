#include "platform.h"
#include "../../abi.h"
#include "../pci.h"
#include <cpuid.h>

struct text { char *p; size_t n,cap; };
char hostname[65]="xii";
static char vendor[13],model[49],loader[48],pci[PCI_MAX*PCI_LINE];
int efi;
static const char *const names[]={
	"arch","boot","cpu","devices","files","frames","hostname","identity","memory",
	"network","pci","rtc","storage","uptime","version",0
};
const char *info_name(unsigned i)
{
	return i<sizeof(names)/sizeof(*names) ? names[i] : 0;
}
static void word(struct text *t,const char *s)
{
	while (*s && t->n+1<t->cap) t->p[t->n++]=*s++;
}
static void field(struct text *t,const char *name,uint64_t v)
{
	char s[21]; int n=20;
	s[n]=0;
	do { s[--n]='0'+v%10; v/=10; } while (v);
	word(t,name); word(t," "); word(t,s+n); word(t,"\n");
}
static void line(struct text *t,const char *name,const char *value)
{
	word(t,name); word(t," "); word(t,value); word(t,"\n");
}
void info_loader(const char *name,size_t n)
{
	if (n>=sizeof(loader)) n=sizeof(loader)-1;
	for (size_t i=0;i<n && name[i];i++) loader[i]=name[i]==' ' ? '-' : name[i];
}
void info_efi(void) { efi=1; }
void info_init(void)
{
	unsigned a,b,c,d;
	__cpuid(0,a,b,c,d);
	__builtin_memcpy(vendor,&b,4); __builtin_memcpy(vendor+4,&d,4); __builtin_memcpy(vendor+8,&c,4);
	cpubrand(model);
	pciscan();
	char *p=pci;
	for (unsigned i=0;i<pcicount;i++,p+=PCI_LINE-1) pciline(pcidevs+i,p);
}
const char *info_static(const char *name)
{
	return !__builtin_strcmp(name,"pci") ? pci : 0;
}
int info_text(const char *name,char *b,size_t cap)
{
	struct text buf={b,0,cap},*t=&buf;
	uint32_t seconds;
	if (!__builtin_strcmp(name,"version")) word(t,"XII 0.1\n");
	else if (!__builtin_strcmp(name,"arch")) word(t,"x86_64\n");
	else if (!__builtin_strcmp(name,"hostname")) { word(t,hostname); word(t,"\n"); }
	else if (!__builtin_strcmp(name,"cpu")) {
		unsigned a,c,d,e;
		__cpuid(1,a,c,d,e);
		line(t,"vendor",vendor);
		if (*model) line(t,"model",model);
		field(t,"signature",a);
	} else if (!__builtin_strcmp(name,"identity")) {
		field(t,"uid",task_uid()); field(t,"gid",task_gid());
		if (!task_uid()) word(t,"user root\n");
	} else if (!__builtin_strcmp(name,"boot")) {
		line(t,"loader",*loader ? loader : "multiboot2");
		line(t,"firmware",efi ? "uefi" : "bios");
		line(t,"root",storage_name());
	} else if (!__builtin_strcmp(name,"uptime")) {
		field(t,"ticks",kernel_ticks()); field(t,"hz",100); field(t,"seconds",kernel_ticks()/100);
	} else if (!__builtin_strcmp(name,"rtc")) {
		if (task_walltime(&seconds)) word(t,"clock unavailable\n");
		else field(t,"epoch",seconds);
	} else if (!__builtin_strcmp(name,"memory") || !__builtin_strcmp(name,"frames")) {
		field(t,"total",total_bytes()); field(t,"allocated",total_bytes()-free_bytes());
		field(t,"free",free_bytes());
	} else if (!__builtin_strcmp(name,"storage") || !__builtin_strcmp(name,"files")) {
		uint64_t size,avail; unsigned inodes,ifree;
		line(t,"device",storage_name());
		if (storage_usage(&size,&avail,&inodes,&ifree)) return -5;
		field(t,"capacity_kib",size/1024); field(t,"free_kib",avail/1024);
		field(t,"inodes",inodes); field(t,"free_inodes",ifree);
	} else if (!__builtin_strcmp(name,"devices")) {
		word(t,"cons framebuffer-serial\n");
		if (framebuffer_present()) word(t,"fb linear\n");
		if (kbd_present()) word(t,"kbd i8042\n");
		if (hasmouse) word(t,"mouse i8042\n");
		if (usb_present(1)) word(t,"kbd usb\n");
		if (usb_present(2)) word(t,"mouse usb\n");
		line(t,"storage",storage_name());
	} else if (!__builtin_strcmp(name,"network")) field(t,"interfaces",0);
	else return 0;
	b[t->n]=0;
	return (int)t->n;
}
long info_entropy(void *dst,size_t n)
{
	unsigned a,b,c,d;
	if (n>256) return -5;
	__cpuid(1,a,b,c,d);
	if (!(c&(1u<<30))) return -38;
	for (size_t i=0;i<n;i+=8) {
		uint64_t v; unsigned char ok; int left=10;
		do asm volatile("rdrand %0; setc %1":"=r"(v),"=qm"(ok)::"cc"); while (!ok && --left);
		if (!ok) return -5;
		__builtin_memcpy((char *)dst+i,&v,n-i<8 ? n-i : 8);
	}
	return 0;
}
