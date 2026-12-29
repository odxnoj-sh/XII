#!/usr/bin/env python3
"""Type letters outside ASCII, hold Super and tap Enter and Q quickly, start programs with Super+D and Super+B, fill the screen with Super+F."""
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


def third(keys, names):
    for name in names:
        keys.key("alt_r", True)
        keys.tap(name)
        keys.key("alt_r", False)


def letters(g, keys):
    keys.type("cat >/tmp/a\n")
    third(keys, "ewou")
    keys.tap("backspace")
    keys.tap("backspace")
    third(keys, "sig")
    keys.type("\n")
    keys.key("ctrl", True)
    keys.tap("d")
    keys.key("ctrl", False)
    g.wait("cat /tmp/a", "əwşığ\n", 5)
    print("AltGr letters and erasing them on the console: PASS")


def layout(g, keys):
    time.sleep(1)
    keys.type("cat /usr/share/keys/az >/dev/kbd; head -n 1 >/dev/cons; cat /usr/share/keys/us >/dev/kbd\n")
    time.sleep(1)
    keys.type("bakI;Iw")
    keys.tap("backspace")
    keys.type("w'[],./\n")
    g.until("bakİıİüəöğçş.\n".encode(), 5)
    print("an Azerbaijani keyboard in wm: PASS")


def corner(keys, path):
    time.sleep(0.5)
    (w, h), data = keys.screen(path)
    return data[(h - 10) * w * 3 - 30]


def main():
    with tempfile.TemporaryDirectory() as tmp, Guest(
            "-cdrom", "dist/xii-amd64-dev.iso", "-boot", "d", "-monitor", "none", "-nic", "none", "-vga", "std",
            "-qmp", f"unix:{tmp}/qmp,server=on,wait=off", ) as g:
        keys = Keys(f"{tmp}/qmp")
        letters(g, keys)
        g.proc.stdin.write(b"wm --defaults\n")
        g.proc.stdin.flush()
        layout(g, keys)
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
        shades = [corner(keys, f"{tmp}/s.ppm")]
        for _ in range(3):
            combo(keys, "f")
            shades.append(corner(keys, f"{tmp}/s.ppm"))
        assert shades == [196, 255, 196, 255], shades
        combo(keys, "ret")
        combo(keys, "f")
        combo(keys, "f")
        combo(keys, "q")
        assert corner(keys, f"{tmp}/s.ppm") == 255
        combo(keys, "f")
        assert corner(keys, f"{tmp}/s.ppm") == 196
        print("Super+F fills the screen and puts the window back: PASS")


main()
