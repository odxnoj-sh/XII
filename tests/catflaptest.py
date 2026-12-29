#!/usr/bin/env python3
"""Move running programs between two guests with catflap, and make it fail in every way that must leave the original alive."""
import re
import socket
import time

from guest import Guest


def pair():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        port = s.getsockname()[1]
    guests = []
    for n, side in ((1, "listen"), (2, "connect")):
        guests.append(Guest("-cdrom", "dist/xii-amd64-dev.iso", "-boot", "d", "-monitor", "none", "-netdev",
                            f"socket,id=n,{side}=127.0.0.1:{port}", "-device", f"e1000,netdev=n,mac=52:54:00:12:00:0{n}"))
    for n, g in enumerate(guests, 1):
        g.cmd(f"ifconfig ether0 10.0.0.{n} 255.255.255.0; cd /tmp")
    guests[0].wait("ping -c 1 10.0.0.2; echo rc $?", "rc 0")
    return guests


def flap(g):
    g.proc.stdin.write(b"catflap\n")
    g.proc.stdin.flush()
    return re.search(r"10\.0\.0\.\d ((?:[a-z2-7]{5}-?){4})\n", g.until(b"\n") + g.until(b"\n"))[1]


def press(g, key):
    g.proc.stdin.write(key)
    g.proc.stdin.flush()
    g.until(b"# ")


def alive(g, pid):
    return "alive" in g.cmd(f"kill -0 {pid} && echo alive")


def last(g):
    return int(g.cmd("tail -n 1 /tmp/work/count").split()[0])


def main():
    a, b = pair()
    with a, b:
        starts = [int(g.cmd("echo $$").split()[0]) for g in (a, b)]
        assert min(starts) >= 1000 and starts[0] != starts[1], starts
        key = flap(b)
        a.cmd("mkdir work; sh -c 'n=0; while sleep 0.1; do n=$((n+1)); echo $n; done >work/count' & sleep 1")
        pid = int(a.cmd("echo $!").split()[0])
        assert f" /tmp/work/count" in a.cmd(f"cat /proc/{pid}/fd")
        assert "Permission denied" in a.cmd(f"echo aaaaa-aaaaa-aaaaa-aaaaa | catflap {pid} 10.0.0.2")
        assert "Permission denied" in b.until(b"\n") and alive(a, pid)
        assert "No such file" in a.cmd("ls /home/.catflap"), "a key that did not fit was kept"
        out = a.cmd(f"echo {key} | catflap {pid} 10.0.0.2; echo rc $?")
        assert "rc 0" in out, out
        assert "-rw-------" in a.cmd("ls -l /home/.catflap") and not alive(a, pid)
        there = last(a)
        time.sleep(1)
        assert last(a) == there, "the original went on"
        press(b, b"\x1a")
        assert "Stopped" in b.cmd("jobs -l")
        b.cmd("bg; sleep 1")
        here = last(b)
        want = "".join(f"{n}\n" for n in range(1, here + 1))
        assert here > there and b.cmd(f"head -n {here} work/count") == want + "# "
        assert ".catflap." not in b.cmd("ls -a /home")

        a.cmd("echo $(cat /home/.catflap) >k; mkdir other; echo mine >other/file")
        b.cmd("mkdir other; echo yours >other/file")
        flap(b)
        a.cmd("tail -f other/file >/dev/null & sleep 0.5")
        pid = int(a.cmd("echo $!").split()[0])
        out = a.cmd(f"catflap {pid} 10.0.0.2; echo rc $?")
        assert "/tmp/other/file: File exists" in out and "rc 1" in out, out
        b.until(b"File exists\n")
        assert "blocked" in a.cmd(f"cat /proc/{pid}/status") or "sleeping" in a.cmd(f"cat /proc/{pid}/status")
        press(b, b"\x03")
        assert "yours" in b.cmd("cat other/file")
        assert "refused" in a.cmd(f"catflap {pid} 10.0.0.2") and alive(a, pid)

        a.cmd("rm -r other; cp /home/.catflap /tmp/k")
        b.cmd("rm -r other")
        flap(b)
        a.cmd("sh -c 'x=$(head -c 40000000 /dev/zero | tr \"\\\\0\" x); sleep 1000; echo ${#x}' & sleep 4")
        big = int(a.cmd("echo $!").split()[0])
        a.proc.stdin.write(f"catflap {big} 10.0.0.2; echo rc $?\n".encode())
        a.proc.stdin.flush()
        time.sleep(0.7)
        press(b, b"\x03")
        out = a.until(b"# ")
        assert "rc 1\n" in out and "10.0.0.2: " in out and "may be awake" not in out and alive(a, big), out
        assert ".catflap." not in b.cmd("ls -a /home")

        assert "rc 0" in a.cmd(f"copycat {big} twin; echo rc $?")
        flap(b)
        began = time.monotonic()
        assert "rc 0" in a.cmd(f"catflap {big} 10.0.0.2; echo rc $?")
        took = time.monotonic() - began
        press(b, b"\x1a")
        out = b.cmd("jobs -l; for p in $(jobs -p); do cat /proc/$p/status; done")
        size = max(map(int, re.findall(r"mapped_bytes (\d+)", out)))
        assert size > 40000000, out

        a.cmd("./twin & sleep 2")
        twin = int(a.cmd("echo $!").split()[0])
        flap(b)
        out = a.cmd(f"catflap {twin} 10.0.0.2; echo rc $?")
        assert "busy" in out and "rc 1" in out and alive(a, twin), out
        assert "busy" in b.until(b"\n")
    print(f"catflap moves programs with their files, keeps the original on every failure; {size >> 20} MiB in {took:.1f} s: PASS")


main()
