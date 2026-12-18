#include "k.h"
#include "lwip/init.h"
#include "lwip/netif.h"
#include "lwip/etharp.h"
#include "lwip/timeouts.h"
#include "lwip/dhcp.h"
#include "lwip/prot/dhcp.h"
#include "lwip/dns.h"
#include "lwip/tcp.h"
#include "lwip/udp.h"
#include "lwip/raw.h"
#include "lwip/inet_chksum.h"
#include "netif/ethernet.h"
#include <string.h>
static struct netif nic;
static uchar rx[8192 + 16 + 1536] __attribute__((aligned(256)));
static uchar tx[4][1536] __attribute__((aligned(16)));
static uint io, rxpos, txnext, rxframes, txframes, drops;
int ethernet;
static uint irqline = 16;
static int rxpending;
static uint rd32(ushort p)
{
	uint v;
	asm volatile ("inl %1,%0":"=a" (v):"d"(p));
	return v;
}

static void wr32(ushort p, uint v)
{
	asm volatile ("outl %0,%1"::"a" (v), "d"(p));
}

static ushort rd16(ushort p)
{
	ushort v;
	asm volatile ("inw %1,%0":"=a" (v):"d"(p));
	return v;
}

static void wr16(ushort p, ushort v)
{
	asm volatile ("outw %0,%1"::"a" (v), "d"(p));
}

void netirq(uint line)
{
    if(line!=irqline)return;
    ushort status=rd16(io+0x3e);
    if(status){
        rxpending=1;
        wr16(io+0x3e,status);
    }
}

static err_t sendframe(struct netif *n, struct pbuf *p)
{
	(void) n;
	uint slot = txnext % 4, len = p->tot_len;
	if (len < 14 || len > 1514)
		return ERR_BUF;
	if (!(rd32(io + 0x10 + 4 * slot) & 0x2000))
		return ERR_MEM;
	if (pbuf_copy_partial(p, tx[slot], len, 0) != len)
		return ERR_BUF;
	if (len < 60) {
		memset(tx[slot] + len, 0, 60 - len);
		len = 60;
	}
	asm volatile ("":::"memory");
	wr32(io + 0x10 + 4 * slot, len);
	txnext++;
	txframes++;
	return ERR_OK;
}

static err_t iface(struct netif *n)
{
	n->name[0] = 'e';
	n->name[1] = 't';
	n->hwaddr_len = 6;
	for (int i = 0; i < 6; i++)
		n->hwaddr[i] = in(io + i);
	n->mtu = 1500;
	n->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP | NETIF_FLAG_ETHERNET;
	n->output = etharp_output;
	n->linkoutput = sendframe;
	return ERR_OK;
}

void netinit(void)
{
	lwip_init();
	for (uint dev = 0; dev < 32; dev++) {
		uint cfg = 0x80000000 | (dev << 11);
		wr32(0xcf8, cfg);
		if (rd32(0xcfc) != 0x813910ec)
			continue;
		wr32(0xcf8, cfg + 16);
		uint bar = rd32(0xcfc);
		if (!(bar & 1) || (bar & ~3u) < 0x100 || (bar & ~3u) > 0xff00)
			return;
		io = bar & ~3u;
		wr32(0xcf8, cfg + 4);
		wr16(0xcfc, rd16(0xcfc) | 5);
		out(io + 0x52, 0);
		out(io + 0x37, 16);
		int timeout = 100000;
		while ((in(io + 0x37) & 16) && --timeout);
		if (!timeout)
			return;
		wr16(io + 0x3c, 0);
		wr32(io + 0x30, (uint) rx);
		for (int i = 0; i < 4; i++)
			wr32(io + 0x20 + 4 * i, (uint) tx[i]);
		out(io + 0x37, 12);
		wr32(io + 0x44, 0x8a);
		wr32(io + 0x40, 0x03000700);
		wr16(io + 0x3e, 0xffff);

		if (!netif_add(&nic, 0, 0, 0, 0, iface, ethernet_input))
			return;
		netif_set_default(&nic);
		netif_set_up(&nic);
		if(!(in(io+0x58)&4))netif_set_link_up(&nic);
		wr32(0xcf8, cfg + 0x3c);
        uint line = rd32(0xcfc) & 255;
        if (line >= 3 && line < 16) {
            irqline = line;
            ushort pic = line < 8 ? 0x21 : 0xa1;
            out(pic, in(pic) & ~(1u << (line % 8)));
            if(line >= 8) out(0x21, in(0x21) & ~4u);
            wr16(io+0x3c, 5);
        }
        ethernet = 1;
		return;
	}
}

