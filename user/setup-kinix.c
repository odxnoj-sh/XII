#include "u.h"

int main(int ac,char **av)
{
	(void)av;
	if(ac!=1){put(2,"usage: setup-kinix\n");return 2;}
	if(S(INSTALL,0,0,0)<0){put(2,"setup-kinix: failed\n");return 1;}
	put(1,"Kinix installed to the first IDE disk.\nReboot to start the installed system.\n");
	S(UNLINK,"/bin/setup-kinix",0,0);
	return 0;
}
