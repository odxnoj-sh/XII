#!/usr/bin/env python3
"""Boot interrupted-unlink MINIX roots and verify recovery on AHCI and NVMe."""
from pathlib import Path
import os
import shutil
import tempfile
from amd64boot import boot

ROOT=Path(__file__).resolve().parent.parent
TYPE=bytes.fromhex('af3dc60f838472478e793d69d8477de4')
def make_dirty(source,orphan,disk):
    shutil.copyfile(source,disk);b=bytearray(disk.read_bytes());hdr=b[512:1024]
    if hdr[:8]!=b'EFI PART':raise AssertionError('missing GPT')
    table=int.from_bytes(hdr[72:80],'little');count=int.from_bytes(hdr[80:84],'little');size=int.from_bytes(hdr[84:88],'little')
    part=None
    for i in range(count):
        e=b[table*512+i*size:table*512+(i+1)*size]
        if e[:16]==TYPE:part=(int.from_bytes(e[32:40],'little'),int.from_bytes(e[40:48],'little'));break
    if part is None:raise AssertionError('MINIX GPT partition missing')
    start,end=part;root=orphan.read_bytes();capacity=(end-start+1)*512
    if len(root)>capacity:raise AssertionError('orphan fixture exceeds MINIX partition')
    at=start*512;b[at:at+len(root)]=root;disk.write_bytes(b)
    return at

def main():
    source=ROOT/'dist/minixel-amd64-dev.img';orphan=ROOT/'build/amd64/orphan-recovery.minix'
    if not orphan.is_file():raise SystemExit('run amd64recoverytest.py first')
    fw=os.environ.get('OVMF_CODE','/usr/share/OVMF/OVMF_CODE_4M.fd')
    cases=[('ahci',None)]
    if Path(fw).is_file():cases.append(('nvme',fw))
    with tempfile.TemporaryDirectory() as td:
        for controller,firmware in cases:
            disk=Path(td)/(controller+'.img');at=make_dirty(source,orphan,disk)
            boot(256,'max',firmware,installed=controller,disk_image=disk)
            state=disk.read_bytes()[at+16]
            assert state==0,f'{controller} volume remained dirty/read-only after recovery: marker={state}'
    print('AMD64 dirty orphan recovery + writable persistence: '+', '.join(c for c,_ in cases)+' PASS')
if __name__=='__main__':main()