void netpoll(void)
{
	netif_poll_all();
	sys_check_timeouts();
	if(ticks%10==0)socktimeouts();
	if (!ethernet)
		return;
	if((ticks%10)==0){int link=!(in(io+0x58)&4);if(link&&!netif_is_link_up(&nic))netif_set_link_up(&nic);else if(!link&&netif_is_link_up(&nic))netif_set_link_down(&nic);}
	/* Defer protocol callbacks to the PIT. Recover a missed IRQ every 100 ms. */
    if(irqline!=16&&!rxpending&&ticks%10)return;
    rxpending=0;
    for (int packet = 0; packet < 8 && !(in(io + 0x37) & 1); packet++) {
		asm volatile ("":::"memory");
		ushort *h = (void *) (rx + rxpos);
		uint size = h[1];
		if (size == 0xfff0)
			break;
		if (size < 4 || size > 1518) {
			drops++;
			out(io + 0x37, 4);
			wr32(io + 0x30, (uint) rx);
			rxpos = 0;
			out(io + 0x37, 12);
			wr32(io + 0x44, 0x8a);
			break;
		}
		if ((h[0] & 1) && size >= 18) {
			struct pbuf *p = pbuf_alloc(PBUF_RAW, size - 4, PBUF_POOL);
			if (p) {
				pbuf_take(p, rx + rxpos + 4, size - 4);
				rxframes++;
				if (nic.input(p, &nic) != ERR_OK)
					pbuf_free(p);
			} else
				drops++;
		} else
			drops++;
		rxpos = ((rxpos + size + 7) & ~3u) % 8192;
		wr16(io + 0x38, rxpos - 16);
	}
	rxpending=!(in(io+0x37)&1);
    if(irqline==16)wr16(io + 0x3e, rd16(io + 0x3e));
}

struct conn {
	int refs, kind, state, eof;
	uint deadline;
	struct tcp_pcb *t;
	struct udp_pcb *u;
	struct raw_pcb *r;
	struct pbuf *pending;
	ip_addr_t peer;
	ushort port, seq;uint senttick,rtt,ttl;
};
static struct conn con[NETSLOTS];
static void received(void *arg, struct udp_pcb *u, struct pbuf *p, const ip_addr_t *ip, u16_t port)
{
	struct conn *c = arg;
	(void) u;
	if (c->pending || !ip_addr_cmp(ip, &c->peer) || port != c->port) {
		pbuf_free(p);
		return;
	}
	c->pending = p;
	wakeio();
}

static err_t tcpin(void *arg, struct tcp_pcb *t, struct pbuf *p, err_t e)
{
	struct conn *c = arg;
	(void) t;
	(void) e;
	if (!p)
		c->eof = 1;
	else if (c->pending)
		pbuf_cat(c->pending,p);
	else
		c->pending = p;
	wakeio();
	return ERR_OK;
}

static err_t acked(void *arg, struct tcp_pcb *t, u16_t bytes)
{
	(void) arg;
	(void) t;
	(void) bytes;
	wakeio();
	return ERR_OK;
}

static err_t polltcp(void *arg, struct tcp_pcb *t)
{
	(void) arg;
	(void) t;
	wakeio();
	return ERR_OK;
}

static err_t connected(void *arg, struct tcp_pcb *t, err_t e)
{
	struct conn *c = arg;
	(void) t;
	c->state = e == ERR_OK ? 2 : -1;
	wakeio();
	return ERR_OK;
}

static void tcperror(void *arg, err_t e)
{
	struct conn *c = arg;
	(void) e;
	c->t = 0;
	c->state = -1;
	wakeio();
}

