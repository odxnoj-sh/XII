#!/usr/bin/env python3
"""Verify the local pinned upstream inventory, not remote authenticity."""
import hashlib
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def verify(path, info):
    data = path.read_bytes()
    assert hashlib.sha256(data).hexdigest() == info['sha256'], path
    if 'git_blob' in info:
        blob = f'blob {len(data)}\0'.encode() + data
        assert hashlib.sha1(blob).hexdigest() == info['git_blob'], path


def main():
    sb = ROOT / 'ports/sbase'
    s = json.loads((sb / 'UPSTREAM.json').read_text())
    for name, info in s['files'].items():
        verify(sb / name, info)
    for name, info in s['minixel_additions'].items():
        verify(sb / name, info)
    assert set(s['minixel_additions']) == {'MINIXEL.md'} | {
        p.relative_to(sb).as_posix() for p in (sb / 'glue').glob('*.c')}
    pc = ROOT / 'ports/picolibc'
    p = json.loads((pc / 'UPSTREAM.json').read_text())
    for name, info in p['files'].items():
        verify(pc / 'upstream' / name, info)
    for name, sources in p['adapted_into'].items():
        assert (ROOT / name).is_file(), name
        assert set(sources) <= p['files'].keys(), sources
    assert (sb / 'LICENSE').read_bytes() == (ROOT / 'root/usr/share/sbase-license').read_bytes()
    # The guest carries the smaller applicable notice, not the entire upstream
    # distribution's copyright inventory. Check both independently.
    verify(pc / 'COPYING.picolibc', {'sha256': p['license_sha256']})
    verify(ROOT / 'root/usr/share/picolibc-license', {'sha256': p['binary_notice_sha256']})
    print(f'Pinned local provenance PASS: {len(s["files"])} sbase files, '
          f'{len(s["minixel_additions"])} glue/docs, {len(p["files"])} Picolibc files and licenses')


if __name__ == '__main__':
    main()
