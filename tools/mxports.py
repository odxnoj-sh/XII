#!/usr/bin/env python3
"""Build selected upstream ports using MCC, never a target GCC fallback."""
import argparse, hashlib, json, os, re, shutil, subprocess, tempfile, zlib
from pathlib import Path
import sys
sys.path.append(str(Path(__file__).resolve().parent.parent / "tests"))
from mxlibc import ROOT, build, invoke
from mxlibctest import Kernel
from mccemu import CPU
SBASE_DEFAULT=('cat','cmp','head','uniq','echo','true','false','basename','dirname','sleep')+('pwd','printenv','unlink','link','rmdir','yes','tty','env','tee','comm','grep','wc','split','sponge','seq')
# Pinned michaelforney/sbase c546c3a5724c81cee9a11d816a38ccdf17472129.
# bc is excluded because the pinned tree ships only bc.y and no yacc is
# available in the build environment; tftp is networking and excluded.
SBASE_ALL=('basename','cal','cat','chgrp','chmod','chown','chroot','cksum',
 'cmp','cols','comm','cp','cron','cut','date','dc','dd','dirname','du',
 'echo','ed','env','expand','expr','false','find','flock','fold','getconf',
 'grep','head','hostname','join','kill','link','ln','logger','logname',
 'ls','make','md5sum','mkdir','mkfifo','mknod','mktemp','mv','nice','nl',
 'nohup','od','paste','pathchk','printenv','printf','pwd','readlink',
 'renice','rev','rm','rmdir','sed','seq','setsid','sha1sum','sha224sum',
 'sha256sum','sha384sum','sha512-224sum','sha512-256sum','sha512sum',
 'sleep','sort','split','sponge','strings','sync','tail','tar','tee','test',
 'time','touch','tr','true','tsort','tty','uname','unexpand','uniq',
 'unlink','uudecode','uuencode','wc','which','whoami','xargs','xinstall','yes')
MINIZ_REV='293d4db1b7d0ffee9756d035b9ac6f7431ef8492'
MINIZ=('miniz.c','miniz_tdef.c','miniz_tinfl.c','miniz.h','miniz_common.h','miniz_tdef.h','miniz_tinfl.h','miniz_zip.h')
# Keep comments, literals and include names untouched. Rewrite long identifier
# tokens consistently in the isolated copy, including macro identifiers.
TOK=re.compile(r'/\*[\s\S]*?\*/|//[^\n]*|"(?:\\[\s\S]|[^"\\])*"|\'(?:\\[\s\S]|[^\'\\])*\'|[A-Za-z_]\w*',re.ASCII)
def shorten(sources):
    ids={t.group() for s in sources.values() for t in TOK.finditer(s) if re.fullmatch(r'[A-Za-z_]\w*',t.group(),re.ASCII)}
    names={}
    for x in sorted(ids):
        if len(x)>31:
            y='mxz_'+hashlib.sha256(x.encode()).hexdigest()[:24]
            if y in ids or y in names.values():raise RuntimeError('identifier mapping collision')
            names[x]=y
    return {k:TOK.sub(lambda t:names.get(t.group(),t.group()),v) for k,v in sources.items()},names