static u8_t echo(void *arg, struct raw_pcb *r, struct pbuf *p, const ip_addr_t *ip)
{
	struct conn *c = arg;
	(void) r;
	if (!ip_addr_cmp(ip, &c->peer))
		return 0;
	uchar h[8];
	uint off = (pbuf_get_at(p, 0) & 15) * 4;
	if (off < 20 || pbuf_copy_partial(p, h, 8, off) != 8 || h[0] || h[1] || h[4] != 0x4d
	    || h[5] != (uint) (c - con) || ((uint) h[6] * 256 + h[7]) != c->seq)
		return 0;
	uint ttl=pbuf_get_at(p,8);
	if (pbuf_remove_header(p, off))
		return 0;
	if (!inet_chksum_pbuf(p) && !c->pending){c->ttl=ttl;c->rtt=ticks-c->senttick;
		c->pending = p;}
	else
		pbuf_free(p);
	wakeio();
	return 1;
}

static void disposed(u8_t id, void *arg)
{
	(void) id;
	if (arg)
		((struct conn *) arg)->t = 0;
}
static const struct tcp_ext_arg_callbacks life = {.destroy = disposed };

static void disconnect(struct conn *c)
{
	if (c->t) {
		tcp_ext_arg_set(c->t, 0, 0);
		tcp_sent(c->t, 0);
		tcp_poll(c->t, 0, 0);
		tcp_arg(c->t, 0);
		tcp_recv(c->t, 0);
		tcp_err(c->t, 0);
		if (c->state != 2 || tcp_close(c->t) != ERR_OK)
			tcp_abort(c->t);
	}
	if (c->u)
		udp_remove(c->u);
	if (c->r)
		raw_remove(c->r);
	if (c->pending)
		pbuf_free(c->pending);
	memset(c, 0, sizeof(*c));
}

int netopen(int id)
{
	if (id >= NTCP && id <= NICMP) {
		for (int i = 0; i < NETSLOTS; i++)
			if (!con[i].refs) {
				struct conn *c = con + i;
				c->kind = id;
				c->refs = 1;
				if (netdir(i, id, 1) < 0) {
					disconnect(c);
					return -1;
				}
				return i;
			}
		return -1;
	}
	if (id >= NEND) {
		int i = (id - NEND) / NFIELDS;
		if (i >= NETSLOTS || !con[i].refs)
			return -1;
		con[i].refs++;
		return i;
	}
	return -2;
}

void netclose(int slot)
{
	if (slot >= 0 && slot < NETSLOTS && con[slot].refs && !--con[slot].refs) {
		netdir(slot, con[slot].kind, 0);
		disconnect(con + slot);
	}
}

static void addr(struct buf *b, const ip_addr_t *ip)
{
	char s[16];
	word(b, ip4addr_ntoa_r(ip, s, sizeof(s)));
}

void netinfo(struct buf *b)
{
	field(b, "interfaces", ethernet);
	if (ethernet) {
		word(b, "driver rtl8139\n");
		field(b, "rx_frames", rxframes);
		field(b, "tx_frames", txframes);
		field(b, "rx_dropped", drops);
		uint live = 0;
		for (int i = 0; i < NETSLOTS; i++)
			live += !!con[i].refs;
		field(b, "connections", live);
	}
}

static int parseport(const char *s)
{
	uint p = 0;
	if (!*s)
		return -1;
	while (*s) {
		if (*s < '0' || *s > '9')
			return -1;
		p = p * 10 + *s++ - '0';
		if (p > 65535)
			return -1;
	}
	return p ? (int)p : -1;
}

