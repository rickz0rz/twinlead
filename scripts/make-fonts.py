#!/usr/bin/env python3
"""Makes the fonts of the desktop builds from Noto Sans.

Borealis has the fonts of the Switch for its desktop builds. They belong to Nintendo, so the
releases of the app cannot contain them. This script makes two fonts that replace them:

- TwinleadSans-Regular.ttf: Noto Sans Regular with the vertical metrics of the Switch font.
  Thus the text has the same line height as on the Switch, and the layouts stay the same.
- TwinleadButtons.ttf: the button icons of the hints. The icons use the code points of the
  Switch icon font, so the text and Borealis need no changes. The labels are the labels of the
  Steam Deck: L1, R1, L2, R2, the View button for - and the Menu button for +. From U+EE00,
  the font also has the keyboard keys, for the hints when the last input was a keyboard.

Both fonts are under the SIL Open Font License 1.1, because they come from Noto Sans.

Usage: scripts/make-fonts.py <output folder>
Needs: pip install fonttools skia-pathops
"""

import hashlib
import math
import sys
import urllib.request
from pathlib import Path

import pathops
from fontTools.fontBuilder import FontBuilder
from fontTools.pens.cu2quPen import Cu2QuPen
from fontTools.pens.transformPen import TransformPen
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.ttLib import TTFont

NOTO_URL = "https://github.com/notofonts/notofonts.github.io/raw/{commit}/fonts/NotoSans/hinted/ttf/{name}.ttf"
NOTO_COMMIT = "265bd13935d6ceead9fd47043e435612dccb7efa"
NOTO_SHA256 = {
    "NotoSans-Regular": "478c558ea716033cd60c03438f628dfa75694dcf6b5f6d505a2f05fd2b4f3823",
    "NotoSans-Bold": "1df075a380fc7cb898acf64c1f7b3b4dd780de3caa860178bf929de35817a913",
}

# The metrics of the Switch font and its icon font: 1024 units, ascent 901, descent -123.
EM = 1024
ASCENT = 901
DESCENT = -123

# The icons fill the same box as the Switch icons: x 24 to 1000, y -98 to 877.
CX, CY, R = 512, 390, 488


def download(name, folder):
    path = folder / f"{name}.ttf"
    if not path.exists():
        url = NOTO_URL.format(commit=NOTO_COMMIT, name=name)
        print(f"Download {url}")
        urllib.request.urlretrieve(url, path)
    if hashlib.sha256(path.read_bytes()).hexdigest() != NOTO_SHA256[name]:
        path.unlink()
        raise SystemExit(f"The checksum of {name}.ttf is not correct.")
    return path


# Shapes. Each function returns a pathops.Path.

def circle(cx, cy, r):
    k = 0.5522847498 * r
    p = pathops.Path()
    p.moveTo(cx + r, cy)
    p.cubicTo(cx + r, cy + k, cx + k, cy + r, cx, cy + r)
    p.cubicTo(cx - k, cy + r, cx - r, cy + k, cx - r, cy)
    p.cubicTo(cx - r, cy - k, cx - k, cy - r, cx, cy - r)
    p.cubicTo(cx + k, cy - r, cx + r, cy - k, cx + r, cy)
    p.close()
    return p


def rect(x0, y0, x1, y1, radius=0):
    p = pathops.Path()
    if radius <= 0:
        p.moveTo(x0, y0)
        p.lineTo(x1, y0)
        p.lineTo(x1, y1)
        p.lineTo(x0, y1)
        p.close()
        return p
    r = radius
    k = 0.5522847498 * r
    p.moveTo(x0 + r, y0)
    p.lineTo(x1 - r, y0)
    p.cubicTo(x1 - r + k, y0, x1, y0 + r - k, x1, y0 + r)
    p.lineTo(x1, y1 - r)
    p.cubicTo(x1, y1 - r + k, x1 - r + k, y1, x1 - r, y1)
    p.lineTo(x0 + r, y1)
    p.cubicTo(x0 + r - k, y1, x0, y1 - r + k, x0, y1 - r)
    p.lineTo(x0, y0 + r)
    p.cubicTo(x0, y0 + r - k, x0 + r - k, y0, x0 + r, y0)
    p.close()
    return p


def polygon(points):
    p = pathops.Path()
    p.moveTo(*points[0])
    for point in points[1:]:
        p.lineTo(*point)
    p.close()
    return p


def union(*paths):
    result = pathops.Path()
    for path in paths:
        result = pathops.op(result, path, pathops.PathOp.UNION)
    return result


def minus(a, b):
    return pathops.op(a, b, pathops.PathOp.DIFFERENCE)


