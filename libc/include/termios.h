#ifndef MX_TERMIOS_H
#define MX_TERMIOS_H
#include <unistd.h>
typedef unsigned int tcflag_t;typedef unsigned int speed_t;typedef unsigned char cc_t;
#define NCCS 8
#define VINTR 0
#define VQUIT 1
#define VERASE 2
#define VKILL 3
#define VEOF 4
#define VMIN 5
#define VTIME 6
#define VSUSP 7
#define ICANON 1U
#define ECHO 2U
#define ISIG 4U
#define TOSTOP 8U
#define B115200 115200U
#define TCSANOW 0
#define TCSADRAIN 1
#define TCSAFLUSH 2
struct termios {tcflag_t c_iflag,c_oflag,c_cflag,c_lflag;cc_t c_cc[NCCS];speed_t c_ispeed,c_ospeed;};
int tcgetattr(int,struct termios*);int tcsetattr(int,int,const struct termios*);
speed_t cfgetispeed(const struct termios*);speed_t cfgetospeed(const struct termios*);
int cfsetispeed(struct termios*,speed_t);int cfsetospeed(struct termios*,speed_t);void cfmakeraw(struct termios*);
#define IGNCR 1U
#define ICRNL 2U
#define INLCR 4U
#define OPOST 1U
#define ONLCR 2U
#define ECHONL 16U
#define NOFLSH 32U
int tcdrain(int);
#define TCIFLUSH 0
#define TCOFLUSH 1
#define TCIOFLUSH 2
int tcflush(int,int);
#endif
