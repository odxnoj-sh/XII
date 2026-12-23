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
};
extern const struct nic rtl8139, e1000;
#endif
