#!/usr/bin/env python3
"""Colours, the cursor question, pictures and key releases of the terminal in wm."""
import collections
import tempfile
import time

from guest import Guest, Keys

ISO = "dist/xii-amd64-dev.iso"


def main():
    with tempfile.TemporaryDirectory() as tmp, Guest(
            "-cdrom", ISO, "-boot", "d", "-monitor", "none", "-nic", "none", "-vga", "std",
            "-qmp", f"unix:{tmp}/qmp,server=on,wait=off") as g:
        keys = Keys(f"{tmp}/qmp")

        def run(script, wait=1.0):
            keys.type(f"sh /tmp/{script}\n")
            time.sleep(wait)
            (width, height), pixels = keys.screen(f"{tmp}/screen")
            assert len(pixels) == width * height * 3
            return {color: n / (width * height) for color, n in
                    collections.Counter(pixels[i:i + 3] for i in range(0, len(pixels), 3)).items()}

        for name, text in {
            "block": r"printf '\033[2J\033[H\033[41m\033[J\033[0m'; sleep 2; clear",
            "bright": r"printf '\033[2J\033[H\033[1;37;46m%40s\033[0m\n' x",
            "ask": r"stty raw -echo; printf '\033[3;7H\033[6n'; dd bs=1 count=6 2>/dev/null | od -An -c >/dev/cons; stty sane; echo end >/dev/cons",
            "picture": r"printf '\033[?9002h\033]frame;1;1\007\036'; sleep 2; printf '\033[?9002l'",
            "press": r"sleep 1; stty raw -echo; printf '\033[?9002h'; dd bs=1 count=3 2>/dev/null | od -An -tx1 >/dev/cons; printf '\033[?9002l'; stty sane; echo end >/dev/cons",
            "dead": r"printf '\033[?9002h\033[?1003h\033[?1006h'; sleep 1; kill -9 $$",
        }.items():
            g.cmd(f"cat > /tmp/{name} <<'EOF'\n{text}\nEOF")
        g.proc.stdin.write(b"wm --defaults\n")
        g.proc.stdin.flush()
        time.sleep(2)

        assert any(n > .3 and c == bytes(3) for c, n in run("block").items()), "no screen of the active color"
        time.sleep(1.5)
        assert any(n > .001 and min(c[1:]) > c[0] + 80 for c, n in run("bright").items()), "no background behind text"
        keys.type("sh /tmp/ask\n")
        assert "033 [ 3 ; 7 R" in " ".join(g.until(b"end\n", 5).split())
        assert any(n > .1 and c[1] > 200 and not c[0] and not c[2] for c, n in run("picture").items()), "no picture"
        time.sleep(1.5)
        keys.type("sh /tmp/press\n")
        time.sleep(2)
        keys.tap("a")
        assert "ff 1e 9e" in g.until(b"end\n", 5)
        run("dead", 2)
        for _ in range(5):
            keys.move(3, 3)
            time.sleep(0.1)
        assert g.proc.poll() is None
        keys.type("echo alive >/dev/cons\n")
        g.until(b"alive\n", 5)
        print("terminal: backgrounds, bright text, cursor question, picture, key press and release, a dead program: PASS")


main()
