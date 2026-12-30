#!/usr/bin/env python3
"""Generate XII's console font assets:

  font/sony-fixed.hex   ASCII glyphs U+0020..U+007E (16 bytes each),
                        taken verbatim from the Sony Fixed Bold fork
                        in font/sony-fixed-bold-16.bdf (see font/NOTICE)
  font/unicode.hex      glyph atlas (format documented in font/unicode.h):
                        the Latin-1 supplement U+00A1..U+00FF from the
                        same Sony Fixed fork BDF, drawn box, block and
                        symbol glyphs, plus the mascot's
                        non-ASCII extension code points listed in
                        font/sony-fixed-unicode.txt
  font/gallant.hex      12x22 Sun Gallant cells for wm and the console: ASCII, then two
                        cells per font/unicode.hex entry in its order,
                        from font/gallant-12x22.hex; code points Gallant
                        lacks reuse the 16-row glyph
  build/gallantmore     the Gallant glyphs outside font/unicode.hex: a count,
                        sorted 16-bit code points, then a 12x22 cell each
  build/vga             the font of wm in the same form: the 9x16 cells of
                        font/vga.hex blown up to 12x22
  build/claw            the console font: the same with the letters of
                        font/claw.txt over it
  build/whisker         font/whisker.txt and the accented letters made from it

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
MORE_OUT = ROOT / 'build/gallantmore'
WHISKER = ROOT / 'font/whisker.txt'
CLAW = ROOT / 'font/claw.txt'
VGA = ROOT / 'font/vga.hex'
WIDER = (0, 0, 1, 2, 3, 3, 4, 5, 5, 6, 7, 8)
TALLER = (0, 1, 2, 2, 3, 4, 5, 5, 6, 6, 7, 7, 8, 9, 9, 10, 11, 11, 12, 13, 14, 15)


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


LINES = {
    0x2500: 'l1r1', 0x2501: 'l3r3', 0x2502: 'u1d1', 0x2503: 'u3d3',
    0x250c: 'r1d1', 0x2510: 'l1d1', 0x2514: 'u1r1', 0x2518: 'u1l1',
    0x251c: 'u1r1d1', 0x2524: 'u1l1d1', 0x252c: 'l1r1d1', 0x2534: 'l1r1u1', 0x253c: 'u1r1d1l1',
    0x2550: 'l2r2', 0x2551: 'u2d2', 0x2554: 'r2d2', 0x2557: 'l2d2', 0x255a: 'u2r2', 0x255d: 'u2l2',
    0x2560: 'u2r2d2', 0x2563: 'u2l2d2', 0x2566: 'l2r2d2', 0x2569: 'l2r2u2', 0x256c: 'u2r2d2l2',
    0x256d: 'r1d1', 0x256e: 'l1d1', 0x256f: 'u1l1', 0x2570: 'u1r1',
}
SHAPES = {
    0x3c0: '00000000007eff242424242466000000', 0x2013: '00000000000000007e00000000000000',
    0x2014: '0000000000000000ff00000000000000', 0x2018: '00000c18181c0c000000000000000000',
    0x2019: '0000181c0c0c18000000000000000000', 0x201c: '00003366667733000000000000000000',
    0x201d: '00006677333366000000000000000000', 0x2022: '0000000000183c3c3c18000000000000',
    0x2026: '000000000000000000000000dbdb0000', 0x20ac: '00001e3330307c307c3030331e000000',
    0x2190: '000000001030607e7e60301000000000', 0x2191: '0000183c7edb18181818181818000000',
    0x2192: '00000000080c067e7e060c0800000000', 0x2193: '000018181818181818db7e3c18000000',
    0x2260: '00000000067e0c18307e606000000000', 0x2264: '000000060c1830180c06007e00000000',
    0x2265: '0000006030180c183060007e00000000', 0x25a0: '000000007e7e7e7e7e7e7e7e00000000',
    0x25b2: '0000000018183c3c7e7effff00000000', 0x25ba: '00000080c0e0f0f8fcf8f0e0c0800000',
    0x25bc: '00000000ffff7e7e3c3c181800000000', 0x25c4: '0000000103070f1f3f1f0f0703010000',
    0x25c6: '00000010387cfefffe7c381000000000', 0x25cb: '000000003c66c3c3c3c3663c00000000',
    0x25cf: '000000003c7effffffff7e3c00000000', 0x2660: '000010387cfefefe6c10387c00000000',
    0x2663: '000038387cd6fed610387c0000000000', 0x2665: '00006cfefefefe7c3810000000000000',
    0x2666: '000010387cfe7c381000000000000000', 0x2713: '0000000103060c0cd8d8707020000000',
}


def drawn_glyphs():
    """Box drawing, block elements and symbols for the 8x16 cell, as '#' row strings."""
    result = {}

    def cell(cp, inside):
        result[cp] = [''.join('#' if inside(x, y) else '.' for x in range(8)) for y in range(16)]

    for cp, arms in LINES.items():
        arm = {arms[i]: int(arms[i + 1]) for i in range(0, len(arms), 2)}
        def band(x, y, half):
            wide, tall = 4 - half <= x < 4 + half, 8 - half <= y < 8 + half
            return ('l' in arm and tall and x < 4 + half) or ('r' in arm and tall and x >= 4 - half) or \
                ('u' in arm and wide and y < 8 + half) or ('d' in arm and wide and y >= 8 - half)
        weight = max(arm.values())
        cell(cp, lambda x, y: band(x, y, 1 if weight == 1 else 3 if weight == 2 else 2) and not (weight == 2 and band(x, y, 1)))
    for cp, corner in ((0x256d, (3, 7)), (0x256e, (4, 7)), (0x256f, (4, 8)), (0x2570, (3, 8))):
        x, y = corner
        result[cp][y] = result[cp][y][:x] + '.' + result[cp][y][x + 1:]
    cell(0x2580, lambda x, y: y < 8)
    cell(0x2590, lambda x, y: x >= 4)
    cell(0x2594, lambda x, y: y < 2)
    cell(0x2595, lambda x, y: x == 7)
    for i in range(1, 9):
        cell(0x2580 + i, lambda x, y: y >= 16 - 2 * i)
        cell(0x2590 - i, lambda x, y: x < i)
    cell(0x2591, lambda x, y: x % 4 == y % 2 * 2)
    cell(0x2592, lambda x, y: (x + y) % 2 == 0)
    cell(0x2593, lambda x, y: x % 4 != y % 2 * 2)
    for i, quadrants in enumerate((4, 8, 1, 13, 9, 7, 11, 2, 6, 14)):
        cell(0x2596 + i, lambda x, y: quadrants >> ((x >= 4) + (y >= 8) * 2) & 1)
    for cp, bits in SHAPES.items():
        rows = bytes.fromhex(bits.ljust(32, '0')[:32])
        cell(cp, lambda x, y: rows[y] & (128 >> x))
    return result


def hex_cells(path):
    pairs = (line.split(':') for line in path.read_text().splitlines())
    return {int(cp, 16): bytes.fromhex(bits) for cp, bits in pairs}


def more_blob(source, unicode_glyphs):
    known = {cp for cp, _ in unicode_glyphs}
    more = sorted(cp for cp in source if cp > 126 and cp not in known)
    return cell_blob({cp: source[cp] for cp in more})


def cell_blob(cells):
    return struct.pack(f'<I{len(cells)}H', len(cells), *sorted(cells)) + b''.join(cells[cp] for cp in sorted(cells))


def drawn_cells(path):
    cells = {}
    for line in path.read_text().splitlines():
        if ' ' in line:
            cp, top = line.split()
            rows = cells[int(cp, 16)] = [0] * int(top)
            continue
        row, _, times = line.partition('*')
        if len(row) != 12 or set(row) - {'.', '#'}:
            raise SystemExit(f'{path.name}: invalid glyph row {line!r}')
        rows += [int(row.replace('.', '0').replace('#', '1'), 2) << 4] * int(times or 1)
    if any(len(rows) > 22 for rows in cells.values()):
        raise SystemExit(f'{path.name}: a glyph is taller than 22 rows')
    return {cp: rows + [0] * (22 - len(rows)) for cp, rows in cells.items()}


def shorter(rows):
    rows = list(rows)
    for top, end in ((10, 17), (3, 10)):
        del rows[next((y for y in range(end - 1, top, -1) if rows[y] == rows[y - 1]), end - 1)]
    return [0, 0] + rows


def accented(cells, source):
    result = {cp: rows for cp, rows in cells.items() if not unicodedata.combining(chr(cp))}
    for cp in source:
        parts = [ord(c) for c in unicodedata.normalize('NFD', chr(cp))]
        if cp in result or len(parts) != 2 or parts[0] not in cells or parts[1] not in cells:
            continue
        letter, mark = (cells[part] for part in parts)
        above = parts[1] < 0x323
        if above and parts[0] in (0x69, 0x6a):
            letter = cells[0x131] if parts[0] == 0x69 else [0] * 7 + letter[7:]
        elif above and any(letter[:3]):
            continue
        elif above and any(letter[:7]):
            letter, mark = shorter(letter), mark[2:] + [0, 0]
        result[cp] = [a | b for a, b in zip(letter, mark)]
    return {cp: struct.pack('>22H', *rows) for cp, rows in result.items()}


def blown_up(cell):
    rows = struct.unpack('>16H', cell)
    return struct.pack('>22H', *(sum(0x8000 >> x for x, column in enumerate(WIDER) if rows[y] & 0x8000 >> column) for y in TALLER))


def gallant_blob(source, unicode_glyphs):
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
    for cp, rows in drawn_glyphs().items():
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
    source = hex_cells(GALLANT)
    MORE_OUT.write_bytes(more_blob(source, unicode_glyphs))
    whisker = drawn_cells(WHISKER)
    (ROOT / 'build/whisker').write_bytes(cell_blob(accented(whisker, source)))
    vga = {cp: blown_up(cell) for cp, cell in hex_cells(VGA).items()}
    (ROOT / 'build/vga').write_bytes(cell_blob(vga))
    claw = {cp: struct.pack('>22H', *rows) for cp, rows in drawn_cells(CLAW).items()}
    (ROOT / 'build/claw').write_bytes(cell_blob(vga | claw))
    unicode_blob = struct.pack('<I', len(records)) + b''.join(records)
    for path, blob in ((ASCII_OUT, ascii_data), (UNICODE_OUT, unicode_blob), (GALLANT_OUT, gallant_blob(source, unicode_glyphs))):
        text = blob.hex()
        path.write_text('\n'.join(text[i:i + 64] for i in range(0, len(text), 64)) + '\n')
        print(f'wrote {path}: {len(blob)} bytes')
    print(f'Sony Fixed fork: 95 ASCII glyphs, {len(records)} Unicode glyphs')


if __name__ == '__main__':
    main()
