#!/usr/bin/env python3
"""Extract the mascot Unicode glyph bitmaps from the host fonts.

Ground truth (2026-12-15): the host terminal is urxvt (see
~/.Xresources) with the Sony Fixed Bold fork bitmap as its primary
font. Sony Fixed has no glyphs for the mascot's non-Latin-1 code points,
so they come from other faces. The Japanese/fullwidth glyphs retained
from the original mascot were extracted from VL Gothic Regular.

The mascot's current extension code points are rendered from faces
chosen to match the 2-pixel stroke weight of Sony Fixed Bold: Noto Sans
Mono ExtraCondensed SemiBold for U+03C9, U+1D54 and U+204F (narrow
enough to fit the 8-pixel cell), and Noto Sans CJK Bold for the two
fullwidth parentheses U+FE59 and U+FE5A. When a preferred face is not
installed the script falls back to host fontconfig order.

This script preserves existing entries in font/sony-fixed-unicode.txt
and renders only missing mascot code points (or the mascot code points
again with --replace). For each code point it walks the candidate fonts
(or uses an explicitly supplied font path) and picks the first
supporting font whose glyph fits the cell width. Rendering uses FreeType
(via Pillow) at 16px, baseline at row 14 of the 16-row cell (matching the
Sony fork's FONT_ASCENT=14), and thresholds coverage at 64/255 to a 1-bit
bitmap. Glyphs whose ink exceeds the 16-row cell (fullwidth punctuation)
are re-rendered at 15px so the whole curve fits the cell. Latin-1
supplement glyphs come from the Sony Fixed BDF at build time, so they are
not duplicated here.
Writes font/sony-fixed-unicode.txt in the format
tools/genxiifont.py consumes. It is a provenance/record script only;
builds never run it (the checked-in .txt is the source).
"""
import argparse
import subprocess
import unicodedata
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
FONT_PATH = Path("/usr/share/fonts/truetype/vlgothic/VL-Gothic-Regular.ttf")
FONT_OVERRIDE = None
MASCOT = ROOT / 'root/usr/share/misc/mascot-default'
OUT = ROOT / 'font/sony-fixed-unicode.txt'

# Preferred faces for the mascot's current extension code points, picked so
# the stroke weight matches the Sony Fixed Bold console font. The mapping is
# by file name under /usr/share/fonts; a missing face falls back to fontconfig.
PREFERRED = {
    0x03c9: 'NotoSansMono-ExtraCondensedSemiBold.ttf',
    0x1d54: 'NotoSansMono-ExtraCondensedSemiBold.ttf',
    0x204f: 'NotoSansMono-ExtraCondensedSemiBold.ttf',
    0xfe59: 'NotoSansCJK-Bold.ttc',
    0xfe5a: 'NotoSansCJK-Bold.ttc',
}
FONT_ROOT = Path('/usr/share/fonts')


def preferred_font(cp):
    name = PREFERRED.get(cp)
    if not name or not FONT_ROOT.is_dir():
        return []
    return sorted(FONT_ROOT.rglob(name))[:1]


def font_candidates(cp):
    """Return candidate font files for U+cp, best first."""
    if FONT_OVERRIDE:
        return [FONT_OVERRIDE]
    preferred = preferred_font(cp)
    try:
        supported = set(filter(None, subprocess.check_output(
            ['fc-list', '-f', '%{file}\n', f':charset={cp:x}'], text=True).splitlines()))
        ordered = subprocess.check_output(
            ['fc-match', '-s', '-f', '%{file}\n', f':charset={cp:x}'], text=True).splitlines()
        result = [str(p) for p in preferred]
        for path in ordered:
            if path in supported and path not in result and Path(path).is_file():
                result.append(path)
        if result:
            return [Path(p) for p in result]
    except (OSError, subprocess.CalledProcessError):
        pass
    return [FONT_PATH]


