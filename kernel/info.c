#include "k.h"
#include "kernel/pci.h"
const char *sysnames[NSYS] = { "", "read", "write", "open", "close", "fork", "exec", "wait", "exit", "getpid", "pipe", "dup", "chdir", "getcwd", "stat", "mkdir", "unlink", "link", "readdir", "sleep", "kill", "chmod", "rmdir", "sbrk", "isatty", "ready", "rename", "jobctl", "lseek", "monoticks", "fstat", "readdirx", "dirrewind", "getppid", "waitx", "getpgid", "getsid", "setpgid", "setsid", "sigsend", "umask", "openmode", "mkdirmode", "getfl", "flock", "sigaction", "sigmask", "sigpending", "sigreturn", "alarm", "poll", "getcred", "setcred", "statx", "fstatx", "chown", "accessx", "ttyget", "ttyset", "ttygetpgrp", "ttysetpgrp", "sigactionx", "getgroups", "setgroups", "seteid", "fctl", "ftruncate", "fchmod", "ptyopen", "ttyname", "ptywin", "symlink", "readlink", "lstatx", "atop", "getprio", "setprio", "cputime", "utimens", "futimens", "chroot", "mkfifo", "hostname", "socketcall", "getentropy", "install" };
void word(struct buf *b, const char *s)
{
	while (*s && b->n < b->cap)
		b->p[b->n++] = *s++;
}

void num(struct buf *b, uint v)
{
	char s[12];
	int n = 0;
	do {
		s[n++] = '0' + v % 10;
		v /= 10;
	} while (v);
	while (n && b->n < b->cap)
		b->p[b->n++] = s[--n];
}

void field(struct buf *b, const char *s, uint v)
{
	word(b, s);
	word(b, " ");
	num(b, v);
	word(b, "\n");
}

struct record {
	uint seq, tick, pid, type, a, b, c, d;
};
static struct record ring[80];
static uint seq, head, count, lost, target, owner;
static int pending;
void tracefork(int pid)
{
	if (pending && owner == (uint)cur->pid) {
		target = pid;
		pending = 0;
	}
}

void traceend(int pid)
{
	if (owner == (uint)pid) {
		if (target == ~0u)
			owner = 0;
		else
			target = owner = pending = 0;
	}
}
static const char *events[] =
    { "syscall_enter", "syscall_exit", "fork", "exec", "exit", "context_switch", "page_fault",
"irq" };
static uint summary[NSYS];
void event(int type, uint a, uint b, uint c, uint d)
{
	if (!target || !cur || (target != (uint)cur->pid && target != 0xffffffff))
		return;
	if(type==TENTER&&a<NSYS)summary[a]++;
	ring[head] = (struct record) { seq + 1, ticks, cur->pid, type, a, b, c, d };
	head = (head + 1) % 80;
	seq++;
	if (count == 80)
		lost++;
	else
		count++;
}

int control(const char *s, int n)
{
	int size = n;
	while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r'))
		n--;
	if (owner && owner != (uint)cur->pid)
		return -1;
	char cmd[8];
	if (n < 1 || n > 7)
		return -1;
	memcpy(cmd, s, n);
	cmd[n] = 0;
	if (eq(cmd, "off")) {
		target = owner = pending = 0;
		return size;
	}
	if (owner)
		return -1;
	if (eq(cmd, "next")) {
		pending = 1;
		target = 0;
	} else if (eq(cmd, "self"))
		target = cur->pid;
	else if (eq(cmd, "all"))
		target = ~0u;
	else
		return -1;
	owner = cur->pid;
	memset(summary,0,sizeof(summary));seq = head = count = lost = 0;
	return size;
}