def sbase(mcc,crt,lib,d,names=None):
    s=ROOT/'ports/sbase'; out={}
    inc=('-I',ROOT/'libc/include','-I',s,'-I',d)
    # The pinned tree contains only bc.y. There is no yacc in the build
    # environment, so bc is not built and is not silently replaced.
    generated=d/'getconf.h'
    if not generated.exists():
        script=s/'scripts/getconf.sh'
        if not script.is_file():raise RuntimeError('pinned sbase getconf script missing')
        p=subprocess.run(['sh',str(script)],cwd=d,capture_output=True,text=True)
        if p.returncode:raise RuntimeError('getconf.h generation failed: '+p.stderr)
        generated.write_text(p.stdout)
    def compile_one(src,objpath):
        invoke(mcc,'-c',*inc,src,'-o',objpath);return objpath
    # libutf and libutil are built once from the pinned upstream sources.
    utf=[]
    for src in sorted((s/'libutf').glob('*.c')):
        utf.append(compile_one(src,d/('utf-'+src.stem+'.o')))
    utfab=d/'libutf.mxa'
    if utfab.exists():utfab.unlink()
    invoke(mcc,'--archive',*utf,'-o',utfab)
    util=[]
    for src in sorted((s/'libutil').glob('*.c')):
        if src.name=='reallocarray.c':
            # MINIXEL libc already provides POSIX reallocarray. Build the
            # identically licensed glue copy so the sbase helpers (and only
            # their public BSD spelling) remain available without a
            # duplicate definition when the static libc archive is linked.
            src=s/'glue/reallocarray.c'
        util.append(compile_one(src,d/('util-'+src.stem+'.o')))
    utilab=d/'libutil.mxa'
    if utilab.exists():utilab.unlink()
    invoke(mcc,'--archive',*util,'-o',utilab)
    def obj(name):
        p=d/('sbase-'+name+'.o')
        if p.exists():p.unlink()
        if name=='uniq':
            return [compile_one(s/'glue/uniq.c',p)]
        if name=='seq':
            return [compile_one(s/'glue/seq.c',p)]
        if name in ('rev','od','cron'):
            return [compile_one(s/f'glue/{name}.c',p)]
        if name=='make':
            for src in sorted((s/'make').glob('*.c')):
                compile_one(src,d/('make-'+src.stem+'.o'))
            return [d/('make-'+src.stem+'.o') for src in sorted((s/'make').glob('*.c'))]
        return [compile_one(s/(name+'.c'),p)]
    order=names if names is not None else list(SBASE_DEFAULT)
    for name in order:
        if name not in SBASE_ALL:raise RuntimeError('unknown sbase command '+name)
        objs=obj(name)
        p=d/name
        if p.exists():p.unlink()
        invoke(mcc,'--link',*objs,utfab,utilab,crt,lib,'-o',p)
        # Keep the historical mapping key while allowing plain staged names.
        out['sbase-'+name]=p
        print(name,'MCC compile/link PASS',p.stat().st_size,'bytes',flush=True)
    return out

