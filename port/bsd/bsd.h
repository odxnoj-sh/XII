#ifndef XII_BSD_H
#define XII_BSD_H
#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
#include <limits.h>

typedef uint8_t u_int8_t;
typedef uint16_t u_int16_t;
typedef uint32_t u_int32_t;
typedef uint64_t u_int64_t;
typedef _Bool bool;
#define true 1
#define false 0
typedef unsigned char u_char, uchar;
typedef unsigned short u_short;
typedef unsigned int u_int, uint;
typedef unsigned long u_long;
typedef char *caddr_t;
typedef long ssize_t;
typedef long time_t;
typedef long suseconds_t;
struct timeval { long tv_sec, tv_usec; };
#define timerclear(t) ((t)->tv_sec = (t)->tv_usec = 0)
#define timerisset(t) ((t)->tv_sec || (t)->tv_usec)
#define timercmp(a, b, op) ((a)->tv_sec == (b)->tv_sec ? (a)->tv_usec op (b)->tv_usec : (a)->tv_sec op (b)->tv_sec)
#define timeradd(a, b, r) do { (r)->tv_sec = (a)->tv_sec + (b)->tv_sec; (r)->tv_usec = (a)->tv_usec + (b)->tv_usec; if ((r)->tv_usec >= 1000000) { (r)->tv_sec++; (r)->tv_usec -= 1000000; } } while (0)
#define timersub(a, b, r) do { (r)->tv_sec = (a)->tv_sec - (b)->tv_sec; (r)->tv_usec = (a)->tv_usec - (b)->tv_usec; if ((r)->tv_usec < 0) { (r)->tv_sec--; (r)->tv_usec += 1000000; } } while (0)

#define __packed __attribute__((packed))
#define __aligned(n) __attribute__((aligned(n)))
#define __unused __attribute__((unused))
#define __func__ __FUNCTION__
#define KERNEL_ASSERT_LOCKED() ((void)0)
#define KERNEL_LOCK() ((void)0)
#define KERNEL_UNLOCK() ((void)0)
#define NET_ASSERT_LOCKED() ((void)0)
#define KASSERT(e) ((e) ? (void)0 : panic(#e))
#define KASSERTMSG(e, ...) KASSERT(e)
#define CTASSERT(e) _Static_assert(e, #e)
#define nitems(a) (sizeof(a) / sizeof((a)[0]))
#define howmany(x, y) (((x) + ((y) - 1)) / (y))
#define roundup(x, y) ((((x) + ((y) - 1)) / (y)) * (y))
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define NBBY 8
#define setbit(a, i) ((a)[(i) / NBBY] |= 1 << ((i) % NBBY))
#define clrbit(a, i) ((a)[(i) / NBBY] &= ~(1 << ((i) % NBBY)))
#define isset(a, i) ((a)[(i) / NBBY] & (1 << ((i) % NBBY)))
#define isclr(a, i) (!isset(a, i))
#undef ISSET
#define ISSET(t, f) ((t) & (f))
#define SET(t, f) ((t) |= (f))
#define CLR(t, f) ((t) &= ~(f))
#define ETIMEDOUT 60
#define EPERM 1
#define ENOENT 2
#define EINTR 4
#define EIO 5
#define ENXIO 6
#define E2BIG 7
#define ENOMEM 12
#define EACCES 13
#define EFAULT 14
#define EBUSY 16
#define EEXIST 17
#define ENODEV 19
#define EINVAL 22
#define ENOTTY 25
#define EFBIG 27
#define ENOSPC 28
#define EPROTO 95
#define EWOULDBLOCK 35
#define EAGAIN 35
#define EOPNOTSUPP 45
#define ENOTSUP 91
#define EAFNOSUPPORT 47
#define ENETDOWN 50
#define ENETRESET 52
#define ENOBUFS 55
#define ESTALE 70
#define ECANCELED 88
#define EBADMSG 92
#define ERANGE 34
#define ESRCH 3
#define ENOTCONN 57
#define EJUSTRETURN -2
#define PAGE_SIZE 4096
#define PAGE_MASK 4095
#define PAGE_SHIFT 12
#define __predict_false(e) __builtin_expect(!!(e), 0)
#define __predict_true(e) __builtin_expect(!!(e), 1)
#define ALIGNED_POINTER(p, t) 1

static inline unsigned max(unsigned a, unsigned b) { return a > b ? a : b; }
static inline unsigned min(unsigned a, unsigned b) { return a < b ? a : b; }
static inline int imax(int a, int b) { return a > b ? a : b; }
static inline int imin(int a, int b) { return a < b ? a : b; }
static inline u_long ulmin(u_long a, u_long b) { return a < b ? a : b; }
static inline int flsl(long v) { return v ? 64 - __builtin_clzl(v) : 0; }
static inline int fls(int v) { return v ? 32 - __builtin_clz(v) : 0; }
static inline int abs(int v) { return v < 0 ? -v : v; }
static inline int ffs(int v) { return __builtin_ffs(v); }

