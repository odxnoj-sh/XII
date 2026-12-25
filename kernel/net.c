#include "k.h"
#include "kernel/nic.h"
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
static struct card { const struct nic *hw; uchar mac[6]; uint line; } cards[4], *active;
static uint cardcount;
static uchar frame[NIC_FRAME + 4];
static uint rxframes, txframes, drops;
int ethernet;
static int rxpending;

static err_t sendframe(struct netif *n, struct pbuf *p)
{
	static uchar buf[NIC_FRAME];
	uint len = p->tot_len;
	(void) n;
	if (len < 14 || len > 1514 || pbuf_copy_partial(p, buf, len, 0) != len)
		return ERR_BUF;
	if (len < 60) {
		memset(buf + len, 0, 60 - len);
		len = 60;
	}
	if (active->hw->send(buf, len) < 0)
		return ERR_MEM;
	txframes++;
	return ERR_OK;
}

static err_t iface(struct netif *n)
{
	n->name[0] = 'e';
	n->name[1] = 't';
	n->hwaddr_len = 6;
	n->mtu = 1500;
	n->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP | NETIF_FLAG_ETHERNET;
	n->output = etharp_output;
	n->linkoutput = sendframe;
	return ERR_OK;
}

static void attach(const struct pcidev *d)
{
	struct card *c = cards + cardcount;
	if (cardcount == sizeof(cards) / sizeof(*cards))
		return;
	for (const struct nic *const *n = nics; *n && !c->hw; n++) {
		int used = 0;
		for (uint i = 0; i < cardcount; i++)
			used |= cards[i].hw == *n;
		if (!used && (*n)->start(d, c->mac) == 0)
			c->hw = *n;
	}
	if (!c->hw)
		return;
	cardcount++;
	uint line = pciread(d, 0x3c) & 255;
	if (line >= 3 && line < 16) {
		c->line = line;
		ushort pic = line < 8 ? 0x21 : 0xa1;
		out(pic, in(pic) & ~(1u << (line % 8)));
		if (line >= 8)
			out(0x21, in(0x21) & ~4u);
	}
}

static void choose(void)
{
	struct card *best = 0;
	for (struct card *c = cards; c < cards + cardcount && !best; c++)
		if (c->hw->link())
			best = c;
	if (best == active && netif_is_link_up(&nic))
		return;
	if (netif_is_link_up(&nic))
		netif_set_link_down(&nic);
	if (best)
		active = best;
	memcpy(nic.hwaddr, active->mac, 6);
	if (best)
		netif_set_link_up(&nic);
}

void netinit(void)
{
	lwip_init();
	for (uint class = 0x020000; class <= 0x028000; class += 0x8000)
		for (const struct pcidev *d = pcifind(class, 0); d; d = pcifind(class, d))
			attach(d);
	if (!cardcount)
		return;
	active = cards;
	if (!netif_add(&nic, 0, 0, 0, 0, iface, ethernet_input))
		return;
	netif_set_default(&nic);
	netif_set_up(&nic);
	ethernet = 1;
	choose();
}

void netdrain(void)
{
	int n = 0;
	if (!ethernet)
		return;
	for (int packet = 0; packet < PBUF_POOL_SIZE && (n = active->hw->receive(frame)); packet++) {
		struct pbuf *p = n > 0 ? pbuf_alloc(PBUF_RAW, n, PBUF_POOL) : 0;
		if (!p) {
			drops++;
			continue;
		}
		pbuf_take(p, frame, n);
		rxframes++;
		if (nic.input(p, &nic) != ERR_OK)
			pbuf_free(p);
	}
	rxpending = !!n;
}

void netirq(uint line)
{
	for (struct card *c = cards; c < cards + cardcount; c++)
		if (line && c->line == line && c->hw->interrupt() && c == active)
			netdrain();
}

void netpoll(void)
{
	netif_poll_all();
	sys_check_timeouts();
	if (ticks % 10 == 0)
		socktimeouts();
	if (!ethernet)
		return;
	if (ticks % 10 == 0) {
		for (struct card *c = cards; c < cards + cardcount; c++)
			c->hw->interrupt();
		choose();
	}
	if (!active->line || rxpending || ticks % 10 == 0)
		netdrain();
}

struct conn {
	int refs, kind, state, eof;
	uint deadline;
	struct tcp_pcb *t;
	struct udp_pcb *u;
	struct raw_pcb *r;
	struct inflow in;
	ip_addr_t peer;
	ushort port, seq;uint senttick,rtt,ttl;
};
static struct conn con[NETSLOTS];

void inflow_add(struct inflow *q, struct pbuf *p)
{
	struct pbuf *last = q->count ? q->part[(q->head + q->count - 1) % INFLOW_PARTS] : 0;
	if (last && last->tot_len + p->tot_len <= 0xffff)
		pbuf_cat(last, p);
	else
		q->part[(q->head + q->count++) % INFLOW_PARTS] = p;
}

uint inflow_take(struct inflow *q, char *d, uint n)
{
	struct pbuf **p = q->part + q->head;
	if (n > (*p)->tot_len)
		n = (*p)->tot_len;
	pbuf_copy_partial(*p, d, n, 0);
	*p = pbuf_free_header(*p, n);
	if (!*p) {
		q->head = (q->head + 1) % INFLOW_PARTS;
		q->count--;
	}
	return n;
}