def sbtest(out):
    def case(name,args,data=b'a\na\nb\n',other=None,want=None,rc=0,stdin=False,failwrite=False,alias=False):
        c=CPU(out['sbase-'+name].read_bytes(),argv=[('sbase-'+name).encode(),*[x.encode() for x in args]])
        k=Kernel(c);k.files.update({'/a':bytearray(data),'/b':bytearray(data if other is None else other)});k.ids.update({'/a':10,'/b':10 if alias else 11});k.failwrite=failwrite
        if stdin:k.fds[0]=['/a',0,0]
        status,stdout=c.run(limit=5000000,syscall=k.call)
        assert status==rc,(name,args,status,stdout)
        if want is not None:assert stdout==want,(name,args,stdout,want)
        if rc==0:assert not {i for i in k.fds if i>=3},(name,args,k.fds)
        if alias:assert bytes(k.files['/a'])==data and bytes(k.files['/b'])==data
    case('cat',['/a'],data=b'one\x00two\xff\n',want=b'one\x00two\xff\n')
    case('cat',['-u','/a','/b'],want=b'a\na\nb\na\na\nb\n')
    case('cat',[],stdin=True,want=b'a\na\nb\n')
    case('cat',['/missing'],rc=1);case('cat',['/a'],rc=1,failwrite=True)
    case('cmp',['/a','/b'],want=b'')
    case('cmp',['-s','/a','/b'],other=b'a\nb\n',want=b'',rc=1)
    case('cmp',['/a','/missing'],rc=2)
    case('head',['-n','1','/a'],want=b'a\n')
    case('head',['-2','/a'],want=b'a\na\n')
    case('head',['-n0','/a'],want=b'')
    case('head',['-n','none','/a'],rc=1)
    case('head',['-n','1','/a'],data=b'x'*5000+b'\nlast',want=b'x'*5000+b'\n')
    case('head',['/a'],data=b'last',want=b'last')
    case('uniq',['-c','/a'],want=b'      2 a\n      1 b\n')
    case('uniq',['-d','/a'],want=b'a\n')
    case('uniq',['-u','/a'],want=b'b\n')
    case('uniq',['-f','1','/a'],data=b'1 x\n2 x\n3 y\n',want=b'1 x\n3 y\n')
    case('uniq',['/a','/b'],rc=1,alias=True)
    case('uniq',['/a'],data=b'\x00a\n\x00a\nlast',want=b'\x00a\nlast')
    case('echo',[],want=b'\n')
    case('echo',['hello','world'],want=b'hello world\n')
    case('echo',['-n','hello','world'],want=b'hello world')
    case('echo',['','x',''],want=b' x \n')
    case('echo',['x'],rc=1,failwrite=True)
    case('true',[],want=b'')
    case('true',['ignored'],want=b'')
    case('false',[],want=b'',rc=1)
    case('false',['ignored'],want=b'',rc=1)
    case('basename',['/a/b.txt','.txt'],want=b'b\n')
    case('basename',['///'],want=b'/\n')
    case('basename',['a','longsuffix'],want=b'a\n')
    case('basename',['abc','abc'],want=b'abc\n')
    case('basename',['--','-file'],want=b'-file\n')
    case('basename',[],rc=1)
    case('dirname',['/a/b///'],want=b'/a\n')
    case('dirname',['a'],want=b'.\n')
    case('dirname',['///'],want=b'/\n')
    case('dirname',[''],want=b'.\n')
    case('dirname',[],rc=1)
    case('sleep',['0'],want=b'')
    case('sleep',['1'],want=b'')
    case('sleep',['not-a-number'],rc=1)
    case('sleep',['-1'],rc=1)
    case('sleep',['4294967296'],rc=1)
    print('sbase: 45 r1 execution/error scenarios PASS (MCC i386 + syscall model; not QEMU)',flush=True)
    from mxbase_r2test import extended
    extended(out)
    from mxbase_moretest import extended_more
    extended_more(out)
    from mxbase_finish_test import extended_finish
    extended_finish(out)

