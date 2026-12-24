#!/usr/bin/env python3
"""Run pipelines, compiles and file copies at once on several processors."""
from guest import Guest

ISO = ("-cdrom", "dist/xii-amd64-dev.iso", "-boot", "d", "-monitor", "none", "-nic", "none")
PIPES = "i=0; while test $i -lt 400; do seq 50 | sort -r | grep -c 1 >>/tmp/p$n; i=$((i+1)); done"
FILES = "i=0; while test $i -lt 60; do cp /bin/sh /tmp/f$n; cmp /bin/sh /tmp/f$n && echo same >>/tmp/s$n; i=$((i+1)); done"


def main():
    for cpus in (1, 2, 4, 8):
        with Guest(*ISO, cpus=cpus) as g:
            assert f"online {cpus}\n" in g.cmd("cat /kern/cpu")
            g.cmd(f"for n in 1 2 3 4; do ({PIPES}) & ({FILES}) & done; wait", limit=120)
            out = g.cmd("cat /tmp/p? | sort | uniq -c; cat /tmp/s? | sort | uniq -c; rm /tmp/[pfs]?")
            assert out.split() == ["1600", "14", "240", "same", "#"], (cpus, out)
            out = g.cmd("ps")
            assert [line.split()[1] for line in out.split("\n")[1:-1]] == ["init", "/bin/sh", "ps"], out
    print("multiprocessor tests passed")


main()
