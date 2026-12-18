#!/usr/bin/env python3
"""Create a NEW MINIXEL snapshot disk, never overwrite an existing disk."""
from pathlib import Path
import argparse,struct
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('image',type=Path)
p.add_argument('--bank-mib',type=int,choices=range(1,33),default=1,metavar='1..32')
a=p.parse_args();bank=a.bank_mib*2048+1;sectors=1+2*bank
with a.image.open('xb') as f:
    f.write(b'MINIXEL HOME SNAPSHOT 1\0'.ljust(32,b'\0')+struct.pack('<II',sectors,bank))
    f.truncate(sectors*512)
print(f'{a.image}: {a.bank_mib} MiB per snapshot bank')
