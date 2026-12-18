#!/usr/bin/env python3
"""Pixel-level framebuffer Unicode acceptance test for AMD64.

Boots the ISO with a QMP socket, drives the shell over serial, and
verifies the mirrored GRUB framebuffer (800x600, 8x16 cells) itself:
every non-ASCII mascot glyph, Latin-1 accented glyphs, fetch label
alignment at cell 18, mixed ASCII/Unicode text, invalid UTF-8 handling,
right-edge wrapping and scrolling. Test data lines are fed to head(1) reading raw stdin and
then cat(1)ed out, because the interactive shell line editor only
accepts printable ASCII typed input.
"""
import json
import os
import selectors
import socket
import struct
import subprocess
import tempfile
import time
import unicodedata
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LOGO = (ROOT / 'root/usr/share/misc/mascot-default').read_text(encoding='utf-8')
ASCII_FONT = bytes.fromhex((ROOT / 'font/sony-fixed.hex').read_text())
BLOB = bytes.fromhex((ROOT / 'font/unicode.hex').read_text())
COUNT = struct.unpack('<I', BLOB[:4])[0]
ATLAS = {}
for i in range(COUNT):
    CP, CELLS = struct.unpack('<IB', BLOB[4 + i * 40:4 + i * 40 + 5])
    ATLAS[CP] = (CELLS, BLOB[4 + i * 40 + 8:4 + i * 40 + 40])


def cells(text):
    return sum(2 if unicodedata.east_asian_width(c) in 'WF' else 0 if unicodedata.combining(c) else 1 for c in text)