static int ctl(struct conn *c, char *s)
{
	if (strncmp(s, "connect ", 8) || c->state)
		return -1;
	s += 8;
	char *p = s;
	while (*p && *p != '!')
		p++;
	if (!*p)
		return -1;
	*p++ = 0;
	int port = parseport(p);
	if (port < 0 || !ip4addr_aton(s, &c->peer) || !c->peer.addr)
		return -1;
	c->port = port;
	if (c->kind == NTCP) {
		c->t = tcp_new();
		if (!c->t)
			return -1;
		tcp_ext_arg_set_callbacks(c->t, 0, &life);
		tcp_ext_arg_set(c->t, 0, c);
		tcp_sent(c->t, acked);
		tcp_poll(c->t, polltcp, 2);
		tcp_arg(c->t, c);
		tcp_err(c->t, tcperror);
		tcp_recv(c->t, tcpin);
		c->state = 1;
		if (tcp_connect(c->t, &c->peer, port, connected) != ERR_OK) {
			c->state = -1;
			return -1;
		}
	}
	if (c->kind == NUDP) {
		c->u = udp_new();
		if (!c->u)
			return -1;
		if (udp_connect(c->u, &c->peer, port) != ERR_OK) {
			udp_remove(c->u);
			c->u = 0;
			return -1;
		}
		udp_recv(c->u, received, c);
		c->state = 2;
	}
	if (c->kind == NICMP) {
		c->r = raw_new(1);
		if (!c->r)
			return -1;
		raw_recv(c->r, echo, c);
		c->state = 2;
	}
	c->deadline = ticks + 1000;
	return 0;
}

static int netwait(struct conn *c)
{
	return retryat(c->deadline);
}

static int data(struct conn *c, int wr, char *d, uint n)
{
	if (!c || !c->state || c->state < 0)
		return -1;
	if (c->state == 1 || (!wr && !c->pending && !c->eof)) {
		if ((int) (ticks - c->deadline) >= 0)
			return -1;
		return netwait(c);
	}
	if (!wr) {
		if (!c->pending)
			return 0;
		uint m = c->pending->tot_len;
		if (n > m)
			n = m;
		pbuf_copy_partial(c->pending, d, n, 0);
		if (c->kind == NTCP) {
			c->pending = pbuf_free_header(c->pending,n);
			if(c->t)tcp_recved(c->t,n);
		} else {
			pbuf_free(c->pending);
			c->pending = 0;
		}
		c->deadline = ticks + 1000;
		return n;
	}
	if (c->kind == NTCP && !c->t)
		return -1;
	if (c->t) {
		uint m = tcp_sndbuf(c->t);
		if (n > m)
			n = m;
		if (!n)
			return (int) (ticks - c->deadline) >= 0 ? -1 : netwait(c);
		err_t e = tcp_write(c->t, d, n, TCP_WRITE_FLAG_COPY);
		if (e == ERR_MEM)
			return (int) (ticks - c->deadline) >= 0 ? -1 : netwait(c);
		if (e)
			return -1;
		tcp_output(c->t);
	} else {
		if (n > 1400)
			return -1;
		int h = c->r ? 8 : 0;
		struct pbuf *p = pbuf_alloc(PBUF_TRANSPORT, n + h, PBUF_RAM);
		if (!p)
			return -1;
		uchar *q = p->payload;
		memcpy(q + h, d, n);
		err_t e;
		if (c->r) {
			memset(q, 0, 8);
			q[0] = 8;
			q[4] = 0x4d;
			q[5] = c - con;
			c->senttick=ticks;c->seq++;
			q[6] = c->seq >> 8;
			q[7] = c->seq;
			*(ushort *) (q + 2) = inet_chksum(q, n + 8);
			e = raw_sendto(c->r, p, &c->peer);
		} else
			e = udp_send(c->u, p);
		pbuf_free(p);
		if (e)
			return -1;
	}
	c->deadline = ticks + 1000;
	return n;
}

