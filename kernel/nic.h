#ifndef NIC_H
#define NIC_H
#include "kernel/pci.h"
#define NIC_FRAME 1518
struct nic {
	const char *name;
	int (*start)(const struct pcidev *, uchar *);
	int (*send)(const void *, uint);
	int (*receive)(void *);
	int (*link)(void);
	int (*interrupt)(void);
	int (*control)(const char *);
	int (*text)(char *, __SIZE_TYPE__);
};
extern const struct nic rtl8139, e1000, em, em1, re, re1, wifi, *const nics[];
const struct nic *netwifi(void);
struct pbuf;
#define INFLOW_PARTS 16
struct inflow {struct pbuf *part[INFLOW_PARTS];uint head,count;};
void inflow_add(struct inflow *,struct pbuf *);
uint inflow_take(struct inflow *,char *,uint);
uint inflow_drop(struct inflow *);
#endif