def row_pixels(text):
    rows = [[] for _ in range(16)]
    for ch in text:
        cp = ord(ch)
        if cp < 128:
            glyph = ASCII_FONT[(cp - 32) * 16:(cp - 32) * 16 + 16]
            for y in range(16):
                rows[y] += [bool(glyph[y] & (128 >> x)) for x in range(8)]
        else:
            width, bits = ATLAS[cp]
            for y in range(16):
                rows[y] += [bool(bits[y * 2 + x // 8] & (128 >> (x % 8))) for x in range(width * 8)]
    return rows


def find_rows(w, h, img, text):
    expected = row_pixels(text)
    pw = len(expected[0])
    found = []
    for y0 in range(0, h - 15, 16):
        ok = True
        for y in range(16):
            base = (y0 + y) * w * 3
            for x in range(pw):
                if (img[base + x * 3:base + x * 3 + 3] == b'\xaa\xaa\xaa') != expected[y][x]:
                    ok = False
                    break
            if not ok:
                break
        if ok:
            found.append(y0)
    return found


class Guest:
    def __init__(self):
        self.dir = Path(tempfile.mkdtemp(prefix='mxfbuni64-'))
        cmd = ["qemu-system-x86_64", "-accel", os.environ.get("MX_ACCEL", "tcg"), "-cpu", "qemu64",
               "-m", "256", "-display", "none", "-serial", "stdio", "-monitor", "none", "-nic", "none",
               "-no-reboot", "-object", "memory-backend-ram,id=ram,size=256M,reserve=off",
               "-machine", "memory-backend=ram", "-cdrom", str(ROOT / 'dist/minixel-amd64-dev.iso'),
               "-boot", "d", "-qmp", f"unix:{self.dir}/qmp,server=on,wait=off"]
        self.proc = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        self.sel = selectors.DefaultSelector()
        self.sel.register(self.proc.stdout, selectors.EVENT_READ)
        self.buf = b""
        self.mark = 0

    def wait_prompt(self, timeout=60):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if self.buf[self.mark:].endswith(b'# '):
                return True
            if not self.sel.select(0.5):
                continue
            chunk = os.read(self.proc.stdout.fileno(), 4096)
            if not chunk:
                break
            self.buf += chunk.replace(b'\r', b'')
        return False

    def send(self, data):
        self.mark = len(self.buf)
        self.proc.stdin.write(data)
        self.proc.stdin.flush()
        assert self.wait_prompt(), (data[:80], self.buf[-1000:])

    def via_file(self, data):
        self.proc.stdin.write(b'head -n 1 > /tmp/t.txt\n')
        self.proc.stdin.flush()
        time.sleep(0.7)
        self.mark = len(self.buf)
        self.proc.stdin.write(data + b'\n')
        self.proc.stdin.flush()
        assert self.wait_prompt(30), data[:80]
        self.send(b'cat /tmp/t.txt\n')

    def screendump(self):
        with socket.socket(socket.AF_UNIX) as sock:
            sock.connect(str(self.dir / 'qmp'))
            stream = sock.makefile('rwb', buffering=0)
            assert 'QMP' in json.loads(stream.readline())

            def execute(req):
                stream.write(json.dumps(req).encode() + b'\n')
                while True:
                    msg = json.loads(stream.readline())
                    if 'return' in msg or 'error' in msg:
                        return msg

            execute({'execute': 'qmp_capabilities'})
            execute({'execute': 'screendump', 'arguments': {'filename': str(self.dir / 'fb.ppm')}})
        fmt, dims, maxval, img = (self.dir / 'fb.ppm').read_bytes().split(b'\n', 3)
        w, h = map(int, dims.split())
        assert fmt == b'P6' and maxval == b'255' and (w, h) == (800, 600)
        return w, h, img

    def sendkey(self, keys):
        with socket.socket(socket.AF_UNIX) as sock:
            sock.connect(str(self.dir / 'qmp'))
            stream = sock.makefile('rwb', buffering=0)
            assert 'QMP' in json.loads(stream.readline())

            def execute(req):
                stream.write(json.dumps(req).encode() + b'\n')
                while True:
                    msg = json.loads(stream.readline())
                    if 'return' in msg or 'error' in msg:
                        return msg

            execute({'execute': 'qmp_capabilities'})
            for key in keys:
                execute({'execute': 'send-key', 'arguments': {'keys': [{'type': 'qcode', 'data': key}], 'hold-time': 120}})
                time.sleep(0.18)

    def close(self):
        self.proc.kill()


def main():
    g = Guest()
    try:
        assert g.wait_prompt(60) and b'MINIXEL amd64 USER PASS' in g.buf, g.buf[-1000:]
        assert b'Welcome to MINIXEL!' in g.buf
        g.send(b'fetch\n')
        w, h, img = g.screendump()
        arch_band = None
        for line in LOGO.splitlines():
            bands = find_rows(w, h, img, ' ' + line)
            assert bands, f"mascot line not rendered on framebuffer: {line!r}"
            if line == LOGO.splitlines()[1]:
                arch_band = bands[0]
        # Labels sit at display cell 18 (= 1 leading space + widest logo
        # row of 14 cells + 3-space gap); verify 'arch:' glyphs there.
        label_col = 1 + max(map(cells, LOGO.splitlines())) + 3
        expected = row_pixels('arch:')
        x0 = label_col * 8
        assert all((img[((arch_band + y) * w + x0 + x) * 3:((arch_band + y) * w + x0 + x) * 3 + 3] == b'\xaa\xaa\xaa') == expected[y][x]
                   for y in range(16) for x in range(40)), 'arch: not at cell 18 on framebuffer'
        # clear must erase the framebuffer and home the cursor: the
        # following command is at the top, with no escape-sequence text.
        g.send(b'echo BEFORECLEAR\n')
        g.send(b'clear\n')
        g.send(b'echo AFTERCLEAR\n')
        w, h, img = g.screendump()
        assert find_rows(w, h, img, 'AFTERCLEAR') == [16], find_rows(w, h, img, 'AFTERCLEAR')
        assert not find_rows(w, h, img, 'BEFORECLEAR')
        assert not find_rows(w, h, img, '[2J[H')
        # PS/2 backspace editing redraws the line on the framebuffer.
        g.mark = len(g.buf)
        g.sendkey(['e', 'c', 'h', 'o', 'spc', 'a', 'b', 'c', 'backspace', 'backspace', 'x', 'y', 'ret'])
        assert g.wait_prompt(15), g.buf[g.mark:]
        w, h, img = g.screendump()
        assert find_rows(w, h, img, '# echo axy'), 'backspace redraw garbled on framebuffer'
        g.via_file("A／､Z".encode('utf-8'))
        w, h, img = g.screendump()
        assert find_rows(w, h, img, 'A／､Z'), 'mixed ASCII/Unicode line not rendered'
        accented = "ÀÉÎÖÜ àèêë áàâä íìîï óòôö úùûü ñç"
        g.via_file(accented.encode('utf-8'))
        w, h, img = g.screendump()
        assert find_rows(w, h, img, accented), 'Latin-1 accented glyphs not rendered'
        g.via_file("café／".encode('utf-8'))
        w, h, img = g.screendump()
        assert find_rows(w, h, img, 'café／'), 'mixed Latin-1/CJK line not rendered'
        g.via_file(b'X\xffY')
        g.via_file(b'X\xe3\x81Y')
        w, h, img = g.screendump()
        assert len(find_rows(w, h, img, 'XY')) >= 2, 'invalid UTF-8 corrupted following characters'
        g.via_file(b'x' * 99 + "／END".encode('utf-8'))
        w, h, img = g.screendump()
        wrapped = find_rows(w, h, img, '／END')
        xs = find_rows(w, h, img, 'x' * 99)
        assert wrapped and xs and xs[0] + 16 == wrapped[0], (wrapped, xs)
        g.send(b'seq 1 40\n')
        g.via_file("MARK／".encode('utf-8'))
        w, h, img = g.screendump()
        assert find_rows(w, h, img, 'MARK／'), 'marker line missing after scrolling'
        assert not find_rows(w, h, img, 'ELF64 credentials PASS'), 'early boot line should have scrolled off'
        # Ctrl-C during a foreground sleep interrupts it with status 130.
        g.mark = len(g.buf)
        g.proc.stdin.write(b'sleep 30\n')
        g.proc.stdin.flush()
        time.sleep(1.0)
        g.proc.stdin.write(b'\x03')
        g.proc.stdin.flush()
        assert g.wait_prompt(10), g.buf[g.mark:]
        assert b'^C' in g.buf[g.mark:], g.buf[g.mark:]
        g.send(b'echo $?\n')
        assert b'\n130\n' in g.buf[g.mark:], g.buf[g.mark:]
        print('AMD64 framebuffer Unicode: mascot glyphs, alignment, mixed, invalid, wrap, scroll PASS')
    finally:
        g.close()


if __name__ == '__main__':
    main()