def miniz(mcc,crt,lib,d,upstream):
    head=subprocess.check_output(['git','-C',str(upstream),'rev-parse','HEAD'],text=True).strip()
    if head!=MINIZ_REV:raise RuntimeError('miniz source must be pinned at '+MINIZ_REV)
    if subprocess.check_output(['git','-C',str(upstream),'status','--porcelain','--untracked-files=no'],text=True).strip():
        raise RuntimeError('miniz tracked source is modified; use clean pinned checkout')
    s=d/'miniz-src';s.mkdir()
    original={}
    for n in (*MINIZ,'LICENSE'):
        data=(upstream/n).read_bytes()
        committed=subprocess.check_output(['git','-C',str(upstream),'show',f'{MINIZ_REV}:{n}'])
        if data!=committed:raise RuntimeError('miniz worktree differs from pinned blob: '+n)
        original[n]=data
    sources={n:original[n].decode('utf-8') for n in MINIZ}
    # The CMake-generated export header is not in the upstream source tree.
    sources['miniz_export.h']='#ifndef MINIZ_EXPORT_H\n#define MINIZ_EXPORT_H\n#define MINIZ_EXPORT\n#endif\n'
    sources['mz.c']=(ROOT/'ports/miniz/mz.c').read_text()
    sourcehash={n:hashlib.sha256(v.encode()).hexdigest() for n,v in sources.items()}
    # Force configuration via a header before all source includes; -D accepts
    # only short names in this MCC version, hence configure before renaming.
    cfg='''#define MINIZ_NO_ARCHIVE_APIS 1
#define MINIZ_NO_STDIO 1
#define MINIZ_NO_TIME 1
#define MINIZ_NO_ZLIB_COMPATIBLE_NAMES 1
#define MINIZ_LITTLE_ENDIAN 1
#define MINIZ_USE_UNALIGNED_LOADS_AND_STORES 0
'''
    sources['mx_config.h']=cfg
    # MCC's current 4KiB local frame limit cannot fit tinfl_decompressor.
    # The three optional whole-buffer/callback convenience routines are not
    # used by mz_compress2/mz_uncompress2. Keep the actual core inflater.
    infl=sources['miniz_tinfl.c'];start=infl.find('void *tinfl_decompress_mem_to_heap(')
    end=infl.find('#ifndef MINIZ_NO_MALLOC',start)
    if start<0 or end<0 or 'tinfl_decompress_mem_to_mem(' not in infl[start:end] or 'tinfl_decompress_mem_to_callback(' not in infl[start:end]:
        raise RuntimeError('unrecognized upstream inflater layout; no blind patch')
    sources['miniz_tinfl.c']=infl[:start]+'#if 0 /* optional stack-heavy convenience helpers omitted */\n'+infl[start:end]+'#endif\n'+infl[end:]
    for n in tuple(sources):
        if n.endswith('.c'):sources[n]='#include "mx_config.h"\n'+sources[n]
    sources,names=shorten(sources)
    for n,v in sources.items():(s/n).write_text(v)
    (s/'identifier-map.json').write_text(json.dumps(names,indent=2)+'\n');(s/'source-sha256.json').write_text(json.dumps({'revision':MINIZ_REV,'files':sourcehash,'upstream_sha256':{n:hashlib.sha256(v).hexdigest() for n,v in original.items()}},indent=2)+'\n')
    license=upstream/'LICENSE'
    if not license.is_file():raise RuntimeError('miniz LICENSE missing')
    shutil.copyfile(license,s/'LICENSE')
    objects=[]
    for n in ('miniz','miniz_tdef','miniz_tinfl','mz'):
        o=d/(n+'.o');print('MCC compiling',n,flush=True)
        opts=('-I',ROOT/'libc/include','-I',s,s/(n+'.c'))
        try:invoke(mcc,'-c',*opts,'-o',o)
        except RuntimeError as error:
            pp=d/(n+'.i')
            try:
                invoke(mcc,'-E',*opts,'-o',pp)
                match=re.search(r'mcc: line (\d+):',str(error))
                print('Preprocessed source:',pp,flush=True)
                if match:
                    lines=pp.read_text().splitlines();at=int(match[1]);print('MCC diagnostic context:',flush=True)
                    for i in range(max(1,at-5),min(len(lines),at+5)+1):
                        print(f'{">" if i==at else " "} {i:5}: {lines[i-1]}',flush=True)
            except (OSError,RuntimeError) as diag:
                print('Could not produce preprocessed diagnostic:',diag,flush=True)
            raise
        objects.append(o)
    exe=d/'mz';invoke(mcc,'--link',*objects,crt,lib,'-o',exe)
    print('miniz frontend MCC compile/link PASS',flush=True)
    # Same frontend and library, with bounded buffers for interpreter execution.
    testobj=d/'mztest.o';testexe=d/'mztest'
    invoke(mcc,'-c','-DMAX_RAW=4096','-DMAX_INPUT=8192','-I',ROOT/'libc/include','-I',s,s/'mz.c','-o',testobj)
    invoke(mcc,'--link',*objects[:3],testobj,crt,lib,'-o',testexe)
    mztest(testexe)
    return {'mz':exe}

