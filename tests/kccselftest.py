#!/usr/bin/env python3
import os
import runpy
import select
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SHIM = runpy.run_path(str(ROOT / 'tests/editorcompilertest.py'))['SHIM']
HEADER = '''#include "abi.h"
int mx_call(int,unsigned long,unsigned long,unsigned long);
#define S(n,a,b,c) mx_call(n,(uint)(a),(uint)(b),(uint)(c))
#define open(p,f) S(OPEN,p,f,0)
#define close(f) S(CLOSE,f,0,0)
#define read(f,b,n) S(READ,f,b,n)
#define write(f,b,n) S(WRITE,f,b,n)
#define stat(p,s) S(STAT,p,s,0)
int len(const char *);int eq(const char *,const char *);int put(int,const char *);
int send(int,const void *,int);void number(int,uint);void exit(int);char *getenv(const char *);
void *malloc(uint);void *calloc(uint,uint);void *realloc(void *,uint);void free(void *);
'''
RUNTIME = '''#include <stdio.h>
#include <string.h>
#include <unistd.h>
int len(const char *s){return strlen(s);}
int eq(const char *a,const char *b){return !strcmp(a,b);}
int send(int f,const void *s,int n){const char *p=s;while(n){int k=write(f,p,n);if(k<=0)return -1;p+=k;n-=k;}return 0;}
int put(int f,const char *s){return send(f,s,strlen(s));}
void number(int f,unsigned n){char b[16];sprintf(b,"%u",n);put(f,b);}
'''


def source(text):
    text = text.replace('"../ports/kcc-version.h"', '"kcc-version.h"')
    for old in ('DATA_MAX (1024*1024)', 'IMAGE_MAX (2*1024*1024)'):
        assert text.count('#define ' + old) == 1
        text = text.replace(old, old.split()[0] + ' (4*1024*1024)')
    return text


def disk(d, files):
    image = d / 'disk.img'
    subprocess.run([sys.executable, 'tools/install.py', image, '--fs-mib', '32'], cwd=ROOT, check=True, stdout=subprocess.DEVNULL)
    pack = (ROOT / 'build/root').read_bytes()
    for name in files:
        data = (d / name).read_bytes()
        pack += struct.pack('<I64s', len(data), f'/home/{name}'.encode()) + data
    with image.open('r+b') as f:
        start = struct.unpack_from('<I', f.read(512), 454)[0]
        runpy.run_path(str(ROOT / 'tools/install.py'))['format_minix'](f, start * 512, 32768, pack)
    return image


def prompt(p):
    out, end = b'', time.monotonic() + 90
    while not out.endswith(b'# '):
        assert select.select([p.stdout], [], [], max(0, end - time.monotonic()))[0], out[-400:]
        data = os.read(p.stdout.fileno(), 4096)
        assert data, out[-400:]
        out += data
    return out.decode().replace('\r', '')


def command(p, line):
    p.stdin.write(line.encode() + b'\n')
    p.stdin.flush()
    return prompt(p)


def main():
    with tempfile.TemporaryDirectory() as t:
        d = Path(t)
        text = source((ROOT / 'user/kcc.c').read_text())
        for name, body in (('kcc.c', text), ('u.h', HEADER), ('rt.c', RUNTIME), ('shim.h', SHIM),
                           ('kcc-version.h', (ROOT / 'ports/kcc-version.h').read_text()), ('abi.h', (ROOT / 'abi.h').read_text()),
                           ('host.c', text.replace('"u.h"', '"shim.h"').replace('struct stat ', 'struct mxstat '))):
            (d / name).write_text(body)
        subprocess.run(['cc', '-O2', '-w', 'host.c', '-o', 'kcc'], cwd=d, check=True)
        lib = ROOT / 'root/usr/lib'
        for args in (['-c', '-I', ROOT / 'libc/include', 'kcc.c', '-o', 'kcc.o'], ['-c', '-I', ROOT / 'libc/include', 'rt.c', '-o', 'rt.o'],
                     ['--link', 'kcc.o', 'rt.o', lib / 'crt0.o', lib / 'libc.mxa', '-o', 'self']):
            subprocess.run(['./kcc', *args], cwd=d, check=True)
        image = disk(d, ('kcc.c', 'rt.c', 'u.h', 'abi.h', 'kcc-version.h', 'kcc.o', 'rt.o', 'self'))
        p = subprocess.Popen(['qemu-system-i386', '-accel', 'tcg', '-m', '32M', '-drive', f'file={image},format=raw,if=ide',
                              '-display', 'none', '-monitor', 'none', '-serial', 'stdio', '-nic', 'none', '-no-reboot'],
                             stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        try:
            prompt(p)
            for line in ('cd /home; chmod 755 self', './self -c kcc.c -o k.o && cmp k.o kcc.o', './self -c rt.c -o r.o && cmp r.o rt.o',
                         './self --link k.o r.o /usr/lib/crt0.o /usr/lib/libc.mxa -o next && cmp next self'):
                out = command(p, line + '; echo status $?')
                assert out.endswith('\nstatus 0\n# '), out
        finally:
            p.kill()
            p.wait()
    print('KCC compiled by itself recompiles its source in XII to identical objects and executable: PASS')


if __name__ == '__main__':
    main()
