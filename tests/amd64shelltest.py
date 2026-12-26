#!/usr/bin/env python3
"""Interrupt, stop, resume and edit commands in the shell on the serial console."""
import time

from guest import Guest

ISO = ("-cdrom", "dist/xii-amd64-dev.iso", "-boot", "d", "-monitor", "none", "-nic", "none")


def main():
    with Guest(*ISO) as g:
        def key(data, end=b"# "):
            g.proc.stdin.write(data)
            g.proc.stdin.flush()
            return g.until(end, 5)

        def start(line):
            g.proc.stdin.write(line + b"\n")
            g.proc.stdin.flush()
            time.sleep(0.8)

        for job in (b"sleep 30", b"cat", b"sleep 30 | cat", b"while :; do :; done"):
            start(job)
            assert "^C\n# " in key(b"\x03"), job
            assert g.cmd("echo $?") == "130\n# ", job
        start(b"sleep 30")
        assert "Stopped" in key(b"\x1a")
        assert "Stopped" in g.cmd("jobs")
        assert "Terminated" in g.cmd("bg; kill %1; wait; jobs")
        for line in (b"echo ab\x1b[DX\n", b"\x1b[A\n"):
            key(line, b"\naXb\n# ")
        for _ in range(10):
            assert g.cmd("sh -c 'sleep 9 & kill $!; wait $!; echo $?' 2>/dev/null") == "143\n# "
        g.cmd("printf '#!/bin/sed s/a/b/\\nbanana\\n' > /tmp/s; chmod 755 /tmp/s")
        assert "bbnana\n" in g.cmd("env /tmp/s")
        assert "rows" in g.cmd("stty") and "-echo" in g.cmd("stty -echo; stty; stty sane")
        for stamp in ("-d 2026-12-24T15:04:05", "-t 202612241504.05", "-t 2612241504.05", "-T 1798124645"):
            assert "mtime 1798124645\n" in g.cmd(f"touch {stamp} /tmp/f; stat /tmp/f"), stamp
    print("shell tests passed")


main()
