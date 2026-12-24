static unsigned int adventure_seed;
#define srandom(x) (adventure_seed=(x))
#define random() ((long)((adventure_seed=adventure_seed*1103515245+12345)>>8&0x7fffffff))