def draw_cell(font_path, cp, cells, size):
    font = ImageFont.truetype(str(font_path), size=size)
    scratch = Image.new('L', (cells * 8 + 32, 24), 0)
    baseline = 14 if size == 16 else 13
    ImageDraw.Draw(scratch).text((-4 if cp in (0xfe59, 0xfe5a) else 0, baseline), chr(cp), font=font, fill=255, anchor='ls')
    bbox = scratch.getbbox()
    if bbox is None or bbox[0] < 0 or bbox[2] > cells * 8:
        return None
    return scratch, bbox


def render(cp, cells):
    ch = chr(cp)
    for font_path in font_candidates(cp):
        drawn = draw_cell(font_path, cp, cells, 16)
        if drawn is None:
            continue
        scratch, bbox = drawn
        fits = 0 <= bbox[1] and bbox[3] <= 16
        font = ImageFont.truetype(str(font_path), size=16)
        overflow = False
        if not fits:
            small = draw_cell(font_path, cp, cells, 15)
            if small is None:
                continue
            canvas, sbbox = small
            if sbbox[1] < 0 or sbbox[3] > 16:
                continue
            overflow = True
        else:
            canvas = scratch.crop((0, 0, cells * 8, 16))
        pixels = canvas.load()
        rows = []
        ink = 0
        for y in range(16):
            row = ''.join('#' if pixels[x, y] > 64 else '.' for x in range(cells * 8))
            ink += row.count('#')
            rows.append(row)
        if not ink:
            continue
        if overflow:
            print(f'U+{cp:04X} overflows cell (bbox={bbox}), fitted at 15px using {font_path.name}')
        print(f'U+{cp:04X} {ch} cells={cells} ink={ink} advance={font.getlength(ch):.2f} font={font_path}')
        return cells, rows
    raise SystemExit(f'no fallback font rendered U+{cp:04X} within {cells} cells')


def parse_existing():
    """Read existing glyph records so reruns preserve checked-in entries."""
    if not OUT.is_file():
        return {}
    records = {}
    header = None
    rows = []

    def flush():
        if header is not None:
            records[header[0]] = (header[1], rows[:])

    for line in OUT.read_text(encoding='utf-8').splitlines():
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
            raise SystemExit(f'invalid character in existing glyph row {line!r}')
        rows.append(line)
    flush()
    return records


def main():
    global FONT_OVERRIDE
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('font', nargs='?', type=Path,
                    help='use this font instead of the preferred/fallback selection')
    ap.add_argument('--replace', action='store_true',
                    help='re-render mascot code points that already have records')
    a = ap.parse_args()
    if a.font:
        FONT_OVERRIDE = a.font
    logo = MASCOT.read_text(encoding='utf-8')
    records = parse_existing()
    needed = sorted({ord(c) for c in logo
                     if ord(c) > 0x7e and not (0xa1 <= ord(c) <= 0xff)})
    missing = [cp for cp in needed if cp not in records]
    for cp in (needed if a.replace else missing):
        cells = 2 if unicodedata.east_asian_width(chr(cp)) in 'WF' else 1
        records[cp] = render(cp, cells)
    lines = [
        "# Sony Fixed Unicode extension glyphs for the XII mascot.",
        "# Retained Japanese/fullwidth glyphs are preserved from the",
        "# 2026-12-15 VL-Gothic-Regular.ttf extraction. Current mascot glyphs",
        "# come from bold Noto faces that match the Sony Fixed Bold stroke",
        "# weight: Noto Sans Mono ExtraCondensed SemiBold for U+03C9, U+1D54",
        "# and U+204F; Noto Sans CJK Bold for U+FE59 and U+FE5A. They were",
        "# rendered with FreeType at 16px, baseline row 14, coverage",
        "# thresholded at 64/255. Glyphs that overflow the 16-row cell are",
        "# re-rendered at 15px. Not hand-drawn.",
        "# Regenerate with tools/extractmascotglyphs.py (system fonts + Pillow).",
    ]
    for cp in sorted(records):
        cells, rows = records[cp]
        lines.append(f"# unicode U+{cp:04X} cells={cells}")
        lines.extend(rows)
    OUT.write_text('\n'.join(lines) + '\n')
    print(f'wrote {OUT} ({len(records)} glyphs; added {len(missing)})')


if __name__ == '__main__':
    main()
