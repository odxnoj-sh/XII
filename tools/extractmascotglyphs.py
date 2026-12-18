#!/usr/bin/env python3
"""Extract the mascot Unicode glyph bitmaps from the host fallback font.

Ground truth (2026-12-15): the host terminal is urxvt (see
~/.Xresources) with the Sony Fixed Bold fork bitmap as its primary
font. Sony Fixed has no glyphs for the mascot's Japanese code points;
fontconfig fallback (fc-match with the Sony Fixed family, and plain
fc-match) selects VL Gothic Regular for every one of them:

    /usr/share/fonts/truetype/vlgothic/VL-Gothic-Regular.ttf

This script renders each required code point from that file with
FreeType (via Pillow) at 16px, baseline at row 14 of the 16-row cell
(matching the Sony fork's FONT_ASCENT=14), and thresholds coverage
at 96/255 to a 1-bit bitmap. Direct 16px rendering was measured
against the grayscale host rendering; 96/255 is within a few percent
of the coverage-optimal threshold (128/255) and keeps the small
halfwidth rings intact. Glyphs whose ink exceeds the 16-row cell (the fullwidth
paren) are re-rendered at 15px so the whole curve fits the cell.
Writes font/sony-fixed-unicode.txt in the format
tools/genminixelfont.py consumes. It is a provenance/record script
only; builds never run it (the checked-in .txt is the source).
"""
import sys
import unicodedata
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
FONT_PATH = Path(sys.argv[1]) if len(sys.argv) > 1 else Path("/usr/share/fonts/truetype/vlgothic/VL-Gothic-Regular.ttf")
MASCOT = ROOT / 'root/usr/share/misc/mascot-default'
OUT = ROOT / 'font/sony-fixed-unicode.txt'


def main():
    font = ImageFont.truetype(str(FONT_PATH), size=16)
    logo = MASCOT.read_text(encoding='utf-8')
    codepoints = sorted({ord(c) for c in logo if ord(c) > 126})
    lines = [
        "# Sony Fixed Unicode extension glyphs for the MINIXEL mascot.",
        "# Extracted 2026-12-15 from VL-Gothic-Regular.ttf (the fontconfig",
        "# fallback urxvt selects for every code point below; Sony Fixed",
        "# itself has no glyphs for them) rendered with FreeType at 16px,",
        "# baseline row 14, coverage thresholded at 96/255. Not hand-drawn.",
        "# Regenerate with tools/extractmascotglyphs.py (system font + Pillow).",
    ]
    for cp in codepoints:
        ch = chr(cp)
        cells = 2 if unicodedata.east_asian_width(ch) in 'WF' else 1
        # Detect ink overflowing the 16-row cell on a taller scratch
        # canvas; if so, fit the glyph by rendering at 15px instead.
        scratch = Image.new('L', (cells * 8, 24), 0)
        ImageDraw.Draw(scratch).text((0, 14), ch, font=font, fill=255, anchor='ls')
        bbox = scratch.getbbox()
        if bbox and (bbox[1] < 0 or bbox[3] > 16):
            small = ImageFont.truetype(str(FONT_PATH), size=15)
            canvas = Image.new('L', (cells * 8, 16), 0)
            ImageDraw.Draw(canvas).text((0, 13), ch, font=small, fill=255, anchor='ls')
            print(f'U+{cp:04X} overflows cell (bbox={bbox}), fitted at 15px')
        else:
            canvas = scratch.crop((0, 0, cells * 8, 16))
        pixels = canvas.load()
        lines.append(f"# unicode U+{cp:04X} cells={cells}")
        ink = 0
        for y in range(16):
            row = ''.join('#' if pixels[x, y] > 96 else '.' for x in range(cells * 8))
            ink += row.count('#')
            lines.append(row)
        if not ink:
            raise SystemExit(f'no ink rendered for U+{cp:04X}')
        print(f'U+{cp:04X} {ch} cells={cells} ink={ink} advance={font.getlength(ch)}')
    OUT.write_text('\n'.join(lines) + '\n')
    print(f'wrote {OUT} from {FONT_PATH}')


if __name__ == '__main__':
    main()
