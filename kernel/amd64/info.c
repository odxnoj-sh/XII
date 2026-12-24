#include "platform.h"
#include "../k.h"
#include "../pci.h"
#include <cpuid.h>

char hostname[65]="xii";
static char vendor[13],model[49],loader[48];
int efi;
uint irqs[16],calls[NSYS],switches,schedules;
static const char *const names[]={
	"arch","boot","cpu","devices","files","frames","heap","hostname","identity","interrupts","limits",
	"memory","network","partitions","pci","power","rtc","scheduler","storage","syscalls","trace","tracectl",
	"tracesummary","uptime","version",0
};
const char *info_name(unsigned i)
{
	return i<sizeof(names)/sizeof(*names) ? names[i] : 0;
}
static void size(struct buf *b,const char *name,uint64_t v)
{
	char s[21]; int n=20;
	s[n]=0;
	do { s[--n]='0'+v%10; v/=10; } while (v);
	word(b,name); word(b," "); word(b,s+n); word(b,"\n");
}
static void line(struct buf *b,const char *name,const char *value)
{
	word(b,name); word(b," "); word(b,value); word(b,"\n");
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
	memcpy(vendor,&b,4); memcpy(vendor+4,&d,4); memcpy(vendor+8,&c,4);
	cpubrand(model);
	pciscan();
}
int info_text(const char *name,char *out,size_t cap)
{
	struct buf buf={out,0,cap-1},*b=&buf;
	uint32_t seconds;
	if (eq(name,"version")) word(b,"XII 0.1\n");
	else if (eq(name,"arch")) word(b,"x86_64\n");
	else if (eq(name,"hostname")) { word(b,hostname); word(b,"\n"); }
	else if (eq(name,"cpu")) {
		unsigned a,c,d,e;
		__cpuid(1,a,c,d,e);
		line(b,"vendor",vendor);
		if (*model) line(b,"model",model);
		field(b,"signature",a);
		field(b,"online",cpus_online());
	} else if (eq(name,"identity")) {
		field(b,"uid",task_uid()); field(b,"gid",task_gid());
		if (!task_uid()) word(b,"user root\n");
	} else if (eq(name,"boot")) {
		line(b,"loader",*loader ? loader : "multiboot2");
		line(b,"firmware",efi ? "uefi" : "bios");
		line(b,"root",storage_name());
	} else if (eq(name,"uptime")) {
		field(b,"ticks",kernel_ticks()); field(b,"hz",100); field(b,"seconds",kernel_ticks()/100);
	} else if (eq(name,"rtc")) {
		if (task_walltime(&seconds)) word(b,"clock unavailable\n");
		else field(b,"epoch",seconds);
	} else if (eq(name,"memory") || eq(name,"frames")) {
		size(b,"total",total_bytes()); size(b,"allocated",total_bytes()-free_bytes());
		size(b,"free",free_bytes()); size(b,"disk_cache",cached_bytes());
	} else if (eq(name,"heap")) {
		size(b,"user_break_bytes",task_heaps());
	} else if (eq(name,"limits")) {
		field(b,"per_process_fds",NFD); field(b,"open_descriptions",FILES);
		field(b,"pipe_capacity_bytes",65536);
	} else if (eq(name,"storage") || eq(name,"files")) {
		uint64_t total,avail; unsigned inodes,ifree;
		line(b,"device",storage_name());
		if (storage_usage(&total,&avail,&inodes,&ifree)) return -5;
		size(b,"capacity_kib",total/1024); size(b,"free_kib",avail/1024);
		field(b,"inodes",inodes); field(b,"free_inodes",ifree);
		const struct disk *d;
		for (size_t i=0;(d=disk_found(i));i++) if (d->sectors) {
			word(b,"disk "); word(b,d->name); word(b," "); num(b,d->sectors/2048); word(b," MiB\n");
		}
	} else if (eq(name,"partitions")) {
		partition_text(b);
	} else if (eq(name,"devices")) {
		if (ethernet) line(b,"ether0",netdriver());
		word(b,"cons framebuffer-serial\nnull discard\nzero fill\n");
		struct fbinfo fb;
		if (fb_device_read(&fb,sizeof(fb))>0) { word(b,"fb linear "); num(b,fb.width); word(b,"x"); num(b,fb.height); word(b,"\n"); }
		if (kbd_available) word(b,"kbd i8042\n");
		if (hasmouse) word(b,"mouse i8042\n");
		if (hasaudio) word(b,"audio hda\n");
		if (usb_present(1)) word(b,"kbd usb\n");
		if (usb_present(2)) word(b,"mouse usb\n");
		line(b,"storage",storage_name());
	} else if (eq(name,"scheduler")) {
		field(b,"scheduling_decisions",schedules); field(b,"switches",switches); field(b,"ticks",kernel_ticks());
	} else if (eq(name,"interrupts")) {
		for (int i=0;i<16;i++) { word(b,"irq"); num(b,i); field(b,"",irqs[i]); }
	} else if (eq(name,"syscalls")) {
		for (int i=1;i<NSYS;i++) field(b,sysnames[i],calls[i]);
	} else if (eq(name,"pci")) {
		for (unsigned i=0;i<pcicount;i++) { char s[PCI_LINE]; pciline(pcidevs+i,s); word(b,s); }
		if (pciomitted) field(b,"omitted",pciomitted);
	} else if (eq(name,"network")) netinfo(b);
	else if (eq(name,"trace")) traceinfo(b);
	else if (eq(name,"tracectl")) tracetarget(b);
	else if (eq(name,"tracesummary")) tracesummary(b);
	else if (eq(name,"power")) word(b,"halt reboot\n");
	else return -2;
	out[b->n]=0;
	return b->n;
}
int info_writable(const char *name)
{
	return eq(name,"power") || eq(name,"rtc") || eq(name,"tracectl");
}
static void rtc_write(uint32_t seconds)
{
	static const uint8_t regs[]={0,2,4,7,8,9},lengths[]={31,28,31,30,31,30,31,31,30,31,30,31};
	uint32_t days=seconds/86400,year=1970,month=0,n;
	for (;days>=(n=365+!(year%4));year++) days-=n;
	for (;days>=(n=lengths[month]+(month==1 && !(year%4)));month++) days-=n;
	uint32_t value[]={seconds%60,seconds/60%60,seconds/3600%24,days+1,month+1,year%100};
	out(0x70,11);
	int mode=in(0x71)|2;
	out(0x71,mode|128);
	for (int i=0;i<6;i++) {
		out(0x70,regs[i]);
		out(0x71,mode&4 ? value[i] : value[i]/10<<4|value[i]%10);
	}
	out(0x70,11); out(0x71,mode&~128);
}
static long clock_write(const char *s,size_t n)
{
	uint64_t seconds=0;
	if (n && s[n-1]=='\n') n--;
	for (size_t i=0;i<n;i++) {
		if (s[i]<'0' || s[i]>'9' || n>10) return -22;
		seconds=seconds*10+s[i]-'0';
	}
	if (seconds<946684800 || seconds>0xffffffff) return -22;
	rtc_write(seconds);
	task_setclock(seconds);
	return 0;
}
long info_write(const char *name,const char *s,size_t n)
{
	if (eq(name,"tracectl")) return control(s,n);
	if (eq(name,"rtc")) { long rc=clock_write(s,n); return rc ? rc : (long)n; }
#ifdef XII_PANIC_TEST
	if (n==5 && !memcmp(s,"panic",5)) fail("manual kernel panic requested");
#endif
	if ((n==4 && !memcmp(s,"halt",4)) || (n==6 && !memcmp(s,"reboot",6))) file_sync();
	if (n==4 && !memcmp(s,"halt",4)) { power_off(); for (;;) asm volatile("cli; hlt"); }
	if (n==6 && !memcmp(s,"reboot",6)) {
		for (int i=0;i<100000;i++) if (!(in(0x64)&2)) { out(0x64,0xfe); break; }
		out(0xcf9,6);
	}
	return -22;
}
