#!/usr/bin/env python3
"""Press keys and move the mouse while both systems boot and require both to work afterwards."""
from pathlib import Path
import tempfile
import threading
import time

from guest import Guest, Keys

ROOT = Path(__file__).resolve().parent.parent


def check(image, name, held):
    with tempfile.TemporaryDirectory() as tmp:
        stop = threading.Event()

        def press():
            while not Path(f"{tmp}/qmp").exists():
                time.sleep(0.01)
            keys = Keys(f"{tmp}/qmp")
            down = False
            while not stop.is_set():
                down = not down
                keys.key(held, down)
                keys.move(1 if down else -1, 0)
            keys.key(held, False)
            keys.sock.close()

        presser = threading.Thread(target=press)
        presser.start()
        try:
            guest = Guest("-cdrom", str(ROOT / image), "-boot", "d", "-monitor", "none", "-nic", "none", "-vga", "std",
                          "-qmp", f"unix:{tmp}/qmp,server=on,wait=off", cpus=1)
        finally:
            stop.set()
            presser.join()
        with guest as g:
            keys = Keys(f"{tmp}/qmp")
            devices = g.cmd("cat /kern/devices; echo done", b"done\n# ")
            assert "kbd i8042\n" in devices and "mouse i8042\n" in devices, devices
            keys.type("echo pressed\n")
            g.until(b"\npressed\n# ", 10)
    print(f"{name}: keyboard and mouse after {held} during boot PASS")


if __name__ == "__main__":
    for image, name in (("dist/xii-amd64-dev.iso", "x86_64"), ("dist/xii.iso", "i686")):
        for held in ("ret", "shift"):
            check(image, name, held)
