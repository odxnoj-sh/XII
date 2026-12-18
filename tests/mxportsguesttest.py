#!/usr/bin/env python3
"""Run the staged ports in a disposable MINIXEL VM, no persistent disk."""
import argparse, os, select, shutil, subprocess, time
from pathlib import Path
ROOT=Path(__file__).resolve().parent.parent

def main():
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--miniz',action='store_true');ap.add_argument('--default',action='store_true',help='test /bin command names after SBASE_DEFAULT=1');a=ap.parse_args()
    iso=ROOT/'dist/minixel.iso'
    if not iso.is_file():raise SystemExit('Build dist/minixel.iso first')
    if not shutil.which('qemu-system-i386'):raise SystemExit('QEMU missing: guest not tested')
    p=subprocess.Popen(['qemu-system-i386','-accel','tcg','-cpu','pentium3','-m','128M','-cdrom',str(iso),'-boot','d','-display','none','-monitor','none','-serial','stdio','-no-reboot','-nic','none'],stdin=subprocess.PIPE,stdout=subprocess.PIPE)
    def prompt():
        b=b'';deadline=time.monotonic()+120
        while not b.endswith(b'# '):
            left=deadline-time.monotonic()
            if left<=0 or not select.select([p.stdout],[],[],left)[0]:raise RuntimeError('guest timeout '+repr(b[-600:]))
            x=os.read(p.stdout.fileno(),8192)
            if not x:raise RuntimeError('guest stopped '+repr(b[-600:]))
            b+=x
            if len(b)>1024*1024:raise RuntimeError('excessive output')
        return b[:-2].replace(b'\r',b'').decode('ascii','replace')
    def cmd(s):
        if a.default:s=s.replace('sbase-','')
        p.stdin.write((s+'\n').encode());p.stdin.flush();out=prompt();assert out.startswith(s+'\n'),(s,out);return out[len(s)+1:]
    def expect(s,w):
        got=cmd(s);assert got==w,(s,got,w)
    try:
        prompt()
        expect('echo alpha > /tmp/pa','');expect('echo alpha >> /tmp/pa','');expect('echo beta >> /tmp/pa','')
        expect('sbase-cat /tmp/pa; echo $?','alpha\nalpha\nbeta\n0\n')
        expect('sbase-head -n 2 /tmp/pa; echo $?','alpha\nalpha\n0\n')
        expect('sbase-uniq -c /tmp/pa; echo $?','      2 alpha\n      1 beta\n0\n')
        expect('sbase-cat /tmp/pa > /tmp/pb; echo $?','0\n');expect('sbase-cmp /tmp/pa /tmp/pb; echo $?','0\n')
        expect('echo different >> /tmp/pb','');expect('sbase-cmp -s /tmp/pa /tmp/pb; echo $?','1\n')
        assert cmd('sbase-uniq /tmp/pa /tmp/pa; echo $?').endswith('1\n')
        expect('sbase-cat /tmp/pa; echo $?','alpha\nalpha\nbeta\n0\n')
        expect('sbase-echo hello world; echo $?','hello world\n0\n')
        expect('sbase-echo -n hello; echo x','hellox\n')
        expect('sbase-true; echo $?','0\n')
        expect('sbase-false; echo $?','1\n')
        expect('sbase-basename /a/b.txt .txt; echo $?','b\n0\n')
        expect('sbase-dirname /a/b; echo $?','/a\n0\n')
        expect('sbase-sleep 0; echo $?','0\n')
        expect('sbase-sleep 1; echo $?','0\n')
        expect('cd /tmp; sbase-pwd -P; echo $?','/tmp\n0\n')
        expect('cd /; export MXPORT=hello; sbase-printenv MXPORT; echo $?','hello\n0\n')
        expect('sbase-printenv MXPORT_MISSING; echo $?','1\n')
        expect('sbase-link /tmp/pa /tmp/pl; echo $?','0\n')
        expect('sbase-cmp /tmp/pa /tmp/pl; echo $?','0\n')
        expect('sbase-unlink /tmp/pl; echo $?','0\n')
        expect('sbase-cat /tmp/pa; echo $?','alpha\nalpha\nbeta\n0\n')
        expect('mkdir /tmp/pd; mkdir /tmp/pd/sub','')
        expect('sbase-rmdir /tmp/pd/sub; echo $?','0\n')
        expect('sbase-rmdir /tmp/pd; echo $?','0\n')
        expect('sbase-yes x | sbase-head -n 3','x\nx\nx\n')
        expect('sbase-grep -n beta /tmp/pa; echo $?','3:beta\n0\n')
        expect('sbase-env -i X=hello; echo $?','X=hello\n0\n')
        expect('sbase-echo data | sbase-tee /tmp/pt; echo $?','data\n0\n')
        expect('sbase-cat /tmp/pt','data\n')
        expect('echo alpha > /tmp/p1; echo beta >> /tmp/p1','')
        expect('echo beta > /tmp/p2; echo gamma >> /tmp/p2','')
        expect('sbase-comm -12 /tmp/p1 /tmp/p2; echo $?','beta\n0\n')
        expect('sbase-tty; echo $?','/dev/cons\n0\n')
        expect('sbase-wc -l /tmp/pa; echo $?','3 /tmp/pa\n0\n')
        expect('sbase-split -l 1 /tmp/pa /tmp/pp; echo $?','0\n')
        expect('sbase-cat /tmp/ppaa /tmp/ppab /tmp/ppac','alpha\nalpha\nbeta\n')
        expect('sbase-cat /tmp/pa | sbase-sponge /tmp/pa; echo $?','0\n')
        expect('sbase-cat /tmp/pa','alpha\nalpha\nbeta\n')
        expect('sbase-seq 3; echo $?','1\n2\n3\n0\n')
        print('Native sbase: 25 utilities and filesystem/environment/pipe scenarios PASS',flush=True)
        lines=['#include <string.h>','#include <stdlib.h>','int main(void){',
               'char b[8];','if(strlcpy(b,"hello",4)!=5||strcmp(b,"hel"))return 1;',
               'if(strlcat(b,"lo",8)!=5||strcmp(b,"hello"))return 2;',
               'lldiv_t d=lldiv(-1234567890123456LL,97LL);',
               'if(d.quot*97LL+d.rem!=-1234567890123456LL)return 3;',
               'return 42;}']
        for i,line in enumerate(lines):
            expect("echo '"+line+"' "+('>' if not i else '>>')+' /tmp/picolibc-r2.c','')
        expect('mcc -I /usr/include -c /tmp/picolibc-r2.c -o /tmp/pico.o; echo $?','0\n')
        expect('mcc --link /tmp/pico.o /usr/lib/crt0.o /usr/lib/libc.mxa -o /tmp/pico; echo $?','0\n')
        expect('/tmp/pico; echo $?','42\n')
        print('Native MCC and additional Picolibc functions PASS',flush=True)
        if a.miniz:
            expect('mz c /tmp/pa /tmp/pa.z; echo $?','0\n')
            expect('mz d /tmp/pa.z /tmp/pc; echo $?','0\n')
            expect('sbase-cmp /tmp/pa /tmp/pc; echo $?','0\n')
            assert cmd('mz d /tmp/pa /tmp/bad; echo $?').endswith('1\n')
            assert cmd('mz c /tmp/pa /tmp/pc; echo $?').endswith('1\n')
            expect('sbase-cmp /tmp/pa /tmp/pc; echo $?','0\n')
            expect('true > /tmp/empty; mz c /tmp/empty /tmp/empty.z; echo $?','0\n')
            expect('mz d /tmp/empty.z /tmp/empty.out; echo $?','0\n')
            expect('sbase-cmp /tmp/empty /tmp/empty.out; echo $?','0\n')
            print('Native miniz: compress/decompress, invalid input and output protection PASS',flush=True)
    finally:
        p.terminate()
        try:p.wait(timeout=3)
        except subprocess.TimeoutExpired:p.kill();p.wait()
if __name__=='__main__':main()
