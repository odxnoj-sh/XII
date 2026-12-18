#ifndef MX_SYS_SYSMACROS_H
#define MX_SYS_SYSMACROS_H
#define makedev(major,minor) ((((unsigned)(major))<<8)|((unsigned)(minor)&255))
#define major(dev) (((unsigned)(dev)>>8)&255)
#define minor(dev) ((unsigned)(dev)&255)
#endif
