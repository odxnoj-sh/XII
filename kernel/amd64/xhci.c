#include "platform.h"
#include "../../abi.h"
#include "../pci.h"

#define RING 16
#define EVENTS 256
#define CONTROLLERS 4
#define DEVICES 16
#define PIPES 4
#define PORT_KEEP 0x0e00c200u
#define PORT_CHANGES 0x00fe0000u
enum { NORMAL=1, SETUP, DATA, STATUS, RELOAD=6, ENABLE_SLOT=9, DISABLE_SLOT, ADDRESS_DEVICE,
	CONFIGURE_ENDPOINT, EVALUATE_CONTEXT, RESET_ENDPOINT, STOP_ENDPOINT, SET_DEQUEUE, TRANSFER=32, COMPLETION, PORT_CHANGE };
enum { KEYBOARD=1, MOUSE, STORAGE=8, HUB };
enum { CLEAR=1, SET=3, PORT_RESET, PORT_POWER=8, NEW_CONNECTION=16, NEW_RESET=20 };

struct trb { uint64_t ptr; uint32_t status,control; };
struct ring {
	struct trb trb[RING] __attribute__((aligned(256)));
	unsigned at,cycle;
};
struct controller {
	uint64_t slots[256] __attribute__((aligned(4096)));
	uint64_t scratch[512] __attribute__((aligned(4096)));
	volatile struct trb event[EVENTS] __attribute__((aligned(4096)));
	struct { uint64_t base; uint32_t size,reserved; } segment __attribute__((aligned(64)));
	struct ring command;
	uint8_t connected[256];
	uint64_t base;
	uint32_t operational,runtime,doorbell;
	unsigned ports,stride,head,cycle,slot,left,changed;
};
struct pipe {
	struct ring ring;
	uint8_t report[64] __attribute__((aligned(64)));
	uint8_t held[8];
	unsigned id,size,interval,interface,protocol,halted;
};
struct usbdev {
	uint8_t context[2048] __attribute__((aligned(2048)));
	struct ring control;
	struct pipe pipe[PIPES];
	struct controller *hc;
	struct usbdev *parent;
	unsigned port,root,route,depth,slot,speed,translator,pipes,ports,changed;
};
static struct controller controllers[CONTROLLERS];
static struct usbdev devices[DEVICES];
static uint8_t input[33*64] __attribute__((aligned(4096)));
static uint8_t buffer[512] __attribute__((aligned(512)));
static unsigned count,repeat;
static uint64_t repeat_at;

static const uint8_t scancodes[] = {
	0x1e,0x30,0x2e,0x20,0x12,0x21,0x22,0x23,0x17,0x24,0x25,0x26,0x32,
	0x31,0x18,0x19,0x10,0x13,0x1f,0x14,0x16,0x2f,0x11,0x2d,0x15,0x2c,
	0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x0a,0x0b,
	0x1c,0x01,0x0e,0x0f,0x39,0x0c,0x0d,0x1a,0x1b,0x2b,0x2b,0x27,0x28,0x29,0x33,0x34,0x35,0x3a,
	0x3b,0x3c,0x3d,0x3e,0x3f,0x40,0x41,0x42,0x43,0x44,0x57,0x58,
	0xb7,0x46,0,0xd2,0xc7,0xc9,0xd3,0xcf,0xd1,0xcd,0xcb,0xd0,0xc8,
	0x45,0xb5,0x37,0x4a,0x4e,0x9c,0x4f,0x50,0x51,0x4b,0x4c,0x4d,0x47,0x48,0x49,0x52,0x53,0x56,0xdd
};
static const uint8_t modifiers[] = { 0x1d,0x2a,0x38,0xdb,0x9d,0x36,0xb8,0xdc };

