#!/usr/bin/env python3
"""Measure serial-shell boot and kernel memory counters without persistent disks."""
import argparse
import hashlib
import json
import os
import select
import shutil
import subprocess
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def probe(iso, ram, timeout):
    start = time.monotonic()
    p = subprocess.Popen(['qemu-system-i386', '-accel', 'tcg', '-cpu', 'pentium3',
                          '-m', f'{ram}M', '-cdrom', str(iso), '-boot', 'd',
                          '-display', 'none', '-monitor', 'none', '-serial', 'stdio',
                          '-no-reboot', '-nic', 'none'], stdin=subprocess.PIPE,
                         stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    record = {'ram_mib': ram, 'shell': False}
    def prompt():
        data = b''
        deadline = time.monotonic() + timeout
        while not data.endswith(b'# '):
            left = deadline - time.monotonic()
            if left <= 0 or not select.select([p.stdout], [], [], left)[0]:
                raise TimeoutError(repr(data[-512:]))
            part = os.read(p.stdout.fileno(), 8192)
            if not part:
                raise RuntimeError('guest stopped: ' + repr(data[-512:]))
            data += part
            if len(data) > 1024*1024:
                raise RuntimeError('excessive serial output')
        return data[:-2].replace(b'\r', b'').decode('ascii', 'replace')
    try:
        greeting = prompt()
        if 'Welcome to MINIXEL!' not in greeting:
            raise RuntimeError('unexpected prompt: '+repr(greeting))
        record['boot_seconds'] = round(time.monotonic()-start, 3)
        p.stdin.write(b'cat /kern/memory; echo $?\n');p.stdin.flush()
        result = prompt().splitlines()
        if not result or result[0] != 'cat /kern/memory; echo $?' or result[-1] != '0':
            raise RuntimeError('memory query failed: '+repr(result))
        fields = dict(line.split(maxsplit=1) for line in result[1:-1] if ' ' in line)
        record['memory_fields'] = fields
        p.stdin.write(b'mem\n');p.stdin.flush()
        mem = prompt().splitlines()
        if not mem or mem[0] != 'mem':
            raise RuntimeError('mem query failed: '+repr(mem))
        values = {k: int(v) for k,v in (line.split() for line in mem[1:])}
        if values['free']+values['allocated']!=values['usable'] or values['usable']+values['reserved']!=values['total']:
            raise RuntimeError('inconsistent frame accounting: '+repr(values))
        record['mem_counters'] = values
        record['shell'] = True
    except (RuntimeError, TimeoutError, OSError, ValueError, KeyError) as e:
        record['error'] = str(e)
    finally:
        p.terminate()
        try:p.wait(timeout=3)
        except subprocess.TimeoutExpired:p.kill();p.wait()
    return record


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--ram', nargs='+', type=int, default=[4,5,6,7,8,12,16,32,64])
    p.add_argument('--require', nargs='*', type=int, default=[8,16,32])
    p.add_argument('--timeout', type=float, default=30)
    p.add_argument('--report', type=Path, default=ROOT/'dist/ram-results.json')
    a = p.parse_args()
    if min(a.ram)<1 or a.timeout<=0 or not set(a.require)<=set(a.ram):
        p.error('invalid RAM list, timeout or required values')
    if not shutil.which('qemu-system-i386'):
        raise SystemExit('QEMU missing: RAM measurements NOT RUN')
    iso=ROOT/'dist/minixel.iso'
    if not iso.is_file():raise SystemExit('Build the normal ISO first')
    results=[]
    for ram in a.ram:
        r=probe(iso,ram,a.timeout);results.append(r);print(json.dumps(r),flush=True)
    a.report.parent.mkdir(parents=True,exist_ok=True)
    a.report.write_text(json.dumps({'iso_sha256':hashlib.sha256(iso.read_bytes()).hexdigest(),
                                   'scope':'serial shell and memory counters; not GUI or stress acceptance',
                                   'results':results},indent=2)+'\n')
    if any(not r['shell'] and r['ram_mib'] in a.require for r in results):
        raise SystemExit('Required RAM probe failed')
    print('Required RAM probes PASS; optional failures remain in report')

if __name__=='__main__':main()
