#!/usr/bin/env python3
"""Generate XII's console font assets:

  font/sony-fixed.hex   ASCII glyphs U+0020..U+007E (16 bytes each),
                        taken verbatim from the Sony Fixed Bold fork
                        in font/sony-fixed-bold-16.bdf (see font/NOTICE)
  font/unicode.hex      glyph atlas (format documented in font/unicode.h):
                        the Latin-1 supplement U+00A1..U+00FF from the
                        same Sony Fixed fork BDF, plus the mascot's
                        non-ASCII extension code points listed in
                        font/sony-fixed-unicode.txt
  font/gallant.hex      12x22 Sun Gallant cells for wm: ASCII, then two
                        cells per font/unicode.hex entry in its order,
                        from font/gallant-12x22.hex; code points Gallant
                        lacks reuse the 16-row glyph

Deterministic, standard library only. Validates exact ASCII coverage,
complete Latin-1 supplement coverage, and that the Unicode glyphs cover
exactly the non-ASCII code points used by
root/usr/share/misc/mascot-default.
"""
import struct
import unicodedata
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BDF = ROOT / 'font/sony-fixed-bold-16.bdf'
UNICODE_SOURCE = ROOT / 'font/sony-fixed-unicode.txt'
MASCOT = ROOT / 'root/usr/share/misc/mascot-default'
ASCII_OUT = ROOT / 'font/sony-fixed.hex'
UNICODE_OUT = ROOT / 'font/unicode.hex'
GALLANT = ROOT / 'font/gallant-12x22.hex'
GALLANT_OUT = ROOT / 'font/gallant.hex'


def parse_bdf():
    glyphs = {}
    ascent = None
    lines = BDF.read_text(encoding='utf-8', errors='replace').splitlines()
    i = 0
    while i < len(lines):
        line = lines[i]
        if line.startswith('FONT_ASCENT'):
            ascent = int(line.split()[1])
        if not line.startswith('STARTCHAR'):
            i += 1
            continue
        enc = None
        bbx = None
        dwidth = None
        rows = []
        i += 1
        while i < len(lines) and not lines[i].startswith('ENDCHAR'):
            parts = lines[i].split()
            if parts and parts[0] == 'ENCODING':
                enc = int(parts[1])
            elif parts and parts[0] == 'BBX':
                bbx = tuple(int(v) for v in parts[1:5])
            elif parts and parts[0] == 'DWIDTH':
                dwidth = int(parts[1])
            elif parts and parts[0] == 'BITMAP':
                i += 1
                while i < len(lines) and not lines[i].startswith('ENDCHAR'):
                    rows.append(lines[i].strip())
                    i += 1
                break
            i += 1
        if enc is not None:
            glyphs[enc] = (bbx, dwidth, rows)
        i += 1
    if ascent is None:
        raise SystemExit('BDF has no FONT_ASCENT')
    return ascent, glyphs


def ascii_blob():
    ascent, glyphs = parse_bdf()
    blob = bytearray()
    for cp in range(32, 127):
        if cp not in glyphs:
            raise SystemExit(f'BDF is missing U+{cp:04X}')
        (w, h, xoff, yoff), dwidth, rows = glyphs[cp]
        if dwidth != 8:
            raise SystemExit(f'glyph U+{cp:04X} DWIDTH is {dwidth}, expected 8')
        if len(rows) != h:
            raise SystemExit(f'glyph U+{cp:04X} has {len(rows)} bitmap rows, BBX height is {h}')
        if w != 8:
            raise SystemExit(f'glyph U+{cp:04X} width {w} is not the 8-pixel cell width')
        cell = bytearray(16)
        top = ascent - (yoff + h)
        if top < 0 or top + h > 16:
            raise SystemExit(f'glyph U+{cp:04X} does not fit the 8x16 cell (top={top}, height={h})')
        for y, row in enumerate(rows):
            cell[top + y] = int(row[:2], 16)
        blob += cell
    return bytes(blob)


def parse_unicode_source():
    glyphs = {}
    header = None
    rows = []

    def flush():
        if header is not None:
            glyphs[header] = rows

    for line in UNICODE_SOURCE.read_text(encoding='utf-8').splitlines():
        if line.startswith('# unicode '):
            flush()
            parts = line[1:].strip().split()
            cp = int(parts[1][2:], 16)
            cells = 1
            for part in parts[2:]:
                if part.startswith('cells='):
                    cells = int(part[6:])
            header = (cp, cells)
            rows = []
            continue
        if header is None:
            continue
        if set(line) - {'.', '#'}:
            raise SystemExit(f'invalid character in glyph row {line!r}')
        rows.append(line)
    flush()
    return glyphs