#define htole16(x) ((uint16_t)(x))
#define htole32(x) ((uint32_t)(x))
#define htole64(x) ((uint64_t)(x))
#define le16toh(x) ((uint16_t)(x))
#define le32toh(x) ((uint32_t)(x))
#define le64toh(x) ((uint64_t)(x))
#define letoh16 le16toh
#define letoh32 le32toh
#define letoh64 le64toh
#define htobe16(x) __builtin_bswap16(x)
#define htobe32(x) __builtin_bswap32(x)
#define htobe64(x) __builtin_bswap64(x)
#define be16toh htobe16
#define be32toh htobe32
#define be64toh htobe64
#define betoh16 htobe16
#define betoh32 htobe32
#define swap16 htobe16
#define swap32 htobe32
#define swap64 htobe64
#define htons(x) ((uint16_t)htobe16(x))
#define ntohs htons
#define htonl htobe32
#define ntohl htobe32
#define lemtoh16(p) (*(const uint16_t *)(p))
#define lemtoh32(p) (*(const uint32_t *)(p))
#define lemtoh64(p) (*(const uint64_t *)(p))
#define htolem16(p, v) (*(uint16_t *)(p) = (v))
#define htolem32(p, v) (*(uint32_t *)(p) = (v))
#define htolem64(p, v) (*(uint64_t *)(p) = (v))
#define _BYTE_ORDER 1234
#define _LITTLE_ENDIAN 1234
#define _BIG_ENDIAN 4321
#define BYTE_ORDER _BYTE_ORDER
#define LITTLE_ENDIAN _LITTLE_ENDIAN
#define BIG_ENDIAN _BIG_ENDIAN

void *memcpy(void *, const void *, size_t);
void *memmove(void *, const void *, size_t);
void *memset(void *, int, size_t);
int memcmp(const void *, const void *, size_t);
size_t strlen(const char *);
int strcmp(const char *, const char *);
int strncmp(const char *, const char *, size_t);
size_t strlcpy(char *, const char *, size_t);
int vsnprintf(char *, size_t, const char *, va_list);
int snprintf(char *, size_t, const char *, ...) __attribute__((format(printf, 3, 4)));
#define bcopy(s, d, n) memmove(d, s, n)
#define bzero(d, n) memset(d, 0, n)
#define bcmp memcmp
#define explicit_bzero bsd_wipe
#define timingsafe_bcmp bsd_differ
#define printf bsd_printf
#define malloc bsd_malloc
#define free bsd_free
#define log(level, ...) bsd_printf(__VA_ARGS__)
void explicit_bzero(void *, size_t);
int timingsafe_bcmp(const void *, const void *, size_t);
int printf(const char *, ...);
#define panic bsd_panic
void panic(const char *, ...) __attribute__((noreturn));

#define M_WAITOK 1
#define M_NOWAIT 2
#define M_CANFAIL 4
#define M_ZERO 8
#define M_DEVBUF 0
#define M_TEMP 0
#define M_IFADDR 0
void *malloc(size_t, int, int);
void free(void *, int, size_t);
static inline void *mallocarray(size_t n, size_t size, int type, int flags) { return malloc(n * size, type, flags); }

uint32_t arc4random(void);
void arc4random_buf(void *, size_t);
uint32_t arc4random_uniform(uint32_t);

extern int ticks;
#define hz 100
#define cold 0
#define INFSLP UINT64_MAX
#define SEC_TO_NSEC(s) ((s) * 1000000000ULL)
#define MSEC_TO_NSEC(s) ((s) * 1000000ULL)
#define USEC_TO_NSEC(s) ((s) * 1000ULL)
#define USEC_TO_TIMEVAL(us, tv) ((tv)->tv_sec = (us) / 1000000, (tv)->tv_usec = (us) % 1000000)
#define PCATCH 0x100
#define PWAIT 32
#define PZERO 22
#define DELAY(n) delay(n)
void delay(unsigned);
void getmicrouptime(struct timeval *);
#define microuptime getmicrouptime
#define microtime getmicrouptime
#define getmicrotime getmicrouptime
uint64_t getnsecuptime(void);
#define nsecuptime getnsecuptime
time_t getuptime(void);
int ratecheck(struct timeval *, const struct timeval *);
int tsleep_nsec(const volatile void *, int, const char *, uint64_t);
void wakeup(const volatile void *);

#define IPL_NONE 0
#define IPL_SOFTNET 1
#define IPL_NET 1
#define IPL_MPSAFE 0
static inline int splnet(void) { return 0; }
static inline void splx(int s) { (void)s; }
#define splsoftnet splnet
#define splvm splnet
#define splassert(level) ((void)0)

