#!/usr/bin/env python3
"""Download through each wired driver, then move between three cards as their cables come and go."""
import os
from pathlib import Path
import socket
import tempfile

from guest import Guest, cksum, serve

ISO = ("-cdrom", "dist/xii-amd64-dev.iso", "-boot", "d")


def card(model, net):
    return "-netdev", f"user,id=n{net},net=10.0.{net}.0/24", "-device", f"{model},netdev=n{net},id=c{net}"


def main():
    with tempfile.TemporaryDirectory() as tmp:
        (Path(tmp) / "blob").write_bytes(os.urandom(1 << 20) * 16)
        port, want = serve(tmp), cksum(f"{tmp}/blob") + "# "
        for model, driver in (("e1000", "em"), ("e1000e", "em"), ("rtl8139", "re")):
            with Guest(*ISO, "-monitor", "none", *card(model, 2)) as g:
                g.wait("cat /net/ether0/status", "lease bound")
                got = g.cmd(f"httpget http://10.0.2.2:{port}/blob | cksum")
                assert got == want, (model, got, want)
                out = g.cmd("cat /net/ether0/stats")
                assert f"driver {driver}\n" in out and "rx_dropped 0\n" in out, out
        with Guest(*ISO, "-monitor", f"unix:{tmp}/monitor,server=on,wait=off",
                   *card("e1000e", 2), *card("rtl8139", 3), *card("e1000", 4)) as g:
            monitor = socket.socket(socket.AF_UNIX)
            monitor.connect(f"{tmp}/monitor")
            for change, net in (("", 2), ("set_link c2 off", 3), ("set_link c3 off", 4), ("set_link c2 on", 2)):
                monitor.sendall(change.encode() + b"\n")
                g.wait("dhclient; cat /net/ip", f"10.0.{net}.15")
                got = g.cmd(f"httpget http://10.0.{net}.2:{port}/blob | cksum")
                assert got == want, (change, got, want)
    print("wired network tests passed")


main()
