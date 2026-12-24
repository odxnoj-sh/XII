#include "k.h"
#include "kernel/minixfs.h"

#define KERNEL_START 0x100000u
#define KERNEL_LBA 5u
#define ROOT_MIN 8192u
#define ROOT_MAX 4194304u
#define BOOT_MAGIC "XIIBOOT1"

extern uchar data_start[], image_end[], pristine[];
extern uchar bend[];
extern uchar _binary_build_mbr_bin_start[];
extern uchar _binary_build_mbr_bin_end[];
extern uchar _binary_build_installboot_bin_start[];
extern uchar _binary_build_installboot_bin_end[];

static uint installbase;
static uchar installbootbuf[2048];

static int installsector(uint lba,void *dst)
{
	return rawread(installbase+lba,dst);
}

static int installwrite(uint lba,const void *src)
{
	return rawwrite(installbase+lba,src);
}

static int writesectors(uint lba,const void *src,uint n)
{
	const uchar *p=src;
	uchar buf[512];
	while(n){
		uint m=n>512?512:n;
		memset(buf,0,sizeof(buf));
		memcpy(buf,p,m);
		if(rawwrite(lba,buf)<0)return -5;
		lba++;p+=m;n-=m;
	}
	return 0;
}

static int writezeros(uint lba,uint n)
{
	uchar buf[512];
	memset(buf,0,sizeof(buf));
	while(n--)
		if(rawwrite(lba++,buf)<0)return -5;
	return 0;
}

static int patchboot(uint kblocks,uint required)
{
	uint n=(uint)(_binary_build_installboot_bin_end-_binary_build_installboot_bin_start);
	if(!n||n>sizeof(installbootbuf))return -28;
	memset(installbootbuf,0,sizeof(installbootbuf));
	memcpy(installbootbuf,_binary_build_installboot_bin_start,n);
	uint at=sizeof(installbootbuf);
	for(uint i=0;i+16<=n;i++)
		if(!memcmp(installbootbuf+i,BOOT_MAGIC,8)){at=i;break;}
	if(at==sizeof(installbootbuf))return -38;
	put16(installbootbuf+at+8,kblocks);
	put32(installbootbuf+at+12,required);
	return writesectors(1,installbootbuf,sizeof(installbootbuf));
}

static int installdisk(uint target,uint mib)
{
	uint capacity=storageselect(target&~INSTALL_CHECK);
	uint klen=(uint)(image_end-(uchar *)KERNEL_START);
	uint ksecs=(klen+511)/512;
	uint kblocks=(klen+2047)/2048;
	uint rootlba=(KERNEL_LBA+kblocks*4+JOURNAL_SECTORS+2047)&~2047u;
	if(!capacity)return -19;
	if(kblocks>8192||rootlba<2048)return -5;
	if(capacity<rootlba+ROOT_MIN*2)return -28;
	uint blocks=(capacity-rootlba)/2;
	if(blocks>ROOT_MAX)blocks=ROOT_MAX;
	if(mib&&(mib>blocks/1024||mib*1024<ROOT_MIN))return -28;
	if(mib)blocks=mib*1024;
	if(target&INSTALL_CHECK)return blocks/1024;
	uint required=(uint)bend;
	if(required<0x100000u||required>0x10000000u)return -5;
	storageclaim(target);
	storageselect(target);
	installbase=rootlba;
	int r=formatroot(blocks,installsector,installwrite);
	if(r<0)return r;
	uint text=(uint)(data_start-(uchar *)KERNEL_START);
	r=writesectors(KERNEL_LBA,(const void *)KERNEL_START,text);
	if(r<0)return r;
	r=writesectors(KERNEL_LBA+text/512,pristine,klen-text);
	if(r<0)return r;
	uint kend=KERNEL_LBA+kblocks*4;
	uint ksec=KERNEL_LBA+ksecs;
	r=writezeros(ksec,kend-ksec);
	if(r<0)return r;
	r=writezeros(rootlba-JOURNAL_SECTORS,1);
	if(r<0)return r;
	r=patchboot(kblocks,required);
	if(r<0)return r;
	uchar mbr[512];
	uint mlen=(uint)(_binary_build_mbr_bin_end-_binary_build_mbr_bin_start);
	if(mlen!=512)return -28;
	memcpy(mbr,_binary_build_mbr_bin_start,512);
	memset(mbr+446,0,64);
	put32(mbr+440,rootlba-JOURNAL_SECTORS);
	mbr[446]=0x80;
	mbr[447]=0xfe;mbr[448]=0xff;mbr[449]=0xff;
	mbr[450]=0x81;
	mbr[451]=0xfe;mbr[452]=0xff;mbr[453]=0xff;
	put32(mbr+454,rootlba);
	put32(mbr+458,blocks*2);
	if(writesectors(0,mbr,sizeof(mbr))<0)return -5;
	return storageflush();
}
int installrun(uint target,uint part,uint mib)
{
	if(storageroot())return -16;
	if(part)return -22;
	int r=installdisk(target,mib);
	storagerestore();
	return r;
}
