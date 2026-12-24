import gzip,io,os,tarfile
from pathlib import Path
files=[Path(name) for name in ('Makefile','.gitignore','LICENSE','README.md','ROADMAP.md','KERNEL-CAPACITY','abi.h','netabi.h')]
for directory,patterns in {'kernel/amd64':['*.S','*.c','*.h','*.ld','*.cfg'],'kernel':['*.S','*.c','*.h','*.ld'],'user/amd64':['*.S','*.c','*.ld'],'user/amd64/man':['*'],'user':['*.S','*.c','*.h','*.ld'],'font':['NOTICE','sony-fixed.hex','sony-fixed-bold-16.bdf','sony-fixed-unicode.txt','BUNIX-NOTICE','bunix.hex','unicode.hex','unicode.h','vt.h','gallant-12x22.hex','gallant.hex'],'tools':['*.py','*.sh'],'tests':['*.py','README.md']}.items():
    for pattern in patterns:files.extend(Path(directory).glob(pattern))
files.extend(p for p in Path('root').rglob('*') if p.is_file() and p.as_posix() not in ('root/usr/share/fonts/terminal.mxf','root/usr/share/fonts/fixedsys.mxf','root/usr/share/custom-wallpaper.ppm','root/usr/share/rice-wallpaper.ppm','root/usr/share/misc/mascot'))
files.extend(p for p in Path('libc').rglob('*') if p.is_file())

files.extend(p for tree in ('libc','ports','vendor','port','user/amd64/include') for p in Path(tree).rglob('*') if p.is_file() and not p.is_symlink())
files.extend(Path(p) for p in ('root/usr/share/picolibc-license','root/usr/share/sbase-license'))
files.extend(p for p in Path('screenshots').glob('*.png') if p.is_file())
files = sorted(set(files))
dest=Path('dist/xii-source.tar.gz')
with dest.with_suffix('.tmp').open('wb') as raw,gzip.GzipFile(fileobj=raw,mode='wb',filename='',mtime=0) as gz,tarfile.open(fileobj=gz,mode='w|') as tar:
    for p in sorted(files):
        data=p.read_bytes()
        info=tarfile.TarInfo('xii/'+p.as_posix())
        info.size=len(data);info.mode=0o755 if p.stat().st_mode & 0o111 else 0o644
        tar.addfile(info,io.BytesIO(data))
os.replace(dest.with_suffix('.tmp'),dest)
