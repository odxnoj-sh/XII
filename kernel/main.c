#include "k.h"
#include "kernel/pci.h"
void fontload(void);
void storedevice(void);
void main(void)
{
	hw();
	fontload();
	memory();
	pciscan();
	displayprobe();fsinit();
	storageinit();
	storedevice();
	netinit();
	networkfiles();
	procinit();
}