struct rwlock { int held; };
#define RW_WRITE 1
#define RW_INTR 2
void rw_init(struct rwlock *, const char *);
int rw_enter(struct rwlock *, int);
void rw_exit(struct rwlock *);
#define rw_enter_write(l) ((void)rw_enter(l, RW_WRITE))
#define rw_exit_write rw_exit
#define rw_assert_wrlock(l) KASSERT((l)->held)
struct mutex { int unused; };
#define MUTEX_INITIALIZER(ipl) { 0 }
#define mtx_init(m, ipl) ((void)(m))
#define mtx_enter(m) ((void)(m))
#define mtx_leave(m) ((void)(m))
#define MUTEX_ASSERT_LOCKED(m) ((void)(m))
struct refcnt { unsigned r_refs; };
static inline void refcnt_init(struct refcnt *r) { r->r_refs = 1; }
static inline void refcnt_take(struct refcnt *r) { r->r_refs++; }
static inline int refcnt_rele(struct refcnt *r) { return --r->r_refs == 0; }
void refcnt_rele_wake(struct refcnt *);
void refcnt_finalize(struct refcnt *, const char *);

struct timeout { void (*fn)(void *); void *arg; struct timeout *next; int due, pending; };
void timeout_set(struct timeout *, void (*)(void *), void *);
#define timeout_set_proc timeout_set
int timeout_add(struct timeout *, int);
int timeout_add_sec(struct timeout *, int);
int timeout_add_msec(struct timeout *, int);
int timeout_add_usec(struct timeout *, int);
int timeout_del(struct timeout *);
#define timeout_del_barrier timeout_del
#define timeout_pending(t) ((t)->pending)
#define timeout_initialized(t) ((t)->fn != NULL)

struct task { void (*t_func)(void *); void *t_arg; struct task *next; int pending; };
struct taskq;
extern struct taskq *const systq;
#define systqmp systq
struct taskq *taskq_create(const char *, unsigned, int, unsigned);
void task_set(struct task *, void (*)(void *), void *);
int task_add(struct taskq *, struct task *);
int task_del(struct taskq *, struct task *);
#define task_pending(t) ((t)->pending)
#define taskq_barrier(q) ((void)(q))

#include <sys/queue.h>
#include <sys/tree.h>

#define MSIZE 256
#define MCLBYTES 2048
#define MCLSHIFT 11
#define MAXMCLBYTES (64 * 1024)
#define M_EXT 1
#define M_PKTHDR 2
#define M_EOR 4
#define M_MCAST 8
#define M_BCAST 16
#define M_VLANTAG 32
#define M_PROTO1 64
#define M_WAIT 1
#define M_DONTWAIT 2
#define M_COPYALL 1000000000
#define MT_DATA 1
#define MT_HEADER 1
#define PACKET_TAG_DLT 1
#define PACKET_TAG_TIMESTAMP 2
struct ifnet;
struct m_tag { int id; };
struct pkthdr {
	int len;
	void *ph_cookie;
	uint16_t csum_flags, ether_vtag, ph_mss, ph_flowid;
	uint8_t pf[1];
};
struct cluster { int refs; unsigned ext_size; char *ext_buf; };
struct mbuf {
	struct mbuf *m_next, *m_nextpkt;
	char *m_data;
	unsigned m_len;
	short m_type;
	unsigned short m_flags;
	struct pkthdr m_pkthdr;
	struct cluster *m_ext_ref;
	char m_dat[MSIZE - 24 - 8 - 8 - sizeof(struct pkthdr)];
};
_Static_assert(sizeof(struct mbuf) == MSIZE, "mbuf size");
#define m_ext m_ext_ref[0]
#define MLEN sizeof(((struct mbuf *)0)->m_dat)
#define MHLEN MLEN
#define MINCLSIZE (MHLEN + MLEN + 1)
#define mtod(m, t) ((t)((m)->m_data))
struct mbuf *m_get(int, int);
struct mbuf *m_gethdr(int, int);
#define MGET(m, how, type) ((m) = m_get(how, type))
#define MGETHDR(m, how, type) ((m) = m_gethdr(how, type))
struct mbuf *m_clget(struct mbuf *, int, unsigned);
#define MCLGET(m, how) ((void)m_clget(m, how, MCLBYTES))
#define MCLGETL(m, how, len) m_clget(m, how, len)
struct mbuf *m_free(struct mbuf *);
void m_freem(struct mbuf *);
struct mbuf *m_prepend(struct mbuf *, int, int);
#define M_PREPEND(m, len, how) ((m) = m_prepend(m, len, how))
void m_adj(struct mbuf *, int);
void m_align(struct mbuf *, int);
void m_cat(struct mbuf *, struct mbuf *);
void m_copydata(struct mbuf *, int, int, void *);
int m_copyback(struct mbuf *, int, int, const void *, int);
struct mbuf *m_copym(struct mbuf *, int, int, int);
int m_defrag(struct mbuf *, int);
int m_dup_pkthdr(struct mbuf *, struct mbuf *, int);
struct mbuf *m_dup_pkt(struct mbuf *, unsigned, int);
struct mbuf *m_pullup(struct mbuf *, int);
struct mbuf *m_split(struct mbuf *, int, int);
struct mbuf *m_devget(char *, int, int);
int m_leadingspace(struct mbuf *);
int m_trailingspace(struct mbuf *);
static inline struct m_tag *m_tag_find(struct mbuf *m, int type, struct m_tag *t) { (void)m; (void)type; (void)t; return NULL; }
#define m_tag_delete(m, t) ((void)(t))