static uint32_t rd(struct controller *h,uint32_t off)
{
	return h->base ? *(volatile uint32_t *)physical_window(h->base+off,1) : 0;
}
static void wr(struct controller *h,uint32_t off,uint32_t v)
{
	if (h->base) *(volatile uint32_t *)physical_window(h->base+off,1)=v;
}
static void wr64(struct controller *h,uint32_t off,uint64_t v)
{
	wr(h,off,(uint32_t)v);
	wr(h,off+4,(uint32_t)(v>>32));
}
static int settle(struct controller *h,uint32_t off,uint32_t mask,uint32_t want)
{
	for (unsigned i=0;i<1000000;i++) {
		if ((rd(h,off)&mask)==want) return 1;
		delay(1);
	}
	return 0;
}
static void empty(struct ring *r)
{
	__builtin_memset(r,0,sizeof(*r));
	r->cycle=1;
}
static uint64_t push(struct ring *r,uint64_t ptr,uint32_t status,uint32_t control)
{
	struct trb *t=&r->trb[r->at];
	t->ptr=ptr; t->status=status;
	asm volatile("sfence" ::: "memory");
	*(volatile uint32_t *)&t->control=control|r->cycle;
	if (++r->at==RING-1) {
		r->trb[r->at].ptr=(uintptr_t)r->trb;
		asm volatile("sfence" ::: "memory");
		*(volatile uint32_t *)&r->trb[r->at].control=RELOAD<<10|2|r->cycle;
		r->at=0; r->cycle^=1;
	}
	asm volatile("sfence" ::: "memory");
	return (uintptr_t)t;
}
static void listen(struct usbdev *d,struct pipe *p)
{
	push(&p->ring,(uintptr_t)p->report,p->size,NORMAL<<10|1u<<5);
	wr(d->hc,d->hc->doorbell+4*d->slot,p->id);
}
static void key(unsigned code,int up)
{
	if (!code) return;
	if (code&128) keybyte(0xe0);
	keybyte((code&127)|(up?128:0));
	if (!up) { repeat=code; repeat_at=kernel_ticks()+50; }
	else if (repeat==code) repeat=0;
}
static unsigned scancode(unsigned usage)
{
	return usage>=4 && usage-4<sizeof(scancodes) ? scancodes[usage-4] : 0;
}
static int holds(const uint8_t *report,uint8_t usage)
{
	for (int i=2;i<8;i++) if (report[i]==usage) return 1;
	return 0;
}
static void keyboard(struct pipe *p,const uint8_t *now)
{
	if (now[2]==1) return;
	for (int i=0;i<8;i++)
		if ((now[0]^p->held[0])&(1u<<i)) key(modifiers[i],!(now[0]&(1u<<i)));
	for (int i=2;i<8;i++) if (!holds(now,p->held[i])) key(scancode(p->held[i]),1);
	for (int i=2;i<8;i++) if (!holds(p->held,now[i])) key(scancode(now[i]),0);
	__builtin_memcpy(p->held,now,8);
}
static void report(struct usbdev *d,struct pipe *p,unsigned code,unsigned left)
{
	if (p->protocol==STORAGE) return;
	if (code!=1 && code!=13) { p->halted=1; return; }
	unsigned n=left<p->size ? p->size-left : 0;
	if (p->protocol==KEYBOARD && n>=8) keyboard(p,p->report);
	if (p->protocol==HUB) d->changed=1;
	if (p->protocol==MOUSE && n>=3)
		mousemove((int8_t)p->report[1],(int8_t)p->report[2],p->report[0]&7,n>3?(int8_t)p->report[3]:0);
	listen(d,p);
}
static unsigned events(struct controller *h,uint64_t wanted)
{
	for (;;) {
		volatile struct trb *e=&h->event[h->head];
		uint32_t control=e->control;
		if ((control&1)!=h->cycle) return 0;
		asm volatile("lfence" ::: "memory");
		uint64_t ptr=e->ptr;
		uint32_t status=e->status;
		if (++h->head==EVENTS) { h->head=0; h->cycle^=1; }
		wr64(h,h->runtime+0x38,(uintptr_t)&h->event[h->head]|8);
		unsigned type=(control>>10)&63,slot=control>>24,id=(control>>16)&31,code=status>>24;
		if (type==PORT_CHANGE) h->changed=1;
		if (type==COMPLETION && ptr==wanted) { h->slot=slot; return code; }
		if (type!=TRANSFER) continue;
		if (wanted && (ptr==wanted || (id==1 && code!=1 && code!=13))) { h->left=status&0xffffff; return code; }
		for (struct usbdev *d=devices;d<devices+DEVICES;d++)
			for (unsigned i=0;d->hc==h && d->slot==slot && i<d->pipes;i++)
				if (d->pipe[i].id==id) report(d,&d->pipe[i],code,status&0xffffff);
	}
}
static unsigned complete(struct controller *h,uint64_t ptr)
{
	for (unsigned i=0;i<1000000;i++) {
		unsigned code=events(h,ptr);
		if (code) return code;
		delay(1);
	}
	return 0;
}
static int command(struct controller *h,uint64_t ptr,uint32_t control)
{
	if (!h->base) return 0;
	uint64_t t=push(&h->command,ptr,0,control);
	wr(h,h->doorbell,0);
	unsigned code=complete(h,t);
	if (!code) h->base=0;
	return code==1;
}
static int restart(struct usbdev *d,struct ring *r,unsigned id)
{
	uint32_t target=d->slot<<24|id<<16;
	return command(d->hc,0,RESET_ENDPOINT<<10|target) &&
		command(d->hc,(uintptr_t)&r->trb[r->at]|r->cycle,SET_DEQUEUE<<10|target);
}
static int request(struct usbdev *d,unsigned type,unsigned name,unsigned value,unsigned index,unsigned length)
{
	uint64_t packet=type|name<<8|value<<16|(uint64_t)index<<32|(uint64_t)length<<48;
	push(&d->control,packet,8,SETUP<<10|1u<<6|(length?3u<<16:0));
	if (length) push(&d->control,(uintptr_t)buffer,length,DATA<<10|1u<<16);
	uint64_t t=push(&d->control,0,0,STATUS<<10|1u<<5|(length?0:1u<<16));
	wr(d->hc,d->hc->doorbell+4*d->slot,1);
	unsigned code=complete(d->hc,t);
	if (code==1 || code==13) return 1;
	restart(d,&d->control,1);
	return 0;
}
int usb_bulk(unsigned dev,int in,void *data,unsigned n)
{
	struct usbdev *d=devices+dev;
	struct pipe *p=d->pipe;
	unsigned code=0;
	while (p<d->pipe+d->pipes && (p->protocol!=STORAGE || (p->id&1)!=(unsigned)in)) p++;
	if (!d->hc || !d->hc->base || p==d->pipe+d->pipes) return USB_FAILED;
	uint64_t t=push(&p->ring,(uintptr_t)data,n,NORMAL<<10|1u<<5);
	wr(d->hc,d->hc->doorbell+4*d->slot,p->id);
	for (int i=0;i<30 && !code;i++) code=complete(d->hc,t);
	if (code==1 || code==13) return n-d->hc->left;
	if (!code) command(d->hc,0,STOP_ENDPOINT<<10|d->slot<<24|p->id<<16);
	if (code!=6 || !restart(d,&p->ring,p->id) || !request(d,2,1,0,p->id>>1|(in?128:0),0)) return USB_FAILED;
	return USB_STALLED;
}
static uint32_t *context(struct usbdev *d,unsigned i)
{
	return (uint32_t *)(input+i*d->hc->stride);
}
static void prepare(struct usbdev *d,uint32_t added,unsigned entries)
{
	__builtin_memset(input,0,sizeof(input));
	context(d,0)[1]=added;
	context(d,1)[0]=entries<<27|(d->ports?1u<<26:0)|d->speed<<20|d->route;
	context(d,1)[1]=d->ports<<24|d->root<<16;
	context(d,1)[2]=d->translator;
}
static void endpoint(struct usbdev *d,unsigned id,unsigned type,unsigned size,struct ring *r)
{
	uint32_t *c=context(d,id+1);
	c[1]=size<<16|type<<3|3u<<1;
	c[2]=(uint32_t)(uintptr_t)r->trb|1;
	c[4]=type==7?size<<16|size:id==1?8:4096;
}
static void describe(struct usbdev *d,unsigned total)
{
	unsigned interface=0,protocol=0;
	for (unsigned at=0;at+7<=total && buffer[at]>=2;at+=buffer[at]) {
		const uint8_t *b=buffer+at;
		if (b[1]==4 && at+9<=total) {
			interface=b[2];
			protocol=0;
			if (!b[3] && b[5]==3 && b[6]==1 && (b[7]==KEYBOARD || b[7]==MOUSE)) protocol=b[7];
			if (!b[3] && b[5]==HUB && d->speed<4) protocol=HUB;
			if (!b[3] && b[5]==STORAGE && b[6]==6 && b[7]==0x50) protocol=STORAGE;
		}
		unsigned size=(b[4]|b[5]<<8)&0x7ff;
		if (b[1]!=5 || !protocol || !size || d->pipes==PIPES) continue;
		if (protocol==STORAGE ? (b[3]&3)!=2 : !(b[2]&128) || (b[3]&3)!=3 || size>64) continue;
		struct pipe *p=&d->pipe[d->pipes++];
		unsigned interval=b[6]?b[6]:1,shift=0;
		while (interval>>(shift+1)) shift++;
		__builtin_memset(p,0,sizeof(*p));
		empty(&p->ring);
		p->id=(b[2]&15)*2+(b[2]>>7); p->size=size;
		p->interface=interface; p->protocol=protocol;
		p->interval=d->speed>2 ? (interval>16?15:interval-1) : shift+3;
		if (protocol!=STORAGE) protocol=0;
	}
}
static int feature(struct usbdev *hub,unsigned action,unsigned name,unsigned port)
{
	return request(hub,0x23,action,name,port,0);
}
static uint32_t portstatus(struct usbdev *hub,unsigned port)
{
	uint32_t s;
	if (!request(hub,0xa3,0,0,port,4)) return 0;
	__builtin_memcpy(&s,buffer,4);
	return s;
}
static int openhub(struct usbdev *d,unsigned last)
{
	if (!request(d,0xa0,6,0x2900,0,8)) return 0;
	d->ports=buffer[2]<15?buffer[2]:15;
	unsigned power=buffer[5]*2;
	prepare(d,1,last);
	if (!command(d->hc,(uintptr_t)input,CONFIGURE_ENDPOINT<<10|d->slot<<24)) return 0;
	for (unsigned port=1;port<=d->ports;port++) feature(d,SET,PORT_POWER,port);
	delay(power*1000);
	d->changed=1;
	return 1;
}
static int configure(struct usbdev *d)
{
	uint32_t in=(uintptr_t)input;
	unsigned size=d->speed==3?64:d->speed>3?512:8;
	prepare(d,3,1);
	endpoint(d,1,4,size,&d->control);
	if (!command(d->hc,in,ADDRESS_DEVICE<<10|d->slot<<24)) return 0;
	delay(10000);
	if (!request(d,0x80,6,0x100,0,8)) return 0;
	if (d->speed<3 && buffer[7]!=size) {
		prepare(d,2,1);
		endpoint(d,1,4,buffer[7],&d->control);
		if (!command(d->hc,in,EVALUATE_CONTEXT<<10|d->slot<<24)) return 0;
	}
	if (!request(d,0x80,6,0x200,0,9)) return 0;
	unsigned total=buffer[2]|buffer[3]<<8;
	if (total>sizeof(buffer)) total=sizeof(buffer);
	if (!request(d,0x80,6,0x200,0,total)) return 0;
	unsigned value=buffer[5],last=1;
	uint32_t added=1;
	describe(d,total);
	for (unsigned i=0;i<d->pipes;i++) {
		added|=1u<<d->pipe[i].id;
		if (d->pipe[i].id>last) last=d->pipe[i].id;
	}
	if (!d->pipes) return 0;
	prepare(d,added,last);
	for (unsigned i=0;i<d->pipes;i++) {
		struct pipe *p=&d->pipe[i];
		endpoint(d,p->id,p->protocol!=STORAGE?7:p->id&1?6:2,p->size,&p->ring);
		if (p->protocol!=STORAGE) context(d,p->id+1)[0]=p->interval<<16;
	}
	if (!command(d->hc,in,CONFIGURE_ENDPOINT<<10|d->slot<<24) || !request(d,0,9,value,0,0)) return 0;
	for (unsigned i=0;i<d->pipes;i++) {
		struct pipe *p=&d->pipe[i];
		if (p->protocol==STORAGE) continue;
		if (p->protocol==HUB) {
			if (!openhub(d,last)) return 0;
		} else {
			request(d,0x21,11,0,p->interface,0);
			request(d,0x21,10,0,p->interface,0);
		}
		listen(d,p);
	}
	return 1;
}
static void detach(struct usbdev *d)
{
	static const uint8_t released[8];
	for (struct usbdev *child=devices;child<devices+DEVICES;child++)
		if (child->hc && child->parent==d) detach(child);
	for (unsigned i=0;i<d->pipes;i++) {
		if (d->pipe[i].protocol==KEYBOARD) keyboard(&d->pipe[i],released);
		if (d->pipe[i].protocol==MOUSE) mousemove(0,0,0,0);
	}
	usbdisk_remove(d-devices);
	command(d->hc,0,DISABLE_SLOT<<10|d->slot<<24);
	d->hc->slots[d->slot]=0;
	d->hc=0;
}
static void attach(struct controller *h,struct usbdev *parent,unsigned port,unsigned speed)
{
	struct usbdev *d=devices;
	while (d<devices+DEVICES && d->hc) d++;
	if (d==devices+DEVICES || (parent && parent->depth==5) || !command(h,0,ENABLE_SLOT<<10)) return;
	__builtin_memset(d,0,sizeof(*d));
	d->hc=h; d->slot=h->slot; d->speed=speed; d->port=d->root=port;
	if (parent) {
		d->parent=parent; d->root=parent->root; d->depth=parent->depth+1;
		d->route=parent->route|port<<(4*parent->depth);
		if (speed<3) d->translator=parent->speed==3?parent->slot|port<<8:parent->translator;
	}
	empty(&d->control);
	h->slots[d->slot]=(uintptr_t)d->context;
	if (!configure(d)) { detach(d); return; }
	for (unsigned i=0;i<d->pipes;i++) if (d->pipe[i].protocol==STORAGE) {
		usbdisk_add(d-devices,request(d,0xa1,0xfe,0,d->pipe[i].interface,1)?buffer[0]+1:1);
		return;
	}
}
static void rootport(struct controller *h,unsigned port)
{
	uint32_t off=h->operational+0x3f0+16*port,s;
	delay(100000);
	s=rd(h,off);
	if (!(s&1)) return;
	if (!(s&2)) {
		wr(h,off,(s&PORT_KEEP)|1u<<4);
		if (!settle(h,off,1u<<21,1u<<21)) return;
		delay(10000);
		s=rd(h,off);
	}
	wr(h,off,(s&PORT_KEEP)|PORT_CHANGES);
	if (s&2) attach(h,0,port,(s>>10)&15);
}
static void unplug(struct controller *h,struct usbdev *parent,unsigned port)
{
	for (struct usbdev *d=devices;d<devices+DEVICES;d++)
		if (d->hc==h && d->parent==parent && d->port==port) detach(d);
}
static void rescan(struct controller *h)
{
	h->changed=0;
	for (unsigned port=1;port<=h->ports && h->base;port++) {
		uint32_t off=h->operational+0x3f0+16*port,s=rd(h,off);
		if ((s&1)==h->connected[port] && !(s&1u<<17)) continue;
		wr(h,off,(s&PORT_KEEP)|PORT_CHANGES);
		unplug(h,0,port);
		h->connected[port]=s&1;
		if (s&1) rootport(h,port);
	}
}
static void hubscan(struct usbdev *hub)
{
	hub->changed=0;
	for (unsigned port=1;port<=hub->ports && hub->hc->base;port++) {
		uint32_t s=portstatus(hub,port);
		if (!(s>>NEW_CONNECTION&1)) continue;
		feature(hub,CLEAR,NEW_CONNECTION,port);
		unplug(hub->hc,hub,port);
		if (!(s&1)) continue;
		delay(100000);
		feature(hub,SET,PORT_RESET,port);
		for (int i=0;i<50 && !(s>>NEW_RESET&1);i++) { delay(10000); s=portstatus(hub,port); }
		feature(hub,CLEAR,NEW_RESET,port);
		delay(10000);
		if (s&2) attach(hub->hc,hub,port,s&1u<<9?2:s&1u<<10?3:1);
	}
}
static void handoff(struct controller *h,uint32_t off)
{
	for (uint32_t next=off;next;off+=next) {
		uint32_t cap=rd(h,off);
		next=(cap>>8&255)*4;
		if ((cap&255)!=1) continue;
		wr(h,off,cap|1u<<24);
		settle(h,off,1u<<16,0);
		wr(h,off+4,(rd(h,off+4)&0x000e1feeu)|0xe0000000u);
	}
}
static int start(struct controller *h,const struct pcidev *dev)
{
	uint32_t lo=pciread(dev,16);
	h->base=lo&~15u;
	if ((lo&6)==4) h->base|=(uint64_t)pciread(dev,20)<<32;
	if ((lo&1) || !h->base || !physical_window(h->base+0xffff,1)) return 0;
	pcicommand(dev,6);
	uint32_t shape=rd(h,4),limits=rd(h,8),features=rd(h,16),op;
	op=h->operational=rd(h,0)&255;
	h->doorbell=rd(h,20)&~3u; h->runtime=rd(h,24)&~31u;
	h->ports=shape>>24; h->stride=features&4?64:32;
	handoff(h,(features>>16)*4);
	wr(h,op,rd(h,op)&~1u);
	if (!settle(h,op+4,1,1)) return 0;
	wr(h,op,2);
	if (!settle(h,op,2,0) || !settle(h,op+4,1u<<11,0)) return 0;
	unsigned pages=(limits>>21&31)<<5|limits>>27;
	if (pages>512 || !(rd(h,op+8)&1)) return 0;
	for (unsigned i=0;i<pages;i++) {
		h->scratch[i]=alloc_page();
		if (!h->scratch[i] || (!(features&1) && h->scratch[i]>>32)) return 0;
		__builtin_memset(physical_window(h->scratch[i],0),0,4096);
	}
	if (pages) h->slots[0]=(uintptr_t)h->scratch;
	unsigned slots=shape&255;
	wr(h,op+0x38,slots<DEVICES?slots:DEVICES);
	wr64(h,op+0x30,(uintptr_t)h->slots);
	empty(&h->command);
	wr64(h,op+0x18,(uintptr_t)h->command.trb|1);
	h->cycle=1;
	h->segment.base=(uintptr_t)h->event; h->segment.size=EVENTS;
	wr(h,h->runtime+0x28,1);
	wr64(h,h->runtime+0x38,(uintptr_t)h->event);
	wr64(h,h->runtime+0x30,(uintptr_t)&h->segment);
	wr(h,op,1);
	if (!settle(h,op+4,1,0)) return 0;
	for (unsigned port=1;port<=h->ports;port++) {
		uint32_t off=op+0x3f0+16*port,s=rd(h,off);
		if (!(s&1u<<9)) wr(h,off,(s&PORT_KEEP)|1u<<9);
	}
	delay(100000);
	return 1;
}
int usb_start(void)
{
	for (const struct pcidev *d=pcifind(0x0c0330,0);d && count<CONTROLLERS;d=pcifind(0x0c0330,d)) {
		struct controller *h=&controllers[count++];
		if (start(h,d)) rescan(h);
		else h->base=0;
	}
	return count;
}
void usb_poll(void)
{
	for (struct controller *h=controllers;h<controllers+count;h++) {
		if (!h->base) continue;
		events(h,0);
		if (h->changed) rescan(h);
	}
	for (struct usbdev *d=devices;d<devices+DEVICES;d++) {
		if (d->hc && d->hc->base && d->changed) hubscan(d);
		for (unsigned i=0;d->hc && d->hc->base && i<d->pipes;i++) {
			struct pipe *p=&d->pipe[i];
			if (!p->halted) continue;
			p->halted=0;
			if (restart(d,&p->ring,p->id)) listen(d,p);
		}
	}
	usbdisk_poll();
	if (repeat && kernel_ticks()>=repeat_at) {
		if (repeat&128) keybyte(0xe0);
		keybyte(repeat&127);
		repeat_at=kernel_ticks()+3;
	}
}
int usb_present(unsigned protocol)
{
	for (struct usbdev *d=devices;d<devices+DEVICES;d++)
		for (unsigned i=0;d->hc && i<d->pipes;i++)
			if (d->pipe[i].protocol==protocol) return 1;
	return 0;
}