uint inflow_drop(struct inflow *q)
{
	uint n = 0;
	for (; q->count; q->count--) {
		n += q->part[q->head]->tot_len;
		pbuf_free(q->part[q->head]);
		q->head = (q->head + 1) % INFLOW_PARTS;
	}
	return n;
}

static void received(void *arg, struct udp_pcb *u, struct pbuf *p, const ip_addr_t *ip, u16_t port)
{
	struct conn *c = arg;
	(void) u;
	if (c->in.count || !ip_addr_cmp(ip, &c->peer) || port != c->port) {
		pbuf_free(p);
		return;
	}
	inflow_add(&c->in, p);
	wakeio();
}

static err_t tcpin(void *arg, struct tcp_pcb *t, struct pbuf *p, err_t e)
{
	struct conn *c = arg;
	(void) t;
	(void) e;
	if (!p)
		c->eof = 1;
	else
		inflow_add(&c->in, p);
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
	if (!inet_chksum_pbuf(p) && !c->in.count){c->ttl=ttl;c->rtt=ticks-c->senttick;
		inflow_add(&c->in, p);}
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
	inflow_drop(&c->in);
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

void netaddress(struct buf *b, const void *ip)
{
	char s[16];
	word(b, ip4addr_ntoa_r(ip, s, sizeof(s)));
}

const char *netdriver(void)
{
	return active->hw->name;
}

void netinfo(struct buf *b)
{
	field(b, "interfaces", ethernet);
	if (ethernet) {
		word(b, "driver ");
		word(b, active->hw->name);
		word(b, "\n");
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
	if (c->state == 1 || (!wr && !c->in.count && !c->eof)) {
		if ((int) (ticks - c->deadline) >= 0)
			return -1;
		return netwait(c);
	}
	if (!wr) {
		if (!c->in.count)
			return 0;
		n = inflow_take(&c->in, d, n);
		if (c->kind != NTCP)
			inflow_drop(&c->in);
		else if (c->t)
			tcp_recved(c->t, n);
		c->deadline = ticks + 1000;
		return n;
	}
	if (c->kind == NTCP && !c->t)
		return -1;
	if (c->t) {
		uint m = tcp_sndbuf(c->t);
		if (m > 0xffff)
			m = 0xffff;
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

const struct nic *netwifi(void)
{
	for (struct card *c = cards; c < cards + cardcount; c++)
		if (c->hw->text)
			return c->hw;
	return 0;
}

static int copyout(const char *text, uint len, char *d, uint n, int *pos)
{
	if ((uint) *pos >= len)
		return 0;
	if (n > len - *pos)
		n = len - *pos;
	memcpy(d, text + *pos, n);
	*pos += n;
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
		char s[256];
		if (n >= sizeof(s))
			return -1;
		memcpy(s, d, n);
		s[n] = 0;
		if (n && s[n - 1] == '\n')
			s[n - 1] = 0;
		if (id == NWIFI) {
			int rc = netwifi()->control(s);
			return rc ? rc : (int) n;
		}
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
	if (id == NWIFI) {
		static char list[8192];
		return copyout(list, netwifi()->text(list, sizeof(list)), d, n, pos);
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
	} else if(id==NTYPE){word(&b,active->hw->text?"wifi":"ethernet");} else if (id == NSTATUS) {
		word(&b, netif_is_link_up(&nic) ? "link up" : "link down");
		struct dhcp *lease=netif_dhcp_data(&nic);
		int state=lease?lease->state:DHCP_STATE_OFF;
		word(&b,state==DHCP_STATE_BOUND?"\nlease bound":
		        state==DHCP_STATE_RENEWING?"\nlease renewing":
		        state==DHCP_STATE_REBINDING?"\nlease rebinding":"\nlease unbound");
	} else if (id == NIP) {
		netaddress(&b, &nic.ip_addr);
		word(&b, " ");
		netaddress(&b, &nic.netmask);
	} else if (id == NROUTE)
		netaddress(&b, &nic.gw);
	else if (id == NDNS)
		netaddress(&b, dns_getserver(0));
	else if (id >= NTCP && id <= NICMP)
		num(&b, slot);
	else if(f==NSTATE&&c->kind==NICMP&&c->ttl){field(&b,"ttl",c->ttl);field(&b,"rtt_ticks",c->rtt);}
	else if (f == NSTATE || f == NCTL)
		word(&b,
		     c->state < 0 ? "error" : c->state == 0 ? "idle" : c->state ==
		     1 ? "connecting" : c->eof ? "peer-closed" : "connected");
	else if (f == NLOCAL || f == NREMOTE) {
		netaddress(&b, f == NLOCAL ? &nic.ip_addr : &c->peer);
		word(&b, "!");
		num(&b,
		    f == NREMOTE ? c->port : c->t ? c->t->local_port : c->u ? c->u->local_port : 0);
	} else
		return -1;
	word(&b, "\n");
	return copyout(text, b.n, d, n, pos);
}
