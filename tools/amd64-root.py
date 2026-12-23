"""Create the development root using the existing MINIX V3 installer format."""
from pathlib import Path
import os
import struct
import sys
from install import format_minix

dest, program, *apps = map(Path, sys.argv[1:])
payload = program.read_bytes()
files = {'/bin/check64': payload,
         '/usr/share/misc/mascot-default': Path('root/usr/share/misc/mascot-default').read_bytes(), '/etc/version': b'XII 0.1 x86_64\n',
         '/etc/wm.conf': Path('root/etc/wm.conf').read_bytes(),
         '/usr/share/gallant-license': Path('root/usr/share/gallant-license').read_bytes()}
for app in apps:
    name = 'init' if app.stem=='supervisor' else app.stem
    files['/bin/'+name] = app.read_bytes()
    manual=Path('root/usr/share/man') / name
    if manual.is_file(): files['/usr/share/man/'+name]=manual.read_bytes()
base=Path('build/amd64')
for path in (base/'sysroot/include').rglob('*.h'):
    files['/usr/include/'+str(path.relative_to(base/'sysroot/include'))]=path.read_bytes()
for path in (base/'kcc-source/include').glob('*.h'):
    files['/usr/lib/kcc/include/'+path.name]=path.read_bytes()
for name in ('crt0.o','libc.a','libgcc.a'):
    files['/usr/lib/'+name]=(base/'sdk'/name).read_bytes()
files['/usr/share/kcc/COPYING']=Path('ports/tinycc/COPYING').read_bytes()
for name in ("poll.h","termios.h"):
    files["/usr/include/"+name]=(Path("libc/include") / name).read_bytes()
packed = b''.join(struct.pack('<I64s',len(data),name.encode())+data for name,data in files.items())
temp = dest.with_suffix('.new')
with temp.open('w+b') as out:
    out.truncate(16*1024*1024)
    format_minix(out,0,16384,packed)
    out.seek(0)
    out.write(b"XII-AMD64FS1\0\0\0\0"+bytes(1))
os.replace(temp,dest)
