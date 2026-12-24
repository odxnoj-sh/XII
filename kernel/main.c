#include "k.h"
#include "kernel/pci.h"
void fontload(void);
void storedevice(void);
extern uchar data_start[], image_end[], pristine[];
void main(void)
{
	memcpy(pristine, data_start, image_end - data_start);
	hw();
	fontload();
	memory();
	pciscan();
	displayprobe();audioinit();fsinit();
	storageinit();
	storedevice();
	netinit();
	networkfiles();
	procinit();
}