uint schedules;
static void hexaddr(struct buf*b,uint v){char s[11]="0x00000000";for(int i=9;i>=2;i--){s[i]="0123456789abcdef"[v&15];v>>=4;}word(b,s);}
int info(int id, int pid, char *s, int cap)
{
	struct buf buf = { s, 0, cap }, *b = &buf;
	if (pid) {
		struct proc *p = 0;
		for (int i = 0; i < NP; i++)
			if (procs[i].state && procs[i].pid == pid)
				p = procs + i;
		if (!p)
			return 0;
		if (id == 0 || id == 1) {
			field(b, "pid", pid);
			field(b, "ppid", p->parent);
			field(b, "pgid", p->pgid);
			field(b, "sid", p->sid);
			field(b, "uid", p->uid); field(b, "gid", p->gid);
            field(b,"ruid",p->ruid);field(b,"rgid",p->rgid);field(b,"suid",p->suid);field(b,"sgid",p->sgid);
			word(b, "name ");
			word(b, p->name);
			word(b, "\nstate ");
			word(b,
			     p->state == RUN ? "runnable" : p->state ==
			     BLOCK ? "blocked" : p->state==STOPPED ? "stopped" : "zombie");
			word(b, "\n");
			field(b, "cpu_ticks", p->ticks);
			field(b, "cpu_ticks_hi", p->ticks_hi);
			field(b, "child_cpu_ticks", (uint)p->child_ticks);
			field(b, "child_cpu_ticks_hi", (uint)(p->child_ticks >> 32));
			field(b, "nice_encoded", p->nice + 20);
			field(b, "switches", p->switches);
			uint pages = 0;
			if (p->pt)
				for (int i = 0; i < USER_PAGES; i++)
					pages += !!userpte(p,i);
			field(b, "mapped_bytes", pages * PAGE);
		}
		if (id == 2 && p->pt) {
			for (int i = 0; i < USER_PAGES;) {
				uint flags = userpte(p,i) & 7;
				if (!flags) {
					i++;
					continue;
				}
				hexaddr(b, BASE + i * PAGE);
				word(b, " ");
				while (i < USER_PAGES && (userpte(p,i) & 7) == flags)
					i++;
				hexaddr(b, BASE + i * PAGE);
				word(b, flags & 2 ? " rw user\n" : " r user\n");
			}
		}
		if (id == 3)
			fdinfo(b, p);
		if (id == 4) {
			word(b, p->args);
			word(b, "\n");
		}
		return b->n;
	}
	switch (id) {
	case 0:
		word(b, "XII 0.1\n");
		break;
	case 1:
		word(b, "i686\n");
		break;
	case 2:
		word(b, hostname);word(b, "\n");
		break;
	case 3:
		word(b, *(volatile ushort *)0x4ffa?"loader disk-bios\n":"loader el-torito-bios\n");
        word(b,storageroot()?"root minix-v3\n":"root embedded-ramfs\n");
		field(b, "e820_entries", *(volatile ushort *)0x4ffc);
		break;
	case 4:
		word(b, "vendor ");
		word(b, cpu);
		word(b, "\n");
		if (*cpumodel) {
			word(b, "model ");
			word(b, cpumodel);
			word(b, "\n");
		}
		field(b, "signature", signature);
		break;
	case 5:
		field(b, "ticks", ticks);
		field(b, "hz", 100);
		field(b, "seconds", uptime_seconds);
		break;
	case 6:
		field(b, "total", memtotal);
		field(b, "reserved", memtotal - usable * PAGE);
		field(b, "usable", usable * PAGE);
		field(b, "allocated", used * PAGE);
		field(b, "free", (usable - used) * PAGE);
		field(b, "page_size", PAGE);
		break;
	case 7:
		field(b, "usable", usable);
		field(b, "allocated", used);
		field(b, "free", usable - used);
		break;
	case 19:for(int i=1;i<NSYS;i++)if(summary[i])field(b,sysnames[i],summary[i]);break;
	case 23:
		for (uint i = 0; i < pcicount; i++) {
			char line[PCI_LINE];
			pciline(pcidevs + i, line);
			word(b, line);
		}
		if (pciomitted)
			field(b, "omitted", pciomitted);
		break;
 case 20:rtcinfo(b);break;case 21:word(b,"halt reboot\n");break;
 case 22:{uint bytes=0,pages=0;for(int j=0;j<NP;j++)if(procs[j].pd){uint n=procs[j].brkend-procs[j].brkbase;bytes+=n;pages+=(n+PAGE-1)/PAGE;}field(b,"user_break_bytes",bytes);field(b,"user_heap_pages",pages);break;}
 case 16:{uint live=0;for(int j=0;j<NP;j++)live+=!!procs[j].state;field(b,"processes",live);}field(b,"process_slots",NP);field(b,"per_process_fds",NF);field(b,"open_descriptions",NOPEN);field(b,"pipe_capacity_bytes",PAGE);field(b,"managed_frames",limit);fsstats(b);break;
	case 17: netinfo(b);break;
	case 18:field(b,"uid",cur?cur->uid:0);field(b,"gid",cur?cur->gid:0);if(!cur||!cur->uid)word(b,"user root\n");break;
	case 8:
		field(b,"scheduling_decisions",schedules);		field(b, "switches", switches);
		field(b, "ticks", ticks);
		break;
	case 9:
		for (int i = 0; i < 16; i++) {
			word(b, "irq");
			num(b, i);
			field(b, "", irqs[i]);
		} break;
	case 10:
		for (int i = 1; i < NSYS; i++)
			field(b, sysnames[i], calls[i]);
		break;
	case 11:
		if(ethernet){word(b,"ether0 ");word(b,netdriver());word(b,"\n");}
		word(b, "cons vga-serial\n");
		word(b, kbd_available ? "kbd i8042\n" : "kbd unavailable\n");
		word(b, "null discard\nzero fill\n");
		word(b, serial_available ? "serial com1\n" : "serial unavailable\n");
		if(hasfb)word(b,"fb bochs-vga\n");if(hasmouse)word(b,"mouse i8042\n");
		if (mounted)
			word(b, "storectl ata-pio\n");
		break;
	case 12:
		fsstats(b);
		diskstats(b);
		break;
	case 13:{
			int at = cap;
			uint omitted = count;
			while (omitted) {
				struct record *r = &ring[(head + 80 - count + omitted - 1) % 80];
				char line[128];
				struct buf linebuf = { line, 0, sizeof(line) };
				struct buf *b = &linebuf;
				num(b, r->seq);
				word(b, " ");
				num(b, r->tick);
				word(b, " ");
				num(b, r->pid);
				word(b, " ");
				word(b, events[r->type]);
				word(b, " ");
				if (r->type <= TRETURN && r->a < NSYS)
					word(b, sysnames[r->a]);
				else
					num(b, r->a);
				word(b, " ");
				if (r->type == TRETURN && (int)r->b < 0) {
					word(b, "-");
					num(b, 0 - r->b);
				} else
					num(b, r->b);
				word(b, " ");
				num(b, r->c);
				word(b, " ");
				num(b, r->d);
				word(b, "\n");
				if (at - b->n < 64)
					break;
				at -= b->n;
				memcpy(s + at, line, b->n);
				omitted--;
			}
			field(b, "lost", lost);
			field(b, "snapshot_omitted", omitted);
			for (int j = at; j < cap; j++)
				s[b->n++] = s[j];
			break;
		}
	case 15:
		storageinfo(b);
		break;
	case 14:
		field(b, "target", target);
		break;
	}
	return b->n;
}
