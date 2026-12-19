
























#include <stdlib.h>
div_t div(int num,int denom)
{
    div_t r;
    r.quot=num/denom;r.rem=num%denom;
    if(num>=0&&r.rem<0){++r.quot;r.rem-=denom;}
    else if(num<0&&r.rem>0){--r.quot;r.rem+=denom;}
    return r;
}
ldiv_t ldiv(long num,long denom)
{
    ldiv_t r;
    r.quot=num/denom;r.rem=num%denom;
    if(num>=0&&r.rem<0){++r.quot;r.rem-=denom;}
    else if(num<0&&r.rem>0){--r.quot;r.rem+=denom;}
    return r;
}





















lldiv_t lldiv(long long numer,long long denom)
{
    lldiv_t retval;
    retval.quot=numer/denom;retval.rem=numer%denom;
    if(numer>=0&&retval.rem<0){retval.quot++;retval.rem-=denom;}
    return retval;
}
