#!/usr/bin/env python3
"""Create a new BIOS-bootable MINIXEL image; never write a physical device."""
import argparse
import os
from pathlib import Path
import struct
import time
import tempfile

ROOT = Path(__file__).resolve().parent.parent
BS = 1024


def bitmap(bits, used):
    data = bytearray((bits + 8191) // 8192 * BS)
    for i in used:
        data[i // 8] |= 1 << (i % 8)
    for i in range(bits, len(data) * 8):
        data[i // 8] |= 1 << (i % 8)
    return data


def format_minix(f, start, blocks, packed=None):
    # Build a genuine MINIX V3 root from the same manifest as the Live ISO.
    # All on-disk objects are constructed before the image is published.
    entries = {'/': (0o40755, b'')}
    for name in ('bin', 'etc', 'home', 'usr', 'var', 'tmp', 'minixel',
                 'dev', 'kern', 'proc', 'var/log', 'var/run', 'etc/mxp', 'etc/mxp/keys', 'var/db', 'var/db/mxp', 'var/cache', 'var/cache/mxp', 'usr/share', 'usr/share/misc', 'usr/share/man', 'usr/local', 'usr/local/bin', 'usr/local/lib', 'usr/local/share'):
        entries['/' + name] = (0o41777 if name == 'tmp' else 0o40755, b'')
    entries['/.minixel-root'] = (0o100444, b'MINIXEL root v1\n')
    if packed is None:
        packed = (ROOT / 'build/root').read_bytes()
    pos = 0
    while pos < len(packed):
        if len(packed) - pos < 68:
            raise ValueError('truncated root manifest')
        size, raw = struct.unpack_from('<I64s', packed, pos)
        name = raw.split(b'\0', 1)[0].decode('ascii')
        pos += 68
        if (not name.startswith('/') or size > len(packed) - pos or
                name in entries or any(not x or x in ('.', '..') or len(x) > 60
                                       for x in name[1:].split('/'))):
            raise ValueError('invalid root manifest entry: ' + name)
        entries[name] = (0o100555 if name.startswith('/bin/') else 0o100644,
                         packed[pos:pos+size])
        pos += size
        parent = name.rsplit('/', 1)[0] or '/'
        while parent not in entries:
            entries[parent] = (0o40755, b'')
            parent = parent.rsplit('/', 1)[0] or '/'
        if entries[parent][0] & 0o170000 != 0o40000:
            raise ValueError('non-directory parent')
    inodes = 768
    if len(entries) > inodes:
        raise ValueError('root exceeds inode capacity')
    ids = {name: i for i, name in enumerate(sorted(entries), 1)}
    children = {name: [] for name in entries if entries[name][0] & 0o170000 == 0o40000}
    for name in entries:
        if name != '/':
            parent, leaf = name.rsplit('/', 1)
            children[parent or '/'].append((ids[name], leaf.encode(), name))
    imap = (inodes + 1 + 8191) // 8192
    zmap = (blocks + 8191) // 8192
    first = 2 + imap + zmap + (inodes * 64 + BS - 1) // BS
    if first >= blocks or first > 65535:
        raise ValueError('invalid MINIX geometry')
    def put(block, data):
        f.seek(start + block * BS)
        f.write(data)
    nextzone = first
    def alloc(data):
        nonlocal nextzone
        if nextzone >= blocks:
            raise ValueError('partition too small for base system')
        z = nextzone
        nextzone += 1
        put(z, data.ljust(BS, b'\0'))
        return z
    def indirect(zones, depth):
        if not zones:
            return 0
        if depth == 1:
            return alloc(struct.pack('<%dI' % len(zones), *zones))
        span = 256 ** (depth - 1)
        ptrs = [indirect(zones[i:i+span], depth-1) for i in range(0, len(zones), span)]
        return alloc(struct.pack('<%dI' % len(ptrs), *ptrs))
    now = min(int(time.time()), 0x7fffffff)
    for name, i in ids.items():
        mode, data = entries[name]
        links = 1
        if name in children:
            parent = name.rsplit('/', 1)[0] or '/'
            listing = [(i, b'.'), (ids[parent], b'..')]
            listing += [(n, leaf) for n, leaf, _ in sorted(children[name])]
            data = b''.join(struct.pack('<I60s', n, leaf) for n, leaf in listing)
            links = 2 + sum(child in children for _, _, child in children[name])
        zs = [alloc(data[j:j+BS]) for j in range(0, len(data), BS)]
        pointers = zs[:7] + [0] * max(0, 7-len(zs))
        offset = 7
        for depth in (1, 2, 3):
            end = offset + 256 ** depth
            pointers.append(indirect(zs[offset:end], depth))
            offset = end
        f.seek(start + (2 + imap + zmap)*BS + (i-1)*64)
        f.write(struct.pack('<4H14I', mode, links, 0, 0, len(data), now, now, now, *pointers))
    put(1, struct.pack('<I6H2I3HB', inodes, 0, imap, zmap, first, 0, 0,
                       0x7fffffff, blocks, 0x4d5a, 0, BS, 0))
    put(2, bitmap(inodes + 1, range(len(ids)+1)))
    zones = bitmap(blocks-first+1, range(nextzone-first+1))
    put(2+imap, zones.ljust(zmap*BS, b'\xff'))


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('image', type=Path)
    p.add_argument('--fs-mib', type=int, default=32, help='MINIX root partition size, 4..128 MiB')
    args = p.parse_args()
    if not 4 <= args.fs_mib <= 128:
        p.error('--fs-mib must be 4..128')
    mbr = bytearray((ROOT / 'build/mbr.bin').read_bytes())
    boot = (ROOT / 'build/diskboot.bin').read_bytes()
    kernel = (ROOT / 'build/kernel.bin').read_bytes()
    if len(mbr) != 512 or mbr[432:440] != b'MXDISK1\0' or mbr[510:] != b'\x55\xaa':
        p.error('invalid MBR')
    if not 0 < len(boot) <= 2048 or not 0 < len(kernel) <= 16 * 1024 * 1024:
        p.error('invalid bootloader or kernel size')
    payload = kernel.ljust((len(kernel) + 2047) // 2048 * 2048, b'\0')
    start = (5 + len(payload) // 512 + 2047) // 2048 * 2048
    blocks = args.fs_mib * 1024
    sectors = blocks * 2
    # First partition: MINIX type 0x81, LBA addressing. CHS fields saturated.
    struct.pack_into('<B3sB3sII', mbr, 446, 0x80, b'\xfe\xff\xff',
                     0x81, b'\xfe\xff\xff', start, sectors)
    # Build in the same directory and publish with an exclusive hardlink.
    # A failed format cannot leave a partially installed destination.
    if args.image.exists() or args.image.is_symlink():
        raise FileExistsError(args.image)
    with tempfile.NamedTemporaryFile(dir=args.image.parent, prefix='.minixel-', delete=True) as f:
        f.truncate((start + sectors) * 512)
        f.write(mbr)
        f.write(boot.ljust(2048, b'\0'))
        f.write(payload)
        format_minix(f, start * 512, blocks)
        f.flush()
        os.fsync(f.fileno())
        os.link(f.name, args.image)
    print(f'{args.image}: BIOS boot, MINIX V3 partition at LBA {start}, {args.fs_mib} MiB')


if __name__ == '__main__':
    main()
