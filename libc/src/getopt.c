#include <unistd.h>
#include <stdio.h>
#include <string.h>
int optind=1, opterr=1, optopt;
char *optarg;
static const char *nextopt;
int getopt(int argc,char *const argv[],const char *options)
{
    optarg=NULL;
    if (!optind) { optind=1; nextopt=NULL; }
    if (!nextopt || !*nextopt) {
        if(optind>=argc || !argv[optind] || argv[optind][0]!='-' || !argv[optind][1]) return -1;
        if (!strcmp(argv[optind],"--")) { optind++; return -1; }
        nextopt=argv[optind]+1;
        optind++;
    }
    optopt=(unsigned char)*nextopt++;
    const char *p=strchr(options,optopt);
    if (!p || optopt==':') {
        if (opterr && *options!=':') fprintf(stderr,"unknown option -- %c\n",optopt);
        return '?';
    }
    if (p[1]==':') {
        if (*nextopt) optarg=(char *)nextopt;
        else if (optind<argc) optarg=argv[optind++];
        nextopt=NULL;
        if (!optarg) {
            if (opterr && *options!=':') fprintf(stderr,"option requires an argument -- %c\n",optopt);
            return *options==':'?':':'?';
        }
    }
    return optopt;
}
