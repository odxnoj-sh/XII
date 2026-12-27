#!/usr/bin/env python3
"""Hold Super and tap Enter and Q quickly, then start programs with Super+D and Super+B."""
import tempfile
import time

from guest import Guest, Keys


def shells(g, keys):
    time.sleep(1)
    keys.type("ps >/dev/cons\n")
    time.sleep(1)
    keys.type("echo end >/dev/cons\n")
    return g.until(b"end\n", 5).count("sh -i\n")


def combo(keys, key):
    keys.key("meta_l", True)
    keys.tap(key)
    keys.key("meta_l", False)
    time.sleep(0.5)


def main():
    with tempfile.TemporaryDirectory() as tmp, Guest(
            "-cdrom", "dist/xii-amd64-dev.iso", "-boot", "d", "-monitor", "none", "-nic", "none", "-vga", "std",
            "-qmp", f"unix:{tmp}/qmp,server=on,wait=off", ) as g:
        keys = Keys(f"{tmp}/qmp")
        g.proc.stdin.write(b"wm --defaults\n")
        g.proc.stdin.flush()
        time.sleep(2)
        counts = [shells(g, keys)]
        for key, presses in ("ret", 5), ("q", 4):
            keys.key("meta_l", True)
            for _ in range(presses):
                keys.tap(key)
            keys.key("meta_l", False)
            counts.append(shells(g, keys))
        assert counts == [1, 6, 2], counts
        print("five terminals opened and four closed while Super was held: PASS")
        combo(keys, "d")
        keys.type("cp /etc/hostname /dev/cons\n")
        g.until(b"xii\n", 5)
        time.sleep(1)
        keys.type("echo shell >/dev/cons\n")
        g.until(b"shell\n", 5)
        combo(keys, "b")
        time.sleep(1)
        combo(keys, "ret")
        keys.type("ps >/dev/cons; echo end >/dev/cons\n")
        assert "stray\n" in g.until(b"end\n", 5)
        print("Super+D runs a program and keeps its window, Super+B opens stray: PASS")


main()