struct mbuf_list { struct mbuf *ml_head, *ml_tail; unsigned ml_len; };
#define MBUF_LIST_INITIALIZER() { NULL, NULL, 0 }
void ml_init(struct mbuf_list *);
void ml_enqueue(struct mbuf_list *, struct mbuf *);
struct mbuf *ml_dequeue(struct mbuf_list *);
unsigned ml_purge(struct mbuf_list *);
#define ml_len(l) ((l)->ml_len)
#define ml_empty(l) ((l)->ml_len == 0)
struct mbuf_queue { struct mbuf_list list; unsigned max; };
#define MBUF_QUEUE_INITIALIZER(max, ipl) { MBUF_LIST_INITIALIZER(), max }
void mq_init(struct mbuf_queue *, unsigned, int);
int mq_enqueue(struct mbuf_queue *, struct mbuf *);
struct mbuf *mq_dequeue(struct mbuf_queue *);
#define mq_purge(q) ml_purge(&(q)->list)
#define mq_len(q) ml_len(&(q)->list)
#define mq_empty(q) ml_empty(&(q)->list)

#define IFNAMSIZ 16
#define IFF_UP 0x1
#define IFF_BROADCAST 0x2
#define IFF_DEBUG 0x4
#define IFF_LOOPBACK 0x8
#define IFF_RUNNING 0x40
#define IFF_NOARP 0x80
#define IFF_PROMISC 0x100
#define IFF_ALLMULTI 0x200
#define IFF_SIMPLEX 0x800
#define IFF_LINK0 0x1000
#define IFF_LINK1 0x2000
#define IFF_MULTICAST 0x8000
#define IFXF_MPSAFE 1
#define IFXF_MBUF_64BIT 2
#define IFQ_MAXLEN 256
#define IF_WIRELESS_DEFAULT_PRIORITY 4
#define IF_Kbps(x) ((x) * 1000ULL)
#define IF_Mbps(x) ((x) * 1000000ULL)
#define IF_Gbps(x) ((x) * 1000000000ULL)
#define LINK_STATE_UNKNOWN 0
#define LINK_STATE_INVALID 1
#define LINK_STATE_DOWN 2
#define LINK_STATE_KALIVE_DOWN 3
#define LINK_STATE_UP 4
#define LINK_STATE_HALF_DUPLEX 5
#define LINK_STATE_FULL_DUPLEX 6
#define LINK_STATE_IS_UP(s) ((s) >= LINK_STATE_UP)
#define IFCAP_CSUM_IPv4 1
#define IFCAP_CSUM_TCPv4 2
#define IFCAP_CSUM_UDPv4 4
#define IFCAP_VLAN_MTU 16
#define IFCAP_VLAN_HWTAGGING 32
#define IFCAP_CSUM_TCPv6 128
#define IFCAP_CSUM_UDPv6 256
#define IFCAP_TSOv4 0x1000
#define IFCAP_TSOv6 0x2000
#define IFCAP_WOL 0x8000
#define M_IPV4_CSUM_OUT 1
#define M_TCP_CSUM_OUT 2
#define M_UDP_CSUM_OUT 4
#define M_IPV4_CSUM_IN_OK 8
#define M_TCP_CSUM_IN_OK 32
#define M_UDP_CSUM_IN_OK 128
#define M_TCP_TSO 0x8000
struct sockaddr;
struct rtentry;
struct ifqueue { struct mbuf_list list; int oactive; struct ifnet *ifq_if; };
struct ifiqueue { int unused; };
struct if_rxring { unsigned alive, low, high; };
#define if_rxr_init(r, l, h) (*(r) = (struct if_rxring){ 0, l, h })
static inline unsigned if_rxr_get(struct if_rxring *r, unsigned want) { unsigned n = min(want, r->high - r->alive); r->alive += n; return n; }
#define if_rxr_put(r, n) ((void)((r)->alive -= (n)))
#define if_rxr_needrefill(r) ((r)->alive < (r)->low)
#define if_rxr_inuse(r) ((r)->alive)
#define if_rxr_livelocked(r) ((void)(r))
#define if_rxr_ioctl(i, name, size, r) ENOTTY
#define ifq_is_oactive(q) ((q)->oactive)
#define ifq_set_oactive(q) ((q)->oactive = 1)
#define ifq_clr_oactive(q) ((q)->oactive = 0)
#define ifq_empty(q) ml_empty(&(q)->list)
#define ifq_len(q) ml_len(&(q)->list)
#define ifq_dequeue(q) ml_dequeue(&(q)->list)
#define ifq_purge(q) ml_purge(&(q)->list)
#define ifq_init_maxlen(q, n) ((void)(q))
#define ifq_barrier(q) ((void)(q))
#define ifq_restart(q) ((void)((q)->oactive = 0, if_start((q)->ifq_if)))
int ifq_enqueue(struct ifqueue *, struct mbuf *);
struct ifmediareq { char ifm_name[IFNAMSIZ]; uint64_t ifm_current, ifm_mask, ifm_status, ifm_active; int ifm_count; uint64_t *ifm_ulist; };
struct ifnet {
	void *if_softc;
	char if_xname[IFNAMSIZ];
	unsigned if_flags, if_xflags, if_capabilities, if_index, if_bridgeidx, if_priority;
	int if_timer, if_link_state, if_mtu, if_hardmtu, if_hdrlen, if_type, if_addrlen;
	uint64_t if_baudrate, if_ipackets, if_ierrors, if_opackets, if_oerrors, if_collisions, if_ibytes, if_obytes, if_imcasts, if_omcasts, if_iqdrops, if_oqdrops;
	struct ifqueue if_snd;
	struct ifiqueue if_rcv;
	struct mbuf_list input;
	void *if_bpf;
	void (*if_start)(struct ifnet *);
	void (*if_qstart)(struct ifqueue *);
	int (*if_ioctl)(struct ifnet *, u_long, caddr_t);
	void (*if_watchdog)(struct ifnet *);
	int (*if_enqueue)(struct ifnet *, struct mbuf *);
	int (*if_output)(struct ifnet *, struct mbuf *, struct sockaddr *, struct rtentry *);
	void (*if_rtrequest)(void);
	struct { unsigned ifi_datalen; } if_data;
};
#define ETHER_ADDR_LEN 6
#define ETHER_HDR_LEN 14
#define ETHER_CRC_LEN 4
#define ETHER_ALIGN 2
#define ETHER_MIN_LEN 64
#define ETHER_MAX_LEN 1518
#define ETHER_VLAN_ENCAP_LEN 4
#define ETHERMTU 1500
#define ETHERTYPE_IP 0x0800
#define ETHERTYPE_ARP 0x0806
#define ETHERTYPE_VLAN 0x8100
#define ETHERTYPE_IPV6 0x86dd
#define ETHERTYPE_PAE 0x888e
#define ETHERTYPE_EAPOL 0x888e
#define ETHER_IS_MULTICAST(a) (*(a) & 1)
#define ETHER_IS_BROADCAST(a) (((a)[0] & (a)[1] & (a)[2] & (a)[3] & (a)[4] & (a)[5]) == 0xff)
#define ETHER_IS_EQ(a, b) (memcmp(a, b, 6) == 0)
struct ether_addr { uint8_t ether_addr_octet[6]; } __packed;
struct ether_header { uint8_t ether_dhost[6], ether_shost[6]; uint16_t ether_type; } __packed;
struct arpcom { struct ifnet ac_if; uint8_t ac_enaddr[6]; int ac_multirangecnt, ac_multicnt; };
struct ether_multi { uint8_t enm_addrlo[6], enm_addrhi[6]; };
struct ether_multistep { int unused; };
#define ETHER_FIRST_MULTI(step, ac, enm) ((void)&(step), (enm) = NULL)
#define ETHER_NEXT_MULTI(step, enm) ((enm) = NULL)
extern const uint8_t etherbroadcastaddr[6], etheranyaddr[6];
struct ifreq {
	char ifr_name[IFNAMSIZ];
	union { int ifru_flags, ifru_mtu, ifru_metric; uint64_t ifru_media; caddr_t ifru_data; } ifr_ifru;
};
#define ifr_flags ifr_ifru.ifru_flags
#define ifr_mtu ifr_ifru.ifru_mtu
#define ifr_media ifr_ifru.ifru_media
#define ifr_data ifr_ifru.ifru_data
#define _IOC(d, g, n, t) ((unsigned long)((d) << 30 | (sizeof(t) & 0x1fff) << 16 | (g) << 8 | (n)))
#define _IOW(g, n, t) _IOC(2UL, g, n, t)
#define _IOR(g, n, t) _IOC(1UL, g, n, t)
#define _IOWR(g, n, t) _IOC(3UL, g, n, t)
#define SIOCSIFADDR _IOW('i', 12, struct ifreq)
#define SIOCSIFFLAGS _IOW('i', 16, struct ifreq)
#define SIOCADDMULTI _IOW('i', 49, struct ifreq)
#define SIOCDELMULTI _IOW('i', 50, struct ifreq)
#define SIOCSIFMEDIA _IOWR('i', 53, struct ifreq)
#define SIOCGIFMEDIA _IOWR('i', 56, struct ifmediareq)
#define SIOCSIFMTU _IOW('i', 127, struct ifreq)
#define SIOCGIFRXR _IOW('i', 170, struct ifreq)
struct if_sffpage { uint8_t sff_addr, sff_page, sff_data[256]; };
#define SIOCGIFSFFPAGE _IOWR('i', 57, struct if_sffpage)
#define IFSFF_ADDR_EEPROM 0xa0
#define IFSFF_ADDR_DDM 0xa2
#define ifq_serialize(q, t) ((t)->t_func((t)->t_arg))
#define hw_vendor ((const char *)NULL)
#define hw_prod ((const char *)NULL)
#define m_getptr(m, at, off) (*(off) = (at), (m))
#define in_cksum(m, n) 0
void if_attach(struct ifnet *);
void if_detach(struct ifnet *);
#define if_addgroup(ifp, name) ((void)(ifp))
void if_start(struct ifnet *);
void if_input(struct ifnet *, struct mbuf_list *);
#define ifiq_input(q, ml) (if_input((struct ifnet *)((char *)(q) - offsetof(struct ifnet, if_rcv)), ml), 0)
int if_enqueue(struct ifnet *, struct mbuf *);
int if_setlladdr(struct ifnet *, uint8_t *);
#define if_link_state_change(ifp) ((void)(ifp))
#define if_deactivate(ifp) ((void)(ifp))
void ether_ifattach(struct ifnet *);
void ether_ifdetach(struct ifnet *);
int ether_ioctl(struct ifnet *, struct arpcom *, u_long, caddr_t);
#define ether_addmulti(ifr, ac) 0
#define ether_delmulti(ifr, ac) 0
char *ether_sprintf(uint8_t *);
int ether_output(struct ifnet *, struct mbuf *, struct sockaddr *, struct rtentry *);
#define ether_input(ifp, m) m_freem(m)
#define ether_crc32_be bsd_crc
uint32_t ether_crc32_be(const uint8_t *, size_t);
uint32_t ether_crc32_le_update(uint32_t, const uint8_t *, size_t);
struct proc { int unused; };
#define curproc ((struct proc *)0)
#define suser(p) 0
static inline int copyin(const void *s, void *d, size_t n) { memcpy(d, s, n); return 0; }
static inline int copyout(const void *s, void *d, size_t n) { memcpy(d, s, n); return 0; }
#define rtm_80211info(ifp, i) ((void)(ifp))
struct if_ieee80211_data { uint8_t ifie_nwid_len, ifie_nwid[32], ifie_addr[6]; uint16_t ifie_channel, ifie_cwmin; unsigned ifie_flags, ifie_xflags; };

