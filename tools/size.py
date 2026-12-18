import json,pathlib,subprocess
from pathlib import Path
def measure():
    elf=Path('dist/kernel.elf')
    load=[line.split() for line in subprocess.check_output(['readelf','-lW',elf],text=True).splitlines() if line.strip().startswith('LOAD ')]
    symbols={v[3]:int(v[1],16) for line in subprocess.check_output(['nm','-S','dist/kernel.debug.elf'],text=True).splitlines() if len(v:=line.split())==4}
    return dict(kernel_elf=elf.stat().st_size,debug_elf=Path('dist/kernel.debug.elf').stat().st_size,
                kernel_loadable_bytes=sum(int(v[4],16) for v in load),kernel_static_memory=sum(int(v[5],16) for v in load),
                allocator_bitmaps=symbols['avail']+symbols['busy'],trace_ring=symbols['ring'],
                userspace=sum(p.stat().st_size for p in Path('build/bin').iterdir()),root_archive=Path('build/root').stat().st_size,
                iso=Path('dist/minixel.iso').stat().st_size,virtual_disk=Path('dist/minixel.img').stat().st_size)
if __name__=='__main__': print(json.dumps(measure(),indent=2))
