#!/usr/bin/env python3
"""Render a tmux capture-pane -e dump into a PNG terminal screenshot.

Style of the historical docs/screenshots: pure black background, DejaVu Sans
Mono glyphs (Bold where the app sets SGR 1, halved RGB where dim SGR 2),
xterm 16-color palette for SGR 3X colors.
"""
import re
import sys

from PIL import Image, ImageDraw, ImageFont

PAL = {
    30: (0, 0, 0), 31: (205, 0, 0), 32: (0, 205, 0), 33: (205, 205, 0),
    34: (0, 0, 238), 35: (205, 0, 205), 36: (0, 205, 205), 37: (229, 229, 229),
    90: (85, 85, 85), 91: (255, 85, 85), 92: (85, 255, 85), 93: (255, 255, 85),
    94: (85, 85, 255), 95: (255, 85, 255), 96: (85, 255, 255), 97: (255, 255, 255),
}
DEFAULT_FG = (229, 229, 229)
BG = (0, 0, 0)

ESC_RE = re.compile(r"\x1b\[([0-9;]*)m")


def parse(text):
    rows = []
    for line in text.splitlines():
        cells = []
        fg = DEFAULT_FG
        bold = False
        dim = False
        i = 0
        while i < len(line):
            m = ESC_RE.match(line, i)
            if m:
                for code in m.group(1).split(";"):
                    code = int(code or "0")
                    if code == 0:
                        fg, bold, dim = DEFAULT_FG, False, False
                    elif code == 1:
                        bold = True
                    elif code == 2:
                        dim = True
                    elif code == 22:
                        bold = False
                        dim = False
                    elif code in PAL:
                        fg = PAL[code]
                i = m.end()
                continue
            cells.append((line[i], fg, bold, dim))
            i += 1
        rows.append(cells)
    return rows


def render(rows, out, size=20, pad_x=24, pad_y=20):
    book = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf", size)
    boldf = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf", size)
    adv = book.getsize("M")[0]
    ascent, descent = book.getmetrics()
    lh = ascent + descent
    # trim to the content bounding box, then add a small even margin
    used_cols = [j for j in range(max(len(r) for r in rows))
                 for r in rows if j < len(r) and r[j][0] not in (" ", "\x00")]
    used_rows = [i for i, r in enumerate(rows)
                 if any(ch not in (" ", "\x00") for ch, _, _, _ in r)]
    c0, c1 = min(used_cols), max(used_cols)
    rows = rows[min(used_rows):max(used_rows) + 1]
    rows = [r[c0:c1 + 1] + [(" ", BG, False, False)] * (c1 - c0 + 1 - len(r[c0:c1 + 1]))
            for r in rows]
    cols = c1 - c0 + 1
    W = int(round(cols * adv)) + 2 * pad_x
    H = len(rows) * lh + 2 * pad_y
    img = Image.new("RGB", (W, H), BG)
    draw = ImageDraw.Draw(img)
    for y, row in enumerate(rows):
        x = float(pad_x)
        for ch, fg, bold, dim in row:
            if ch not in (" ", "\x00"):
                color = tuple(c // 2 for c in fg) if dim else fg
                if ch == "\x00":
                    color = BG
                draw.text((x, pad_y + y * lh + ascent), ch, font=boldf if bold else book, fill=color)
            x += adv
    img.save(out)
    print(f"wrote {out} ({W}x{H})")


if __name__ == "__main__":
    src, out = sys.argv[1], sys.argv[2]
    with open(src, encoding="utf-8", errors="replace") as f:
        rows = parse(f.read())
    render(rows, out)