struct llc_snap { uint8_t control; uint8_t org_code[3]; uint16_t ether_type; } __packed;
struct llc { uint8_t llc_dsap, llc_ssap; union { struct llc_snap type_snap; } llc_un; } __packed;
#define llc_control llc_un.type_snap.control
#define llc_snap llc_un.type_snap
#define LLC_UI 3
#define LLC_SNAP_LSAP 0xaa
#define LLC_SNAPFRAMELEN 8
struct ip { uint8_t ip_hl:4, ip_v:4; uint8_t ip_tos; uint16_t ip_len, ip_id, ip_off; uint8_t ip_ttl, ip_p; uint16_t ip_sum; uint32_t ip_src, ip_dst; } __packed;
struct ip6_hdr { uint32_t ip6_flow; uint16_t ip6_plen; uint8_t ip6_nxt, ip6_hlim; uint8_t ip6_src[16], ip6_dst[16]; } __packed;
struct tcphdr { uint16_t th_sport, th_dport; uint32_t th_seq, th_ack; uint8_t th_off, th_flags; uint16_t th_win, th_sum, th_urp; } __packed;
struct udphdr { uint16_t uh_sport, uh_dport, uh_ulen, uh_sum; } __packed;
struct ether_extracted { struct ether_header *eh; struct ip *ip4; struct ip6_hdr *ip6; struct tcphdr *tcp; struct udphdr *udp; unsigned iplen, iphlen, tcphlen, paylen; };
#define ether_extract_headers(m, ext) ((void)(*(ext) = (struct ether_extracted){ 0 }))
#define ether_tso_cksum(ext, sum) ((void)(ext))
#define tcpstat_inc(c) ((void)0)
#define tcpstat_add(c, n) ((void)0)
#define IPTOS_DSCP_CS1 0x20
#define IPTOS_DSCP_AF11 0x28
#define IPTOS_DSCP_AF12 0x30
#define IPTOS_DSCP_AF13 0x38
#define IPTOS_DSCP_CS2 0x40
#define IPTOS_DSCP_AF21 0x48
#define IPTOS_DSCP_AF22 0x50
#define IPTOS_DSCP_AF23 0x58
#define IPTOS_DSCP_CS3 0x60
#define IPTOS_DSCP_AF31 0x68
#define IPTOS_DSCP_AF32 0x70
#define IPTOS_DSCP_AF33 0x78
#define IPTOS_DSCP_CS4 0x80
#define IPTOS_DSCP_AF41 0x88
#define IPTOS_DSCP_AF42 0x90
#define IPTOS_DSCP_AF43 0x98
#define IPTOS_DSCP_CS5 0xa0
#define IPTOS_DSCP_VA 0xb0
#define IPTOS_DSCP_EF 0xb8
#define IPTOS_DSCP_CS6 0xc0
#define IPTOS_DSCP_CS7 0xe0
#define DLT_IEEE802_11 105
#define DLT_IEEE802_11_RADIO 127
#define AF_INET 2
#define AF_INET6 24

