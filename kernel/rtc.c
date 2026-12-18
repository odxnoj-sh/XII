#include "k.h"
static int cmos(int r){out(0x70,r);return in(0x71);}
/* RTC samples must be valid in their reported encoding and stable across
 * the update-in-progress boundary. This system retains its 2000-2099 epoch. */
static int rtcdecode(const int raw[6], int mode, int a[6])
{
    static const uchar days[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
    int pm = raw[3] & 128;
    for (int i = 0; i < 6; i++) {
        int v = raw[i];
        if (i == 3 && !(mode & 2))
            v &= 127;
        if (!(mode & 4)) {
            if ((v & 15) > 9 || (v >> 4) > 9)
                return -1;
            v = (v >> 4) * 10 + (v & 15);
        }
        a[i] = v;
    }
    if (!(mode & 2)) {
        if (a[3] < 1 || a[3] > 12)
            return -1;
        a[3] = a[3] % 12 + (pm ? 12 : 0);
    }
    if (a[0] < 0 || a[0] > 99 || a[1] < 1 || a[1] > 12 ||
        a[2] < 1 || a[3] < 0 || a[3] > 23 ||
        a[4] < 0 || a[4] > 59 || a[5] < 0 || a[5] > 59)
        return -1;
    int maxday = days[a[1] - 1] + (a[1] == 2 && a[0] % 4 == 0);
    return a[2] <= maxday ? 0 : -1;
}

static int rtcsample(int a[6])
{
    static const uchar regs[6] = {9,8,7,4,2,0};
    int timeout = 100000;
    while ((cmos(10) & 128) && --timeout)
        ;
    if (!timeout)
        return -1;
    int mode = cmos(11), raw[6];
    for (int i = 0; i < 6; i++)
        raw[i] = cmos(regs[i]);
    if ((cmos(10) & 128) || cmos(11) != mode)
        return -1;
    return rtcdecode(raw, mode, a);
}

int rtcepoch(uint *seconds)
{
    int a[6], prev[6], have=0;
    static const uchar mdays[]={31,28,31,30,31,30,31,31,30,31,30,31};
    for(int attempt=0;attempt<10;attempt++){
        if(rtcsample(a)<0){have=0;continue;}
        if(have&&!memcmp(a,prev,sizeof(a))){
            uint days=0;
            for(int y=1970;y<2000+a[0];y++)days+=365+(y%4==0&&(y%100!=0||y%400==0));
            for(int m=1;m<a[1];m++)days+=mdays[m-1]+(m==2&&a[0]%4==0);
            days+=a[2]-1;
            *seconds=days*86400u+a[3]*3600u+a[4]*60u+a[5];
            return 0;
        }
        memcpy(prev,a,sizeof(a));have=1;
    }
    return -1;
}

void rtcinfo(struct buf *b)
{
    int a[6], prev[6], have = 0;
    for (int attempt = 0; attempt < 10; attempt++) {
        if (rtcsample(a) < 0) {
            have = 0;
            continue;
        }
        if (have && !memcmp(a, prev, sizeof(a))) {
            word(b, "20");
            for (int i = 0; i < 6; i++) {
                if (i)
                    word(b, i <= 2 ? "-" : i == 3 ? " " : ":");
                if (a[i] < 10)
                    word(b, "0");
                num(b, a[i]);
            }
            word(b, "\n");
            return;
        }
        memcpy(prev, a, sizeof(a));
        have = 1;
    }
}