def bdf_latin1_glyphs():
    """U+00A1..U+00FF from the Sony Fixed fork BDF, as '#' row strings."""
    ascent, glyphs = parse_bdf()
    result = {}
    for cp in range(0xa1, 0x100):
        if cp not in glyphs:
            raise SystemExit(f'BDF is missing U+{cp:04X}')
        (w, h, xoff, yoff), dwidth, rows = glyphs[cp]
        if w != 8 or dwidth != 8 or len(rows) != h:
            raise SystemExit(f'glyph U+{cp:04X} is not an 8-pixel-wide {h}-row cell')
        top = ascent - (yoff + h)
        if top < 0 or top + h > 16:
            raise SystemExit(f'glyph U+{cp:04X} does not fit the 8x16 cell (top={top}, height={h})')
        grid = ['.' * 8 for _ in range(16)]
        for y, row in enumerate(rows):
            bits = int(row[:2], 16)
            grid[top + y] = ''.join('#' if bits & (128 >> x) else '.' for x in range(8))
        result[cp] = grid
    return result


def gallant_blob(unicode_glyphs):
    source = {}
    for line in GALLANT.read_text().splitlines():
        cp, bits = line.split(':')
        source[int(cp, 16)] = bytes.fromhex(bits)
    blob = b''.join(source[cp] for cp in range(32, 127))
    for (cp, cells), rows in sorted(unicode_glyphs.items()):
        if cp in source:
            blob += source[cp] + bytes(44)
            continue
        left = 2 if cp in (0xfe59, 0xfe5a) else cells * 2
        grid = ['.' * 24] * 3 + [('.' * left + row).ljust(24, '.') for row in rows] + ['.' * 24] * 3
        for half in (0, 12):
            for row in grid:
                blob += (int(row[half:half + 12].replace('.', '0').replace('#', '1'), 2) << 4).to_bytes(2, 'big')
    return blob


def main():
    ascii_data = ascii_blob()
    unicode_glyphs = parse_unicode_source()
    for cp, rows in bdf_latin1_glyphs().items():
        unicode_glyphs.setdefault((cp, 1), rows)
    logo = MASCOT.read_text(encoding='utf-8')
    needed = sorted({ord(c) for c in logo if ord(c) > 126})
    have = sorted(cp for cp, cells in unicode_glyphs)
    missing = [cp for cp in needed if cp not in have]
    if missing:
        raise SystemExit(f'mascot Unicode coverage wrong: missing={missing} have={have}')
    missing = [cp for cp in range(0xa1, 0x100) if cp not in have]
    if missing:
        raise SystemExit(f'Latin-1 coverage wrong: missing={missing}')
    records = []
    for (cp, cells), rows in sorted(unicode_glyphs.items()):
        if len(rows) != 16 or any(len(r) != cells * 8 for r in rows):
            raise SystemExit(f'glyph U+{cp:04X} must have 16 rows of {cells * 8} columns')
        expected = 2 if unicodedata.east_asian_width(chr(cp)) in 'WF' else 1
        if cells != expected:
            raise SystemExit(f'glyph U+{cp:04X} cells={cells}, display width is {expected}')
        bits = bytearray(32)
        for y, row in enumerate(rows):
            for x, ch in enumerate(row):
                if ch == '#':
                    bits[y * 2 + x // 8] |= 128 >> (x % 8)
        if not any(bits):
            raise SystemExit(f'glyph U+{cp:04X} is blank')
        records.append(struct.pack('<I', cp) + bytes([cells, 0, 0, 0]) + bytes(bits))
    unicode_blob = struct.pack('<I', len(records)) + b''.join(records)
    for path, blob in ((ASCII_OUT, ascii_data), (UNICODE_OUT, unicode_blob), (GALLANT_OUT, gallant_blob(unicode_glyphs))):
        text = blob.hex()
        path.write_text('\n'.join(text[i:i + 64] for i in range(0, len(text), 64)) + '\n')
        print(f'wrote {path}: {len(blob)} bytes')
    print(f'Sony Fixed fork: 95 ASCII glyphs, {len(records)} Unicode glyphs')


if __name__ == '__main__':
    main()