struct cfattach;
struct cfdata { const struct cfattach *cf_attach; const struct cfdriver *cf_driver; int cf_loc[2]; };
struct device { char dv_xname[16]; struct device *dv_parent; struct cfdata *dv_cfdata; int dv_flags; };
#define DVF_ACTIVE 1
#define DETACH_FORCE 1
#define cf_flags cf_loc[1]
#define QUIET 0
#define UNCONF 1
struct cfattach { size_t ca_devsize; int (*ca_match)(struct device *, void *, void *); void (*ca_attach)(struct device *, struct device *, void *); int (*ca_detach)(struct device *, int); int (*ca_activate)(struct device *, int); };
struct cfdriver { void **cd_devs; const char *cd_name; int cd_class; };
#define DV_IFNET 3
#define DV_DULL 0
#define DVACT_QUIESCE 1
#define DVACT_SUSPEND 2
#define DVACT_RESUME 3
#define DVACT_WAKEUP 4
#define DVACT_DEACTIVATE 5
#define DVACT_POWERDOWN 6
void config_mountroot(struct device *, void (*)(struct device *));
#define config_defer config_mountroot
struct device *config_found_sm(struct device *, void *, int (*)(void *, const char *), int (*)(struct device *, void *, void *));
#define config_detach(dev, flags) 0
#define config_activate_children(dev, act) 0
int loadfirmware(const char *, u_char **, size_t *);

