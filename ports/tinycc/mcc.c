#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <errno.h>
#include "../mcc-version.h"

int tcc_main(int,char **);

static const char usage[] =
	"MCC " MCC_VERSION " (x86_64)\n"
	"usage: mcc source.c [-o output]\n"
	"       mcc -c source.c -o file.o\n"
	"       mcc --link file.o lib.a ... [-o output]\n"
	"       mcc --archive file.o ... -o lib.a\n"
	"       mcc -E [-I dir] [-Dname=value] [-Uname] source.c [-o output]\n"
	"       mcc --help | --version\n";

int main(int argc,char **argv)
{
	if (argc==1) { fputs(usage,stderr); return 2; }
	if (argc==2 && (!strcmp(argv[1],"--help") || !strcmp(argv[1],"-h"))) {
		fputs(usage,stdout);
		return 0;
	}
	if (argc==2 && !strcmp(argv[1],"--version")) {
		puts("mcc " MCC_VERSION " (x86_64)");
		return 0;
	}
	char *args[argc+8];
	int n=0, executable=1;
	const char *output=NULL;
	args[n++]=argv[0];
	if (argc>1 && !strcmp(argv[1],"--archive")) {
		executable=0;
		args[n++]="-ar"; args[n++]="rcs"; n++;
		for (int i=2;i<argc;i++) {
			if (!strcmp(argv[i],"-o") && i+1<argc && !output) output=argv[++i];
			else if (argv[i][0]=='-') return 2;
			else args[n++]=argv[i];
		}
		if (!output || n==4) return 2;
		args[3]=(char *)output;
	} else {
		args[n++]="-static";
		args[n++]="-D__SCHAR_MAX__=127";
		args[n++]="-D__SHRT_MAX__=32767";
		args[n++]="-Wl,-Ttext=0x40000000";
		for (int i=1;i<argc;i++) {
			if (!strcmp(argv[i],"--link") || !strcmp(argv[i],"-lm")) continue;
			if (!strcmp(argv[i],"-c") || !strcmp(argv[i],"-E")) executable=0;
			if (!strcmp(argv[i],"-o")) {
				if (i+1==argc || output) return 2;
				args[n++]=argv[i++];
				output=argv[i];
			}
			args[n++]=argv[i];
		}
		if (!output && executable) output="a.out";
	}
	args[n]=NULL;
	if (output) {
		struct stat st;
		if (!stat(output,&st) || errno!=ENOENT) {
			fprintf(stderr,"mcc: output already exists or is inaccessible\n");
			return 1;
		}
	}
	int status=tcc_main(n,args);
	if (!status && executable && chmod(output,0755)<0) {
		perror("mcc: chmod");
		unlink(output);
		return 1;
	}
	return status;
}