int netio(int id, int slot, int wr, char *d, uint n, int *pos)
{
	int f = id >= NEND ? (id - NEND) % NFIELDS : -1;
	if (slot >= NETSLOTS || (id >= NEND && (slot < 0 || !con[slot].refs)))
		return -1;
	struct conn *c = slot >= 0 ? con + slot : 0;
	if (f == NDATA)
		return data(c, wr, d, n);
	if (wr) {
		char s[128];
		if (n >= sizeof(s))
			return -1;
		memcpy(s, d, n);
		s[n] = 0;
		if (n && s[n - 1] == '\n')
			s[n - 1] = 0;
		if(id==NIP&&eq(s,"release")){dhcp_release_and_stop(&nic);netif_set_addr(&nic,IP4_ADDR_ANY4,IP4_ADDR_ANY4,IP4_ADDR_ANY4);dns_setserver(0,IP_ADDR_ANY);}
		else if (id == NIP && eq(s, "dhcp")) {
			if ((dhcp_supplied_address(&nic)?dhcp_renew(&nic):dhcp_start(&nic)) != ERR_OK)
				return -1;
		} else if (id == NIP) {
			char *m = s;
			while (*m && *m != ' ')
				m++;
			if (!*m)
				return -1;
			*m++ = 0;
			ip4_addr_t ip, mask;
			if (!ip4addr_aton(s, &ip) || !ip4addr_aton(m, &mask)
			    || !ip4_addr_netmask_valid(mask.addr))
				return -1;
			dhcp_stop(&nic);
			netif_set_addr(&nic, &ip, &mask, IP4_ADDR_ANY4);
		} else if (id == NROUTE || id == NDNS) {
			ip4_addr_t ip;
			if (!ip4addr_aton(s, &ip))
				return -1;
			if (id == NROUTE)
				netif_set_gw(&nic, &ip);
			else
				dns_setserver(0, &ip);
		} else if (f == NCTL && c && eq(s, "shutdown")) {
			if (c->state == 1)
				return (int) (ticks - c->deadline) < 0 ? netwait(c) : -1;
			if (!c->t || tcp_shutdown(c->t, 0, 1) != ERR_OK)
				return -1;
		} else if (f != NCTL || !c || ctl(c, s) < 0)
			return -1;
		return n;
	}
	char text[256];
	struct buf b = { text, 0, sizeof(text) };
	if (id == NADDR) {
		const char *h = "0123456789abcdef";
		for (int i = 0; i < 6; i++) {
			char byte[] = { h[nic.hwaddr[i] >> 4], h[nic.hwaddr[i] & 15], 0 };
			if (i)
				word(&b, ":");
			word(&b, byte);
		}
	} else if (id == NSTATS) {
		netinfo(&b);
	} else if(id==NTYPE){word(&b,"ethernet");} else if (id == NSTATUS) {
		word(&b, (in(io + 0x58) & 4) ? "link down" : "link up");
		struct dhcp *lease=netif_dhcp_data(&nic);
		int state=lease?lease->state:DHCP_STATE_OFF;
		word(&b,state==DHCP_STATE_BOUND?"\nlease bound":
		        state==DHCP_STATE_RENEWING?"\nlease renewing":
		        state==DHCP_STATE_REBINDING?"\nlease rebinding":"\nlease unbound");
	} else if (id == NIP) {
		addr(&b, &nic.ip_addr);
		word(&b, " ");
		addr(&b, &nic.netmask);
	} else if (id == NROUTE)
		addr(&b, &nic.gw);
	else if (id == NDNS)
		addr(&b, dns_getserver(0));
	else if (id >= NTCP && id <= NICMP)
		num(&b, slot);
	else if(f==NSTATE&&c->kind==NICMP&&c->ttl){field(&b,"ttl",c->ttl);field(&b,"rtt_ticks",c->rtt);}
	else if (f == NSTATE || f == NCTL)
		word(&b,
		     c->state < 0 ? "error" : c->state == 0 ? "idle" : c->state ==
		     1 ? "connecting" : c->eof ? "peer-closed" : "connected");
	else if (f == NLOCAL || f == NREMOTE) {
		addr(&b, f == NLOCAL ? &nic.ip_addr : &c->peer);
		word(&b, "!");
		num(&b,
		    f == NREMOTE ? c->port : c->t ? c->t->local_port : c->u ? c->u->local_port : 0);
	} else
		return -1;
	word(&b, "\n");
	if (*pos >= b.n)
		return 0;
	if (n > (uint) (b.n - *pos))
		n = b.n - *pos;
	memcpy(d, text + *pos, n);
	*pos += n;
	return n;
}