typedef uint64_t bus_addr_t;
typedef uint64_t bus_size_t;
typedef int bus_space_tag_t;
typedef char *bus_space_handle_t;
#define BUS_ACCESS(n, type) \
static inline type bus_space_read_##n(bus_space_tag_t t, bus_space_handle_t h, bus_size_t o) { \
	type v; \
	if (t) return *(volatile type *)(h + o); \
	asm volatile("in %1, %0" : "=a"(v) : "Nd"((uint16_t)(uintptr_t)(h + o))); \
	return v; \
} \
static inline void bus_space_write_##n(bus_space_tag_t t, bus_space_handle_t h, bus_size_t o, type v) { \
	if (t) *(volatile type *)(h + o) = v; \
	else asm volatile("out %0, %1" :: "a"(v), "Nd"((uint16_t)(uintptr_t)(h + o))); \
}
BUS_ACCESS(1, uint8_t)
BUS_ACCESS(2, uint16_t)
BUS_ACCESS(4, uint32_t)
#define bus_space_barrier(t, h, o, l, f) __sync_synchronize()
#define BUS_SPACE_BARRIER_READ 1
#define BUS_SPACE_BARRIER_WRITE 2
typedef struct { bus_addr_t ds_addr; bus_size_t ds_len; } bus_dma_segment_t;
struct bus_dmamap { int max; bus_size_t dm_mapsize; int dm_nsegs; bus_dma_segment_t dm_segs[]; };
typedef struct bus_dmamap *bus_dmamap_t;
typedef int bus_dma_tag_t;
#define BUS_DMA_WAITOK 0
#define BUS_DMA_NOWAIT 1
#define BUS_DMA_ALLOCNOW 2
#define BUS_DMA_COHERENT 4
#define BUS_DMA_READ 8
#define BUS_DMA_WRITE 16
#define BUS_DMA_ZERO 32
#define BUS_DMA_64BIT 64
#define BUS_DMASYNC_PREREAD 1
#define BUS_DMASYNC_POSTREAD 2
#define BUS_DMASYNC_PREWRITE 4
#define BUS_DMASYNC_POSTWRITE 8
int bus_dmamap_create(bus_dma_tag_t, bus_size_t, int, bus_size_t, bus_size_t, int, bus_dmamap_t *);
void bus_dmamap_destroy(bus_dma_tag_t, bus_dmamap_t);
int bus_dmamap_load(bus_dma_tag_t, bus_dmamap_t, void *, bus_size_t, struct proc *, int);
int bus_dmamap_load_mbuf(bus_dma_tag_t, bus_dmamap_t, struct mbuf *, int);
#define bus_dmamap_unload(t, m) ((void)((m)->dm_nsegs = 0))
#define bus_dmamap_sync(t, m, o, l, f) __sync_synchronize()
int bus_dmamem_alloc(bus_dma_tag_t, bus_size_t, bus_size_t, bus_size_t, bus_dma_segment_t *, int, int *, int);
void bus_dmamem_free(bus_dma_tag_t, bus_dma_segment_t *, int);
int bus_dmamem_map(bus_dma_tag_t, bus_dma_segment_t *, int, size_t, caddr_t *, int);
#define bus_dmamem_unmap(t, v, s) ((void)(v))