def mztest(exe):
    def run(mode,data,existing=None,expected=0):
        c=CPU(exe.read_bytes(),argv=[b'mz',mode.encode(),b'/a',b'/b']);k=Kernel(c)
        # miniz's compressor state can exceed the ordinary 64KiB model heap.
        k.cap=2*1024*1024;k.heap.extend(bytes(k.cap-len(k.heap)))
        for i,(lo,hi,buf,flags) in enumerate(c.mem):
            if buf is k.heap:c.mem[i]=(lo,lo+k.cap,buf,flags);break
        k.files['/a']=bytearray(data);k.ids['/a']=10
        if existing is not None:k.files['/b']=bytearray(existing);k.ids['/b']=11
        status,output=c.run(limit=30000000,syscall=k.call)
        assert status==expected,(mode,status,output)
        assert not k.fds,(mode,k.fds)
        if expected:
            if existing is None:assert '/b' not in k.files
            else:assert bytes(k.files['/b'])==existing
            return b''
        return bytes(k.files['/b'])
    payload=b'MINIXEL\x00'*20+bytes(range(64))
    compressed=run('c',payload);assert zlib.decompress(compressed)==payload
    assert run('d',zlib.compress(payload,6))==payload
    assert zlib.decompress(run('c',b''))==b''
    assert run('d',zlib.compress(b''))==b''
    run('d',zlib.compress(payload)[:-1],expected=1)
    corrupt=bytearray(zlib.compress(payload));corrupt[-1]^=1
    run('d',bytes(corrupt),expected=1)
    run('d',b'invalid',expected=1)
    run('d',zlib.compress(payload)+b'junk',expected=1)
    run('c',payload,existing=b'old',expected=1)
    print('miniz: zlib interoperability, malformed/trailing stream and output protection PASS (syscall model)',flush=True)

def bearssl(mcc,crt,lib,d,archive):
    import tarfile
    digest='6705bba1714961b41a728dfc5debbe348d2966c117649392f8c8139efc83ff14'
    if hashlib.sha256(archive.read_bytes()).hexdigest()!=digest:
        raise RuntimeError('BearSSL 0.6 archive checksum mismatch')
    with tarfile.open(archive) as tar:
        tar.extractall(d,filter='data')
    source=d/'bearssl-0.6'
    objects=[]
    flags=['-I',ROOT/'libc/include','-I',source/'inc','-I',source/'src']
    # Use MCC's lazy archive linking. Each shard fits its 2 MiB object limit.
    for f in sorted((source/'src').rglob('*.c')):
        o=d/('br-'+f.stem+'.o')
        invoke(mcc,'-c',*flags,f,'-o',o)
        objects.append(o)
    libs=[]
    for i in range(0,len(objects),32):
        libpart=d/f'bearssl-{i}.mxa'
        invoke(mcc,'--archive',*objects[i:i+32],'-o',libpart)
        libs.append(libpart)
    app=d/'httpsget.o'
    invoke(mcc,'-c',*flags,ROOT/'ports/bearssl/httpsget.c','-o',app)
    invoke(mcc,'--link',app,crt,lib,*libs,'-o',d/'httpsget')
    invoke(mcc,'-c',*flags,ROOT/'ports/mxp/mxp.c','-o',d/'mxp.o')
    invoke(mcc,'--link',d/'mxp.o',crt,lib,*libs,'-o',d/'mxp')
    return {'httpsget':d/'httpsget','mxp':d/'mxp'}

def publish(out,dest,replace=False,strip_prefix=False,backup=False):
    if dest.is_symlink() or any(p.is_symlink() for p in dest.parents if p!=ROOT):
        raise RuntimeError('symlink output path')
    dest.mkdir(parents=True,exist_ok=True)
    data={dest/(n.removeprefix('sbase-') if strip_prefix else n):p.read_bytes() for n,p in out.items()}
    saved={}
    for q,b in data.items():
        if dest==ROOT/'root/bin' and (ROOT/'build/bin'/q.name).exists():
            raise RuntimeError('duplicate /bin/'+q.name)
        if q.is_symlink() or (q.exists() and not q.is_file()):raise RuntimeError('unsafe '+str(q))
        saved[q]=(q.read_bytes(),q.stat().st_mode&0o777) if q.exists() else None
        if saved[q] is not None and saved[q][0]!=b and not replace:
            raise RuntimeError('refusing to overwrite '+str(q)+'; use --replace-staged for an existing port')
    changed=[q for q,b in data.items() if saved[q] is None or saved[q][0]!=b or saved[q][1]!=0o755]
    if backup and any(saved[q] is not None for q in changed):
        (ROOT/'local').mkdir(exist_ok=True)
        bdir=Path(tempfile.mkdtemp(prefix='ports-backup-',dir=ROOT/'local'))
        for q in changed:
            if saved[q] is not None:
                t=bdir/q.name;t.write_bytes(saved[q][0]);t.chmod(saved[q][1])
        print('Previous staged ports backed up:',bdir,flush=True)
    def put(q,b,mode):
        with tempfile.NamedTemporaryFile(dir=dest,delete=False) as f:
            t=Path(f.name);f.write(b)
        try:t.chmod(mode);os.replace(t,q)
        finally:t.unlink(missing_ok=True)
    written=[]
    try:
        for q in changed:put(q,data[q],0o755);written.append(q)
    except Exception:
        for q in reversed(written):
            old=saved[q]
            if old is None:q.unlink(missing_ok=True)
            else:put(q,*old)
        raise
    print('published:',', '.join(str(q.relative_to(ROOT)) for q in data),flush=True)


