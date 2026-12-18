#!/usr/bin/env python3
"""Independent MINIX V3 fixture and actual kernel reader/VFS host tests."""
import argparse
from pathlib import Path
import struct
import os
import select
import shutil
import time
import subprocess
import tempfile
from mxkernelvfstest import ROOT, SRC


def fixture():
    b = bytearray(1024 * 128)
    struct.pack_into('<I6H2I3HB', b, 1024, 32, 0, 1, 1, 6, 0, 0,
                     0x7fffffff, 128, 0x4d5a, 0, 1024, 0)
    # Reserved bit 0, inodes 1..7, and zones 6..15. Bits beyond
    # the filesystem geometry are reserved rather than free.
    b[2048] = 0xff
    b[3072:3074] = b'\xff\x07'
    for bit in range(33,8192):
        b[2048+bit//8] |= 1<<(bit%8)
    for bit in range(123,8192):
        b[3072+bit//8] |= 1<<(bit%8)

    def inode(i, mode, links, size, zones):
        struct.pack_into('<4H14I', b, 4096+(i-1)*64, mode, links, 123, 45,
                         size, 1700000000, 1700000001, 1700000002,
                         *(zones+[0]*(10-len(zones))))

    def directory(z, entries):
        for i, (ino, name) in enumerate(entries):
            struct.pack_into('<I60s', b, z*1024+i*64, ino, name.encode())

    entries = [(1,'.'), (1,'..'), (2,'hello'), (2,'alias'), (3,'sub'),
               (4,'symlink'), (5,'sparse'), (6,'indirect'), (7,'double')]
    inode(1, 0o40755, 3, len(entries)*64, [6]);directory(6, entries)
    inode(2, 0o100644, 2, 12, [7]); b[7*1024:7*1024+12] = b'hello minix\n'
    inode(3, 0o40755, 2, 2*64, [8]);directory(8, [(3,'.'),(1,'..')])
    inode(4, 0o120777, 1, 5, [9]);b[9*1024:9*1024+5] = b'hello'
    inode(5, 0o100644, 1, 2048, [0,10]);b[10*1024:11*1024] = b'S'*1024
    inode(6, 0o100644, 1, 8192, [0]*7+[11]);struct.pack_into('<I', b, 11*1024, 12);b[12*1024:13*1024] = b'I'*1024
    inode(7, 0o100644, 1, 264*1024, [0]*8+[13]);struct.pack_into('<I', b, 13*1024, 14);struct.pack_into('<I', b, 14*1024, 15);b[15*1024:16*1024] = b'D'*1024
    return b


TEST = r'''
static uchar image[128*1024];static int calls_disk,dirty,failwrite;
static int writes;
static int writesector(uint lba,const void *src){assert(dirty&&lba<sizeof(image)/512);if(failwrite)return -1;writes++;memcpy(image+lba*512,src,512);return 0;}
static int mark(int v){assert(v!=dirty);dirty=v;return 0;}
static int readsector(uint lba,void *dst){assert(lba<sizeof(image)/512);calls_disk++;memcpy(dst,image+lba*512,512);return 0;}
int main(int argc,char **argv){
 assert(argc==2);FILE *in=fopen(argv[1],"rb");assert(in);assert(fread(image,1,sizeof(image),in)==sizeof(image));fclose(in);
 setup();create(1,"tmp",DIR,0777,0,0);
 struct minixfs fs;struct minixino ino;
 assert(!minixopen(&fs,sizeof(image)/512,readsector));assert(!minixinode(&fs,2,&ino));
 assert(ino.uid==123&&ino.gid==45&&ino.links==2&&ino.mtime==1700000001);
 assert(minixread(&fs,&ino,6,buf,12)==6&&!memcmp(buf,"minix\n",6));
 assert(minixread(&fs,&ino,12,buf,1)==0);
 assert(!minixinode(&fs,5,&ino));memset(buf,1,64);assert(minixread(&fs,&ino,1000,buf,64)==64);
 for(int i=0;i<24;i++)assert(!buf[i]);for(int i=24;i<64;i++)assert(buf[i]=='S');
 assert(!minixinode(&fs,6,&ino)&&minixread(&fs,&ino,7*1024,buf,8)==8&&buf[0]=='I');
 assert(!minixinode(&fs,7,&ino)&&minixread(&fs,&ino,263*1024,buf,8)==8&&buf[0]=='D');
 /* Triple indirect mapping beyond the current VFS 32 MiB file limit. */
 memset(&ino,0,sizeof(ino));ino.size=(7+256+65536+1)*1024u;ino.zone[9]=16;
 image[3073]|=0x38;image[16*1024]=17;image[17*1024]=18;image[18*1024]=15;
 assert(minixread(&fs,&ino,ino.size-1024,buf,1)==1&&buf[0]=='D');
 /* Bounds and allocation checks, no out-of-range disk I/O. */
 ino.zone[9]=128;assert(minixread(&fs,&ino,ino.size-1024,buf,1)==-5);
 ino.zone[9]=5;assert(minixread(&fs,&ino,ino.size-1024,buf,1)==-5);
 image[3073]&=~0x38;
 image[1024+28]=1;assert(minixopen(&fs,sizeof(image)/512,readsector)==-38);image[1024+28]=0;
 image[1024+24]=0;assert(minixopen(&fs,sizeof(image)/512,readsector)==-22);image[1024+24]=0x5a;
 assert(minixopen(&fs,100,readsector)==-22);
 /* Failed mount rolls back even after multiple created entries. */
 image[6*1024+8*64+4]='/';assert(minixmount(sizeof(image)/512,readsector)==-5);
 assert(lookup("/minixel")<0);for(int i=2;i<NN;i++)assert(!nodes[i].diskino);
 image[6*1024+8*64+4]='d';
 uchar *badname=image+6*1024+8*64+4;uchar saved[60];memcpy(saved,badname,60);memset(badname,'x',32);
 memset(badname,'x',60);badname[59]='/';assert(minixmount(sizeof(image)/512,readsector)==-5&&lookup("/minixel")<0);memcpy(badname,saved,60);
 image[2048]&=~(1<<7);assert(minixmount(sizeof(image)/512,readsector)==-5&&lookup("/minixel")<0);image[2048]|=1<<7;
 assert(!minixmount(sizeof(image)/512,readsector));assert(minixmount(sizeof(image)/512,readsector)==-16);
 int f=lookup("/minixel/hello");assert(f>0&&lookup("/minixel/alias")==f&&lookup("/minixel/symlink")==f);
 assert(lookup("/minixel/sub/../hello")==f);
 assert(nodes[f].time[1].lo==1700000001&&nodes[f].uid==123&&nodes[f].disklinks==2);
 assert(!live);calls_disk=0;assert(contents(f,0,buf,12)==12&&!memcmp(buf,"hello minix\n",12)&&calls_disk>0);
 assert(!live);copy(paths[0],"/minixel/hello",PATH);int fd=fsop(OPENMODE,U(paths[0]),RD,0);assert(fd>=0);
 assert(fsop(READ,fd,U(buf),5)==5&&!memcmp(buf,"hello",5));assert(fsop(LSEEK,fd,6,0)==6);
 assert(fsop(READ,fd,U(buf),10)==6&&!memcmp(buf,"minix\n",6));
 assert(fsop(FCHMOD,fd,0777,0)==-30&&fsop(FTRUNCATE,fd,0,0)==-30);
 assert(fsop(FUTIMENS,fd,0,0)==-30);assert(!fsop(CLOSE,fd,0,0));
 assert(fsop(OPENMODE,U(paths[0]),RW,0)==-30&&fsop(OPENMODE,U(paths[0]),WR|TRUNC,0)==-30);
 assert(fsop(CHMOD,U(paths[0]),0777,0)==-30&&fsop(CHOWN,U(paths[0]),0,0)==-30);
 assert(op(UNLINK,"/minixel/hello",0,0)==-30&&op(RENAME,"/minixel/hello","/tmp/foo",0)==-30);
 assert(op(LINK,"/minixel/hello","/tmp/foo",0)==-30&&op(SYMLINK,"/minixel/new","hello",0)==-30);
 assert(op(MKDIR,"/minixel/new",0,0)==-30&&op(RMDIR,"/minixel",0,0)==-30);
 copy(paths[0],"/minixel/new",PATH);assert(fsop(OPENMODE,U(paths[0]),WR|CREATE,0644)==-30);
 copy(paths[0],"/minixel/symlink",PATH);assert(fsop(READLINK,U(paths[0]),U(buf),5)==5&&!memcmp(buf,"hello",5));
 copy(paths[0],"/minixel",PATH);fd=fsop(OPENMODE,U(paths[0]),RD,0);assert(fd>=0);
 int count=0;while(fsop(READDIR,fd,U(buf),0)>0)count++;assert(count==7);assert(!fsop(CLOSE,fd,0,0));
 /* Lazy read rejects a now-invalid zone and leaves normal RAM FS usable. */
 image[3072]&=~(1<<2);assert(contents(f,0,buf,1)==-5);image[3072]|=1<<2;
 copy(paths[0],"/tmp/normal",PATH);fd=fsop(OPENMODE,U(paths[0]),WR|CREATE,0644);assert(fd>=0);assert(!fsop(CLOSE,fd,0,0));
 puts("MINIX V3: geometry, bitmap, direct/indirect/sparse reads, mount rollback, VFS metadata, hardlinks, symlinks and read-only mutations PASS");
 assert(!minixenable(writesector,mark)&&minixwriteable());
 assert(!op(MKDIR,"/minixel/dir",0,0));
 copy(paths[0],"/minixel/dir/new",PATH);fd=fsop(OPENMODE,U(paths[0]),CREATE|RW|EXCL,0644);assert(fd>=0);
 memcpy(buf,"persist",7);assert(fsop(WRITE,fd,U(buf),7)==7);
 assert(fsop(LSEEK,fd,263*1024+19,0)==263*1024+19);
 memcpy(buf,"double",6);assert(fsop(WRITE,fd,U(buf),6)==6);
 assert(fsop(LSEEK,fd,263*1024+16,0)==263*1024+16);
 memset(buf,1,9);assert(fsop(READ,fd,U(buf),9)==9&&!buf[0]&&!buf[1]&&!buf[2]&&!memcmp(buf+3,"double",6));
 assert(!fsop(FTRUNCATE,fd,4,0));assert(!fsop(FTRUNCATE,fd,4096,0));
 assert(fsop(LSEEK,fd,0,0)==0);memset(buf,1,4096);assert(fsop(READ,fd,U(buf),4096)==4096&&!memcmp(buf,"pers",4));
 for(int j=4;j<4096;j++)assert(!buf[j]);
 assert(!fsop(FCHMOD,fd,0600,0));assert(!fsop(CLOSE,fd,0,0));
 int created=lookup("/minixel/dir/new");uint diskid=nodes[created].diskino;
 assert(!op(LINK,"/minixel/dir/new","/minixel/hard",0));
 assert(!op(SYMLINK,"/minixel/soft","hard",0)&&lookup("/minixel/soft")==created);
 assert(!op(RENAME,"/minixel/dir/new","/minixel/dir/moved",0));
 assert(!op(UNLINK,"/minixel/dir/moved",0,0));assert(!op(RMDIR,"/minixel/dir",0,0));
 assert(!minixinode(&minixvolume,diskid,&ino)&&ino.links==1&&ino.size==4096&&ino.mode==0100600);
 assert(!dirty&&writes>0);
 const char *longname="012345678901234567890123456789012345678901234567890123456789";
 assert(!op(MKDIR,"/minixel/012345678901234567890123456789012345678901234567890123456789",0,0));
 copy(paths[0],"/minixel",PATH);fd=fsop(OPENMODE,U(paths[0]),RD,0);assert(fd>=0);
 int saw=0,r;while((r=fsop(READDIR,fd,U(buf),0))>0);assert(r==-36);
 assert(!fsop(DIRREWIND,fd,0,0));while(fsop(READDIRX,fd,U(buf),1)>0){struct direntx60 *d=(void*)buf;if(!strcmp(d->name,longname))saw++;}assert(saw==1);assert(!fsop(CLOSE,fd,0,0));
 copy(paths[0],"/minixel/fifo",PATH);assert(!fsop(MKFIFO,U(paths[0]),0600,0));fd=fsop(OPENMODE,U(paths[0]),RW,0);assert(fd>=0);memcpy(buf,"fifo",4);assert(fsop(WRITE,fd,U(buf),4)==4);assert(fsop(READ,fd,U(buf),4)==4&&!memcmp(buf,"fifo",4));assert(!fsop(CLOSE,fd,0,0));
 assert(!op(MKDIR,"/minixel/a",0,0)&&!op(MKDIR,"/minixel/b",0,0));
 assert(!op(MKDIR,"/minixel/a/child",0,0)&&!op(MKDIR,"/minixel/b/empty",0,0));
 assert(op(RENAME,"/minixel/a","/minixel/a/child/cycle",0)<0);
 assert(!op(RENAME,"/minixel/a/child","/minixel/b/empty",0));
 assert(lookup("/minixel/b/empty/..") == lookup("/minixel/b"));
 assert(!op(RMDIR,"/minixel/a",0,0));
 copy(paths[0],"/minixel/orphan",PATH);fd=fsop(OPENMODE,U(paths[0]),CREATE|RW,0600);assert(fd>=0);
 memcpy(buf,"old",3);assert(fsop(WRITE,fd,U(buf),3)==3);uint orphan=nodes[files[cur->fd[fd]].node].diskino;
 assert(!op(UNLINK,"/minixel/orphan",0,0)&&dirty&&diskorphans==1&&lookup("/minixel/orphan")<0);
 assert(fsop(LSEEK,fd,0,0)==0&&fsop(READ,fd,U(buf),3)==3&&!memcmp(buf,"old",3));
 assert(!fsop(CLOSE,fd,0,0)&&!dirty&&!diskorphans&&!allocated(&minixvolume,2,minixvolume.imap,orphan));
 copy(paths[0],"/minixel/victim",PATH);fd=fsop(OPENMODE,U(paths[0]),CREATE|RW,0600);assert(fd>=0);
 memcpy(buf,"old",3);assert(fsop(WRITE,fd,U(buf),3)==3);
 assert(!op(RENAME,"/minixel/hello","/minixel/victim",0)&&dirty&&diskorphans==1);
 assert(fsop(LSEEK,fd,0,0)==0&&fsop(READ,fd,U(buf),3)==3&&!memcmp(buf,"old",3));
 assert(!fsop(CLOSE,fd,0,0)&&!dirty&&!diskorphans);
 assert(lookup("/minixel/victim")==lookup("/minixel/alias"));
 /* Emulate a reboot: discard RAM namespace and reread the same sectors. */
 memset(nodes,0,sizeof(nodes));memset(names,0,sizeof(names));memset(files,0,sizeof(files));
 diskcontents=0;diskwritable=0;setup();assert(!minixmount(sizeof(image)/512,readsector));
 assert(lookup("/minixel/b/empty/..") == lookup("/minixel/b"));
 assert(lookup("/minixel/012345678901234567890123456789012345678901234567890123456789")>0);assert(nodes[lookup("/minixel/fifo")].type==FIFO);
 created=lookup("/minixel/hard");assert(created>0&&lookup("/minixel/soft")==created&&lookup("/minixel/dir")<0);
 assert(contents(created,0,buf,7)==7&&!memcmp(buf,"pers\0\0\0",7));
 assert(!minixenable(writesector,mark));assert(!op(UNLINK,"/minixel/soft",0,0));assert(!op(UNLINK,"/minixel/hard",0,0));
 assert(!allocated(&minixvolume,2,minixvolume.imap,diskid));
 assert(!dirty);
 /* Full bitmap must return ENOSPC without setting the dirty marker. */
 uchar maps[1024];memcpy(maps,image+3072,1024);memset(image+3072,255,1024);
 assert(op(MKDIR,"/minixel/no-space",0,0)==-28&&!dirty&&minixwriteable());
 copy(paths[0],"/minixel/alias",PATH);fd=fsop(OPENMODE,U(paths[0]),RW,0);assert(fd>=0);
 assert(fsop(LSEEK,fd,1024*1024,0)==1024*1024);memcpy(buf,"X",1);
 assert(fsop(WRITE,fd,U(buf),1)==-28&&!dirty&&minixwriteable());assert(!fsop(CLOSE,fd,0,0));
 memcpy(image+3072,maps,1024);
 /* A failed sector write must not clear the dirty marker or permit more writes. */
 failwrite=1;copy(paths[0],"/minixel/fail",PATH);assert(fsop(OPENMODE,U(paths[0]),CREATE|RW,0644)<0);
 assert(dirty&&!minixwriteable()&&diskfault&&lookup("/minixel/fail")<0);
 puts("MINIX V3: writable VFS, double-indirect allocation, truncate, zero extension, links, rename, deletion, remount and fail-stop PASS");
 return 0;
}
'''


# Separate integration of the image installer with the actual filesystem
# reader. This is not BIOS execution and does not invoke QEMU.
INSTALL_TEST = r"""
static FILE *image;static uint start,sectors;
static int readsector(uint lba,void *dst){
 if(lba>=sectors||fseek(image,(long)(start+lba)*512,SEEK_SET))return -1;
 return fread(dst,1,512,image)==512?0:-1;
}
static int writesector(uint lba,const void *src){
 if(lba>=sectors||fseek(image,(long)(start+lba)*512,SEEK_SET))return -1;
 return fwrite(src,1,512,image)==512?0:-1;
}
static int mark(int v){
 if(fflush(image)||fseek(image,439,SEEK_SET)||fputc(v,image)==EOF)return -1;
 return fflush(image);
}
int main(int argc,char **argv){
 assert(argc==2);image=fopen(argv[1],"r+b");assert(image);
 uchar mbr[512];assert(fread(mbr,1,512,image)==512);
 assert(!memcmp(mbr+432,"MXDISK1\0",8)&&mbr[450]==0x81&&mbr[510]==0x55&&mbr[511]==0xaa);
 start=le32(mbr+454);sectors=le32(mbr+458);assert(start>=2048&&start%2048==0);
 setup();create(1,"dev",DIR,0555,0,0);create(1,"kern",DIR,0555,0,0);procroot=create(1,"proc",DIR,0555,0,0);
 int dev=lookup("/dev");create(dev,"cons",DEV,0600,0,0);
 assert(!minixmount(sectors,readsector)&&minixroot()==1&&!minixenable(writesector,mark));
 assert(nodes[1].diskino==1&&lookup("/dev")==dev&&lookup("/dev/cons")>0);
 int init=lookup("/bin/init");assert(init>0&&nodes[init].diskino&&contents(init,0,buf,4)==4&&!memcmp(buf,"\177ELF",4));
 assert(lookup("/usr/include/stdio.h")>0);
 copy(paths[0],"/minixel/test",PATH);int fd=fsop(OPENMODE,U(paths[0]),CREATE|EXCL|RW,0644);assert(fd>=0);
 memcpy(buf,"disk boot test",14);assert(fsop(WRITE,fd,U(buf),14)==14);assert(!fsop(CLOSE,fd,0,0));
 assert(!fclose(image));image=fopen(argv[1],"rb");assert(image);assert(fread(mbr,1,512,image)==512&&!mbr[439]);
 memset(nodes,0,sizeof(nodes));memset(names,0,sizeof(names));memset(files,0,sizeof(files));
 diskcontents=0;diskwritable=0;setup();create(1,"dev",DIR,0555,0,0);create(1,"kern",DIR,0555,0,0);procroot=create(1,"proc",DIR,0555,0,0);
 assert(!minixmount(sectors,readsector)&&minixroot()==1);
 int id=lookup("/minixel/test");assert(id>0&&contents(id,0,buf,14)==14&&!memcmp(buf,"disk boot test",14));
 assert(!fclose(image));puts("Installed MBR image: actual MINIX reader/writer and reopen PASS");return 0;
}
"""


def guest_test(disk):
    if not shutil.which('qemu-system-i386'):
        raise SystemExit('QEMU unavailable: native disk boot NOT RUN')
    def boot(verify):
        p = subprocess.Popen(['qemu-system-i386','-accel','tcg','-cpu','pentium3',
                              '-m','128M','-boot','c','-display','none','-serial','stdio',
                              '-monitor','none','-nic','none','-no-reboot','-drive',
                              f'file={disk},format=raw,if=ide,index=0'],
                             stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        def prompt():
            out=b'';deadline=time.monotonic()+180
            while not out.endswith(b'# '):
                left=deadline-time.monotonic()
                if left<=0 or not select.select([p.stdout],[],[],left)[0]:
                    raise RuntimeError('disk guest timeout: '+repr(out[-600:]))
                part=os.read(p.stdout.fileno(),8192)
                if not part:raise RuntimeError('disk guest stopped: '+repr(out[-600:]))
                out+=part
                if len(out)>1048576:raise RuntimeError('excessive guest output')
            return out[:-2].replace(b'\r',b'').decode('ascii')
        def cmd(line, expected):
            p.stdin.write((line+'\n').encode());p.stdin.flush()
            got=prompt();assert got==line+'\n'+expected,(line,got,expected)
        try:
            assert prompt()=='Welcome to MINIXEL!\nType help for available commands.\n'
            cmd('cat /kern/storage','state minix-v3-readwrite\nsubtree /\nreadonly 0\n')
            cmd('sh','');cmd('exit','')
            if not verify:
                cmd('echo persistent > /minixel/test; echo $?','0\n')
                cmd('echo root > /home/test; echo $?','0\n')
                cmd('mkdir /minixel/old; mkdir /minixel/old/sub; mv /minixel/old/sub /minixel/new; echo $?','0\n')
                name='x'*60
                cmd('echo long > /minixel/'+name+'; echo $?','0\n')
                cmd("echo 'int main(void){return 42;}' > /home/t.c; mcc /home/t.c -o /home/t; echo $?",'0\n')
                cmd('sync; echo $?','0\n')
            else:
                cmd('cat /minixel/test; cat /home/test','persistent\nroot\n')
                cmd('cat /minixel/'+'x'*60,'long\n')
                cmd('cd /minixel/new; pwd','/minixel/new\n')
                cmd('/home/t; echo $?','42\n')
        finally:
            p.terminate()
            try:p.wait(timeout=3)
            except subprocess.TimeoutExpired:p.kill();p.wait()
    boot(False);boot(True)
    print('Native BIOS disk boot, single banner, disk root, MCC, 60-byte names and reboot persistence PASS')
    if shutil.which('fsck.minix'):
        with disk.open('rb') as f:
            start,sectors=struct.unpack_from('<II',f.read(512),454)
            f.seek(start*512)
            partition=disk.with_suffix('.partition')
            partition.write_bytes(f.read(sectors*512))
        subprocess.run(['fsck.minix','-f',str(partition)],check=True)
        print('Independent Linux fsck.minix PASS')
    else:
        print('fsck.minix unavailable: Linux interoperability NOT RUN')


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--image', type=Path, help='write disposable test image (exclusive create)')
    p.add_argument('--installer', action='store_true', help='also verify a fresh image (requires make diskboot)')
    p.add_argument('--guest', action='store_true', help='boot a fresh disk image twice with QEMU')
    args = p.parse_args()
    if args.image:
        with args.image.open('xb') as f:
            f.write(fixture())
        return
    with tempfile.TemporaryDirectory() as t:
        d=Path(t); img=d/'minix.img';img.write_bytes(fixture())
        c=d/'minix.c'
        base=SRC.split('int main(void){',1)[0].replace('#include "kernel/fs.c"', (ROOT/'kernel/fs.c').read_text().split('\n',1)[1])
        driver=(ROOT/'kernel/minixfs.c').read_text().split('\n',1)[1]
        c.write_text(base+'\n'+driver+'\n'+TEST)
        exe=d/'minix'
        subprocess.run(['cc','-O2','-no-pie','-fno-builtin','-ffunction-sections','-fdata-sections',
                        '-Wno-int-to-pointer-cast','-I',str(ROOT),str(c),'-Wl,--gc-sections','-o',str(exe)],check=True)
        subprocess.run([str(exe),str(img)],check=True)
        if args.installer or args.guest:
            installed=d/'installed.img'
            subprocess.run(['python3',str(ROOT/'tools/install.py'),str(installed),'--fs-mib','32'],check=True)
            with installed.open('rb') as f:
                mbr=f.read(512);start,size=struct.unpack_from('<II',mbr,454)
                assert installed.stat().st_size==(start+size)*512
                boot=(ROOT/'build/diskboot.bin').read_bytes();kernel=(ROOT/'build/kernel.bin').read_bytes()
                assert f.read(len(boot))==boot
                f.seek(5*512);assert f.read(len(kernel))==kernel and f.tell()<=start*512
            c.write_text(base+'\n'+driver+'\n'+INSTALL_TEST)
            subprocess.run(['cc','-O2','-no-pie','-fno-builtin','-ffunction-sections','-fdata-sections',
                            '-Wno-int-to-pointer-cast','-I',str(ROOT),str(c),'-Wl,--gc-sections','-o',str(exe)],check=True)
            subprocess.run([str(exe),str(installed)],check=True)
            rejected=subprocess.run(['python3',str(ROOT/'tools/install.py'),str(installed)],capture_output=True)
            assert rejected.returncode and b'FileExistsError' in rejected.stderr
            print('Installer: boot payload placement, partition bounds and overwrite refusal PASS')
            if args.guest:
                native=d/'native.img'
                subprocess.run(['python3',str(ROOT/'tools/install.py'),str(native),'--fs-mib','32'],check=True)
                guest_test(native)


if __name__=='__main__':
    main()