typedef int pci_chipset_tag_t;
typedef const void *pcitag_t;
typedef uint32_t pcireg_t;
typedef int pci_intr_handle_t;
struct pci_attach_args { pci_chipset_tag_t pa_pc; pcitag_t pa_tag; bus_dma_tag_t pa_dmat; bus_space_tag_t pa_memt, pa_iot; pcireg_t pa_id, pa_class; int pa_flags, pa_device, pa_function, pa_bus; };
struct pci_matchid { uint16_t pm_vid, pm_pid; };
#define PCI_VENDOR(id) ((id) & 0xffff)
#define PCI_PRODUCT(id) ((id) >> 16)
#define PCI_REVISION(class) ((class) & 255)
#define PCI_CLASS_REG 8
#define PCI_SUBSYS_ID_REG 0x2c
#define PCI_FLAGS_MSI_ENABLED 1
#define PCI_COMMAND_STATUS_REG 4
#define PCI_COMMAND_MASTER_ENABLE 4
#define PCI_COMMAND_INTERRUPT_DISABLE 0x400
#define PCI_MAPREG_START 0x10
#define PCI_MAPREG_END 0x28
#define PCI_MAPREG_TYPE(v) ((v) & 1)
#define PCI_MAPREG_MEM_TYPE(v) ((v) & 6)
#define PCI_MAPREG_MEM_TYPE_32BIT 0
#define PCI_MAPREG_TYPE_MEM 0
#define PCI_MAPREG_TYPE_IO 1
#define PCI_MAPREG_MEM_TYPE_64BIT 4
#define PCI_MAPREG_MEM_TYPE_64BIT_BAR 0
#define PCI_CAP_PCIEXPRESS 0x10
#define PCI_CAP_MSIX 0x11
#define PCI_CAP_MSI 5
#define PCI_CAP_PWRMGMT 1
#define PCI_PCIE_DCSR 8
#define PCI_PCIE_DCSR_ERO 0x10
#define PCI_PCIE_LCSR 0x10
#define PCI_PCIE_LCSR_ASPM_L0S 1
#define PCI_PCIE_LCSR_ASPM_L1 2
#define PCI_PCIE_LCSR_ECPM 0x100
#define PCI_PCIE_DCSR2 0x28
#define PCI_PCIE_DCSR2_LTREN 0x400
#define PCI_PMCSR 4
#define PCI_PMCSR_STATE_MASK 3
#define PCI_PMCSR_STATE_D0 0
#define PCI_PMCSR_STATE_D3 3
pcireg_t pci_conf_read(pci_chipset_tag_t, pcitag_t, int);
void pci_conf_write(pci_chipset_tag_t, pcitag_t, int, pcireg_t);
int pci_get_capability(pci_chipset_tag_t, pcitag_t, int, int *, pcireg_t *);
int pci_mapreg_type(pci_chipset_tag_t, pcitag_t, int);
int pci_mapreg_map(struct pci_attach_args *, int, pcireg_t, int, bus_space_tag_t *, bus_space_handle_t *, bus_addr_t *, bus_size_t *, bus_size_t);
#define bus_space_unmap(t, h, s) ((void)(h))
int pci_intr_map_msix(struct pci_attach_args *, int, pci_intr_handle_t *);
int pci_intr_map_msi(struct pci_attach_args *, pci_intr_handle_t *);
int pci_intr_map(struct pci_attach_args *, pci_intr_handle_t *);
const char *pci_intr_string(pci_chipset_tag_t, pci_intr_handle_t);
void *pci_intr_establish(pci_chipset_tag_t, pci_intr_handle_t, int, int (*)(void *), void *, const char *);
#define pci_intr_disestablish(pc, ih) ((void)(ih))
#define intr_barrier(ih) ((void)(ih))
struct pcidev;
struct ifnet *bsd_attach(const struct cfattach *, const struct cfdriver *, const struct pcidev *);
int bsd_send(struct ifnet *, const void *, size_t);
int bsd_receive(struct ifnet *, void *, size_t);
int bsd_interrupt(void *);
void bsd_run(void);
int pci_matchbyid(struct pci_attach_args *, const struct pci_matchid *, int);
#define pci_set_powerstate(pc, tag, state) 0
#endif