def main():
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--only',choices=['sbase','miniz','bearssl'],default='sbase');ap.add_argument('--miniz-source',type=Path);ap.add_argument('--bearssl-archive',type=Path);ap.add_argument('--stage',action='store_true');ap.add_argument('--replace-staged',action='store_true');ap.add_argument('--output-dir',type=Path);ap.add_argument('--all',action='store_true',help='build every non-network sbase command (isolated output only)');ap.add_argument('--sanitize',action='store_true');a=ap.parse_args()
    if a.all and a.only!='sbase':ap.error('--all is for sbase')
    if a.all and (a.stage or not a.output_dir):ap.error('--all requires --output-dir and cannot stage')
    if a.replace_staged and not a.stage:ap.error('--replace-staged requires --stage')
    if a.stage and a.output_dir:ap.error('choose one output mode')
    if a.output_dir and a.only!='sbase':ap.error('--output-dir is for sbase')
    if a.output_dir and not (ROOT/a.output_dir).resolve().is_relative_to(ROOT/'build'):ap.error('--output-dir must be within build/')
    if a.only=='bearssl' and not a.bearssl_archive:ap.error('--bearssl-archive is required')
    if a.only=='miniz' and a.miniz_source is None:ap.error('--miniz-source is required for miniz')
    # Keep build directories (including miniz's adapted source) for debugging.
    parent=ROOT/'build/ports';parent.mkdir(parents=True,exist_ok=True);d=Path(tempfile.mkdtemp(prefix=a.only+'-',dir=parent)).resolve();print('build directory:',d,flush=True)
    mcc,crt,lib=build(d,a.sanitize)
    if a.only=='sbase':out=sbase(mcc,crt,lib,d,SBASE_ALL if a.all else SBASE_DEFAULT);sbtest(out)
    elif a.only=='bearssl':out=bearssl(mcc,crt,lib,d,a.bearssl_archive)
    else:out=miniz(mcc,crt,lib,d,a.miniz_source.resolve())
    if a.stage:
        publish(out,ROOT/'root/bin',replace=a.replace_staged,backup=True)
        if a.only=='miniz':
            share=ROOT/'root/usr/share'
            provenance=json.loads((d/'miniz-src/source-sha256.json').read_text())
            provenance['binary_sha256']=hashlib.sha256(out['mz'].read_bytes()).hexdigest()
            for name,data in [('miniz-license',(d/'miniz-src/LICENSE').read_bytes()),
                              ('miniz-provenance.json',(json.dumps(provenance,indent=2)+'\n').encode())]:
                with tempfile.NamedTemporaryFile(dir=share,delete=False) as f:
                    temp=Path(f.name);f.write(data)
                try:temp.chmod(0o644);os.replace(temp,share/name)
                finally:temp.unlink(missing_ok=True)
    if a.output_dir:
        dest=(ROOT/a.output_dir).resolve()
        publish(out,dest,replace=True,strip_prefix=True)
        # Make grouped output targets must advance even when bytes are unchanged.
        for name in out:
            (dest/name.removeprefix("sbase-")).touch()
    print('QEMU execution not performed by this tool.',flush=True)
if __name__=='__main__':main()
