#!/usr/bin/env python3
"""Build the native MCC SDK on the host, using MCC's POSIX I/O shim.
No host libc is linked into the generated MXO3 objects or MXL1 archive.
"""
import argparse, re, os, runpy, shutil, subprocess, tempfile
from pathlib import Path
ROOT=Path(__file__).resolve().parent.parent

def compiler(d,sanitize=False):
    d=Path(d);d.mkdir(parents=True,exist_ok=True)
    shim=runpy.run_path(str(ROOT/'tests/editorcompilertest.py'))['SHIM']
    (d/'shim.h').write_text(shim)
    (d/'host.c').write_text((ROOT/'user/mcc.c').read_text().replace('#include "u.h"','#include "shim.h"').replace('#include "../ports/mcc-version.h"',f'#include "{ROOT}/ports/mcc-version.h"').replace('struct stat ','struct mxstat '))
    flags=['-O2'] if not sanitize else ['-O1','-g','-fsanitize=address,undefined','-fno-sanitize-recover=all','-fno-omit-frame-pointer','-no-pie']
    subprocess.run(['cc',*flags,str(d/'host.c'),'-o',str(d/'mcc')],check=True)
    return d/'mcc'

def invoke(mcc,*args):
    e=dict(os.environ,ASAN_OPTIONS='detect_leaks=0:abort_on_error=1',UBSAN_OPTIONS='halt_on_error=1')
    p=subprocess.run([str(mcc),*map(str,args)],env=e,capture_output=True,timeout=60)
    if p.returncode:raise RuntimeError(f'{args}: {p.stderr.decode(errors="replace")}')
    return p.stdout

def verify_abi():
    body=re.search(r'enum\s*\{\s*READ\s*=\s*1,(.*?)NSYS\s*\}',(ROOT/'abi.h').read_text(),re.S).group(1)
    names=['READ']+[x.strip() for x in body.split(',') if x.strip()]
    actual=dict((n,int(v)) for n,v in re.findall(r'^#define MX_SYS_(\w+) (\d+)$',(ROOT/'libc/include/mxabi.h').read_text(),re.M))
    expected={n:i for i,n in enumerate(names,1)}
    if actual!=expected:raise RuntimeError('SDK/kernel syscall ABI mismatch')

def build(d,sanitize=False):
    verify_abi()
    d=Path(d).resolve();mcc=compiler(d,sanitize);objs=[]
    for s in sorted((ROOT/'libc/src').glob('*.c')):
        o=d/(s.stem+'.o');invoke(mcc,'-c','-I',ROOT/'libc/include',s,'-o',o)
        if s.stem!='start':objs.append(o)
    invoke(mcc,'--archive',*objs,'-o',d/'libc.mxa')
    return mcc,d/'start.o',d/'libc.mxa'

def main():
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--stage',action='store_true',help='stage SDK in root/usr/include and root/usr/lib');ap.add_argument('--sanitize',action='store_true');ap.add_argument('--replace-sdk',action='store_true',help='back up and replace previously staged SDK files');a=ap.parse_args()
    if a.replace_sdk and not a.stage:ap.error('--replace-sdk requires --stage')
    dest=ROOT/'build/mxlibc';dest.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='mxlibc-') as t:
        _,crt,lib=build(t,a.sanitize)
        files={dest/'crt0.o':crt,dest/'libc.mxa':lib}
        if a.stage:
            fs=(ROOT/'kernel/fs.c').read_text()
            for path in ('/usr/include','/usr/include/sys','/usr/lib'):
                if '"'+path+'"' not in fs:raise RuntimeError('missing boot directory '+path)
            for p in (ROOT/'libc/include').rglob('*.h'):files[ROOT/'root/usr/include'/p.relative_to(ROOT/'libc/include')]=p
            files[ROOT/'root/usr/lib/crt0.o']=crt;files[ROOT/'root/usr/lib/libc.mxa']=lib
        # Reject foreign stage files; allow updating only byte-identical installed files or previously built SDK files.
        for p,s in files.items():
            if p.is_symlink() or any(q.is_symlink() for q in p.parents if q!=ROOT):raise RuntimeError('symlink '+str(p))
            if s.stat().st_size>2*1024*1024:raise RuntimeError('native file size limit '+str(s))
            if a.stage and p.is_relative_to(ROOT/'root') and p.exists() and p.read_bytes()!=s.read_bytes() and not a.replace_sdk:
                raise RuntimeError('different SDK file already staged; remove explicitly before restaging: '+str(p))
        backup=None
        saved={p:p.read_bytes() if p.exists() else None for p in files}
        changed=[p for p in files if saved[p]!=files[p].read_bytes()]
        if a.replace_sdk and any(p.is_relative_to(ROOT/'root') and saved[p] is not None for p in changed):
            (ROOT/'local').mkdir(exist_ok=True)
            backup=Path(tempfile.mkdtemp(prefix='sdk-backup-',dir=ROOT/'local'))
            for p in changed:
                if saved[p] is not None:
                    q=backup/p.relative_to(ROOT);q.parent.mkdir(parents=True,exist_ok=True);q.write_bytes(saved[p])
            print('SDK backup:',backup)
        def replace(p,data):
            p.parent.mkdir(parents=True,exist_ok=True)
            with tempfile.NamedTemporaryFile(dir=p.parent,delete=False) as f:
                tmp=Path(f.name);f.write(data)
            try:tmp.chmod(0o644);os.replace(tmp,p)
            finally:tmp.unlink(missing_ok=True)
        written=[]
        try:
            for p in changed:
                replace(p,files[p].read_bytes());written.append(p)
        except Exception:
            for p in reversed(written):
                if saved[p] is None:p.unlink(missing_ok=True)
                else:replace(p,saved[p])
            raise
        print('MCC-built archive:',lib.stat().st_size,'bytes; startup:',crt.stat().st_size,'bytes')
        print('SDK staged; rebuild ISO.' if a.stage else 'SDK built in build/mxlibc.')
if __name__=='__main__':main()
