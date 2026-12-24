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
#define _POSIX_VDISABLE 0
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
#define BRKINT 64U
#define IGNBRK 128U
#define IGNPAR 256U
#define INPCK 512U
#define ISTRIP 1024U
#define IXON 2048U
#define IXOFF 4096U
#define IXANY 8192U
#define PARMRK 16384U
#define IEXTEN 64U
#define ECHOE 128U
#define ECHOK 256U
#define CSIZE 3U
#define CS5 0U
#define CS6 1U
#define CS7 2U
#define CS8 3U
#define CSTOPB 4U
#define CREAD 8U
#define PARENB 16U
#define PARODD 32U
#define HUPCL 64U
#define CLOCAL 128U
#define B0 0U
#define B50 50U
#define B75 75U
#define B110 110U
#define B134 134U
#define B150 150U
#define B200 200U
#define B300 300U
#define B600 600U
#define B1200 1200U
#define B1800 1800U
#define B2400 2400U
#define B4800 4800U
#define B9600 9600U
#define B19200 19200U
#define B38400 38400U
#define B57600 57600U
int tcdrain(int);
#define TCIFLUSH 0
#define TCOFLUSH 1
#define TCIOFLUSH 2
int tcflush(int,int);
#endif
