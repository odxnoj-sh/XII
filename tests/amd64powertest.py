#!/usr/bin/env python3
"""Cut the power while four processes write, then check that files are whole and nothing older than a second is gone."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import random
import re
import select
import tempfile
import time

from guest import Guest

CUTS = 6
DEVICES = {"ide": ("ide-hd,drive=d",), "ahci": ("ahci,id=s", "ide-hd,drive=d,bus=s.0"), "nvme": ("nvme,serial=xii,drive=d",)}
WORK = """while :; do seq $n $((n+300)) >/home/w/t$w; mv /home/w/t$w /home/w/f$w.$n; echo $w.$n.; test $n -gt 20 && rm -f /home/w/f$w.$((n-20)); n=$((n+1)); done"""


def latest(g, kind):
    found = {}
    for writer, n in re.findall(r"f(\d)\.(\d+)\n", g.cmd("mkdir -p /home/w; ls /home/w")):
        found.setdefault(int(writer), []).append(int(n))
    for writer, numbers in found.items():
        for n in sorted(numbers)[-3:]:
            name = f"/home/w/f{writer}.{n}"
            out = g.cmd(f"head -n 1 {name}; tail -n 1 {name}; wc -l <{name}")
            assert out.split() == [str(n), str(n + 300), "301", "#"], (kind, name, out)
    return {writer: max(numbers) for writer, numbers in found.items()}


def check(kind, tmp):
    rng = random.Random(kind)
    disk = Path(tmp) / f"{kind}.img"
    with disk.open("wb") as f:
        f.truncate(256 << 20)
    args = ["-monitor", "none", "-nic", "none", "-drive", f"file={disk},format=raw,if=none,id=d"]
    for device in DEVICES[kind]:
        args += ["-device", device]
    with Guest(*args, "-cdrom", "dist/xii-amd64-dev.iso", "-boot", "d", cpus=4) as g:
        assert "installed" in g.cmd("setup-xii --hostname power")
    written, total = {}, 0
    for _ in range(CUTS + 1):
        with Guest(*args, cpus=4) as g:
            have = latest(g, kind)
            for writer, n in written.items():
                assert have.get(writer, 0) >= n, (kind, writer, n, have)
            assert "read-only" not in g.boot, g.boot
            jobs = " ".join(f"(w={w}; n={have.get(w, 0) + 1}; {WORK}) &" for w in range(1, 5))
            g.proc.stdin.write(f"{jobs} wait\n".encode())
            g.proc.stdin.flush()
            log, end = [], time.monotonic() + rng.uniform(1.5, 4)
            while time.monotonic() < end:
                if select.select([g.proc.stdout], [], [], 0.05)[0]:
                    log.append((time.monotonic(), os.read(g.proc.stdout.fileno(), 65536)))
            stop = time.monotonic()
        text = b"".join(data for at, data in log if at < stop - 1).decode()
        written = {}
        for writer, n in re.findall(r"\b([1-4])\.(\d+)\.", text):
            written[int(writer)] = int(n)
        total += sum(written.values())
    return kind, total


def main():
    with tempfile.TemporaryDirectory() as tmp, ThreadPoolExecutor() as pool:
        for job in [pool.submit(check, kind, tmp) for kind in DEVICES]:
            kind, total = job.result()
            assert total, kind
            print(f"{kind}: {CUTS} power cuts on four processors, no file lost or torn: PASS")


main()