def text(font, string, cx, cy, height):
    """The outline of string in font, with the cap height `height`, centered on (cx, cy)."""
    glyphs = font.getGlyphSet()
    cmap = font.getBestCmap()
    scale = height / font["OS/2"].sCapHeight
    width = sum(font["hmtx"][cmap[ord(c)]][0] for c in string) * scale
    # Remove the side bearings at the two ends, so that the ink is in the center.
    first = font["glyf"][cmap[ord(string[0])]]
    last_name = cmap[ord(string[-1])]
    last = font["glyf"][last_name]
    lsb = first.xMin * scale
    rsb = (font["hmtx"][last_name][0] - last.xMax) * scale
    x = cx - (width - lsb - rsb) / 2 - lsb
    y = cy - height / 2
    result = pathops.Path()
    for c in string:
        name = cmap[ord(c)]
        path = pathops.Path()
        glyphs[name].draw(TransformPen(path.getPen(), (scale, 0, 0, scale, x, y)))
        result = union(result, path)
        x += font["hmtx"][name][0] * scale
    return result


def make_icons(bold):
    letter_height = 0.92 * R
    icons = {}

    # Face buttons: a circle with the letter cut out.
    for code, letter in ((0xE0E0, "A"), (0xE0E1, "B"), (0xE0E2, "X"), (0xE0E3, "Y")):
        icons[code] = minus(circle(CX, CY, R), text(bold, letter, CX, CY, letter_height))

    # Shoulder buttons and triggers: a rounded box with the label cut out.
    box = rect(CX - R, CY - 0.7 * R, CX + R, CY + 0.7 * R, 0.3 * R)
    for code, label in ((0xE0E4, "L1"), (0xE0E5, "R1"), (0xE0E6, "L2"), (0xE0E7, "R2")):
        icons[code] = minus(box, text(bold, label, CX, CY, 0.72 * R))

    # Sticks: a circle with the label cut out.
    for code, label in ((0xE104, "L3"), (0xE105, "R3")):
        icons[code] = minus(circle(CX, CY, R), text(bold, label, CX, CY, 0.7 * R))

    # D-pad: a cross with a thick border. The arm of the direction is full.
    arm = 0.36 * R
    border = 0.13 * R
    cross = union(rect(CX - R, CY - arm, CX + R, CY + arm, 0.08 * R),
                  rect(CX - arm, CY - R, CX + arm, CY + R, 0.08 * R))
    inner = union(rect(CX - R + border, CY - arm + border, CX + R - border, CY + arm - border),
                  rect(CX - arm + border, CY - R + border, CX + arm - border, CY + R - border))
    arms = {
        0xE0EB: rect(CX - arm, CY + arm, CX + arm, CY + R),  # up
        0xE0EC: rect(CX - arm, CY - R, CX + arm, CY - arm),  # down
        0xE0ED: rect(CX - R, CY - arm, CX - arm, CY + arm),  # left
        0xE0EE: rect(CX + arm, CY - arm, CX + R, CY + arm),  # right
    }
    for code, full in arms.items():
        icons[code] = minus(cross, minus(inner, full))

    # Menu button (+): a circle with three lines cut out.
    lines = pathops.Path()
    bar_w, bar_h, gap = 0.95 * R, 0.13 * R, 0.30 * R
    for i in (-1, 0, 1):
        y = CY + i * gap
        lines = union(lines, rect(CX - bar_w / 2, y - bar_h / 2, CX + bar_w / 2, y + bar_h / 2, bar_h / 2))
    icons[0xE0EF] = minus(circle(CX, CY, R), lines)

    # View button (-): a circle with two overlapping squares cut out. The front square hides
    # a part of the back square.
    size, line, shift = 0.62 * R, 0.12 * R, 0.17 * R

    def square_ring(x, y):
        outer = rect(x - size / 2, y - size / 2, x + size / 2, y + size / 2, 0.08 * R)
        inner = rect(x - size / 2 + line, y - size / 2 + line, x + size / 2 - line, y + size / 2 - line)
        return outer, minus(outer, inner)

    back_outer, back_ring = square_ring(CX + shift, CY + shift)
    front_outer, front_ring = square_ring(CX - shift, CY - shift)
    squares = union(minus(back_ring, front_outer), front_ring)
    icons[0xE0F0] = minus(circle(CX, CY, R), squares)

    # The icon for a button that has no icon: a circle with a question mark cut out.
    icons[0xE152] = minus(circle(CX, CY, R), text(bold, "?", CX, CY, letter_height))
    return icons


# The keyboard keys of the hints, from U+EE00. The Switch fonts and Material Icons have no
# glyphs there. The order
# is the same as in app/src/ui/keys.cpp.
KEYS = ["Enter", "Esc", "X", "Y", "L", "R", "Q", "E", "+", "-", "up", "down", "left", "right", "F"]
KEY_FIRST = 0xEE00


