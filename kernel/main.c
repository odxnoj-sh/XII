#include "k.h"
void fontload(void);
void storedevice(void);
void main(void)
{
	hw();
	fontload();
	memory();
	displayprobe();fsinit();
	storageinit();
	storedevice();
	netinit();
	networkfiles();
	procinit();
}