def make_keys(bold):
    """Key caps: a rounded box with the key name cut out. A long name makes a wide box."""
    icons = {}
    advances = {}
    half = 0.78 * R
    word_height = 0.62 * R
    for index, name in enumerate(KEYS):
        code = KEY_FIRST + index
        if name in ("up", "down", "left", "right"):
            label = arrow(name)
            width = 2 * half
        else:
            height = word_height if len(name) > 1 else 0.8 * R
            # The + and - glyphs are smaller than the letters, so make them larger.
            if name in ("+", "-"):
                height = 1.1 * R
            # Draw - as the minus sign, which is as wide as +.
            name = "\u2212" if name == "-" else name
            label = text(bold, name, 0, 0, height)
            x0, _, x1, _ = label.bounds
            width = max(2 * half, x1 - x0 + 0.9 * R)
            # Move the label to the center of the box.
            label = text(bold, name, width / 2 + 0.06 * R, CY, height)
        box = rect(0.06 * R, CY - half, width + 0.06 * R, CY + half, 0.3 * R)
        if name in ("up", "down", "left", "right"):
            label = translate(label, width / 2 + 0.06 * R, CY)
        icons[code] = minus(box, label)
        advances[code] = round(width + 0.12 * R)
    return icons, advances


def arrow(direction):
    """A triangle that points in the direction, with its center on (0, 0)."""
    s = 0.36 * R
    points = {
        "up": [(-s, -0.6 * s), (s, -0.6 * s), (0, 0.8 * s)],
        "down": [(-s, 0.6 * s), (s, 0.6 * s), (0, -0.8 * s)],
        "left": [(0.6 * s, -s), (0.6 * s, s), (-0.8 * s, 0)],
        "right": [(-0.6 * s, -s), (-0.6 * s, s), (0.8 * s, 0)],
    }
    return polygon(points[direction])


def translate(path, dx, dy):
    result = pathops.Path()
    path.draw(TransformPen(result.getPen(), (1, 0, 0, 1, dx, dy)))
    return result


def build_icon_font(icons, path, advances=None):
    advances = advances or {}
    names = [".notdef"] + [f"uni{code:04X}" for code in sorted(icons)]
    glyphs = {".notdef": TTGlyphPen(None).glyph()}
    metrics = {".notdef": (EM, 0)}
    for code, shape in icons.items():
        name = f"uni{code:04X}"
        pen = TTGlyphPen(None)
        shape.draw(Cu2QuPen(pen, max_err=1.0, reverse_direction=True))
        glyphs[name] = pen.glyph()
        metrics[name] = (EM, 0)

    fb = FontBuilder(EM, isTTF=True)
    fb.setupGlyphOrder(names)
    fb.setupCharacterMap({code: f"uni{code:04X}" for code in icons})
    fb.setupGlyf(glyphs)
    for name in names:
        glyph = glyphs[name]
        glyph.recalcBounds(fb.font["glyf"])
        code = int(name[3:], 16) if name.startswith("uni") else None
        metrics[name] = (advances.get(code, EM), getattr(glyph, "xMin", 0))
    fb.setupHorizontalMetrics(metrics)
    fb.setupHorizontalHeader(ascent=ASCENT, descent=DESCENT)
    fb.setupNameTable({
        "familyName": "Twinlead Buttons",
        "styleName": "Regular",
        "copyright": "Copyright 2022 The Noto Project Authors (https://github.com/notofonts/latin-greek-cyrillic)",
        "licenseDescription": "This Font Software is licensed under the SIL Open Font License, Version 1.1.",
        "licenseInfoURL": "https://openfontlicense.org",
    })
    fb.setupOS2(sTypoAscender=ASCENT, sTypoDescender=DESCENT, sTypoLineGap=0,
                usWinAscent=ASCENT, usWinDescent=-DESCENT)
    fb.setupPost()
    fb.save(path)


def build_text_font(regular, path):
    """Noto Sans Regular with the line height of the Switch font, and a new name."""
    font = regular
    em = font["head"].unitsPerEm
    ascent = round(ASCENT * em / EM)
    descent = round(DESCENT * em / EM)
    font["hhea"].ascent = ascent
    font["hhea"].descent = descent
    font["hhea"].lineGap = 0
    os2 = font["OS/2"]
    os2.sTypoAscender = ascent
    os2.sTypoDescender = descent
    os2.sTypoLineGap = 0
    names = font["name"]
    for record in list(names.names):
        if record.nameID in (1, 3, 4, 6, 16, 17):
            names.removeNames(nameID=record.nameID)
    names.setName("Twinlead Sans", 1, 3, 1, 0x409)
    names.setName("Twinlead Sans Regular", 4, 3, 1, 0x409)
    names.setName("TwinleadSans-Regular", 6, 3, 1, 0x409)
    names.setName("Twinlead Sans Regular; based on Noto Sans", 3, 3, 1, 0x409)
    font.save(path)


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 1
    output = Path(sys.argv[1])
    output.mkdir(parents=True, exist_ok=True)
    cache = output / ".noto"
    cache.mkdir(exist_ok=True)
    regular = TTFont(download("NotoSans-Regular", cache))
    bold = TTFont(download("NotoSans-Bold", cache))
    icons = make_icons(bold)
    keys, advances = make_keys(bold)
    icons.update(keys)
    build_icon_font(icons, output / "TwinleadButtons.ttf", advances)
    build_text_font(regular, output / "TwinleadSans-Regular.ttf")
    print(f"Fonts: {output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
