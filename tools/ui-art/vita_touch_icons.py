#!/usr/bin/env python3
"""The Vita's touch icons (notes/VITA.md "Touch controls"): the Android touch controls' GPS and REPORT icons
(touch_icons.py, the same shapes: this script imports them, it draws none of its own) in a small atlas sized for the
handheld's 960 x 544 screen, so the GPU does not shrink the 160-pixel cells by three at run time.

    vita_touch_icons.py <atlas.png>     (fsw/ui/assets/vita-touch-icons.png)

Cells of 64 pixels in one row:
    0 GPS, 1 REPORT, 2 rim, 3 disc: white with the dark outline, tinted at run time with the HUD's D-pad colour like
      on Android (ui/vita_touch.cpp)
    4 GPS, 5 REPORT: the whole button (disc, rim, icon) in that colour already (s_RINameColor 226 138 12), for the
      button prompts (ui_kbm.cpp vitaMaterial), which draw their glyphs untinted
Each cell is touch_icons.py's 160-pixel cell averaged down by area (2.5 x 2.5 source pixels per pixel)."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import touch_icons as ti  # noqa: E402

CELL = 64
NAMES = ['gps', 'report', 'rim', 'disc']


def shrink(px):
    """touch_icons.CELL^2 RGBA -> CELL^2 by area (premultiplied)"""
    src, k = ti.CELL, ti.CELL / CELL
    out = []
    for y in range(CELL):
        for x in range(CELL):
            acc = [0.0] * 4
            total = 0.0
            y0, y1, x0, x1 = y * k, (y + 1) * k, x * k, (x + 1) * k
            for sy in range(int(y0), min(src, int(y1 + 0.999))):
                wy = min(y1, sy + 1) - max(y0, sy)
                for sx in range(int(x0), min(src, int(x1 + 0.999))):
                    w = wy * (min(x1, sx + 1) - max(x0, sx))
                    r, g, b, a = px[sy * src + sx]
                    a = a / 255.0 * w
                    acc[0] += r * a
                    acc[1] += g * a
                    acc[2] += b * a
                    acc[3] += a
                    total += w
            a = acc[3]
            out.append((round(acc[0] / a), round(acc[1] / a), round(acc[2] / a), round(255 * a / total)) if a > 0
                       else (0, 0, 0, 0))
    return out


def over(dst, src, tint, alpha=1.0):
    """src (white glyph / dark outline) tinted (multiply) over dst, both CELL^2 RGBA"""
    out = []
    for (dr, dg, db, da), (sr, sg, sb, sa) in zip(dst, src):
        a = sa / 255.0 * alpha
        c = (sr * tint[0] / 255, sg * tint[1] / 255, sb * tint[2] / 255)
        oa = a + da / 255.0 * (1 - a)
        if oa <= 0:
            out.append((0, 0, 0, 0))
            continue
        mix = [(c[i] * a + (dr, dg, db)[i] * da / 255.0 * (1 - a)) / oa for i in range(3)]
        out.append((round(mix[0]), round(mix[1]), round(mix[2]), round(oa * 255)))
    return out


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    cells = {name: shrink(ti.render_icon(ti.icon(name), ti.OUTLINE)) for name in NAMES}
    # the prompt cells: the HUD button as ui/vita_touch.cpp draws it unpressed (disc 0x78 dark, rim and icon yellow)
    empty = [(0, 0, 0, 0)] * (CELL * CELL)
    dark = (0, 0, 0)
    prompts = []
    for name in ('gps', 'report'):
        p = over(empty, cells['disc'], dark, 0x78 / 255)
        p = over(p, cells['rim'], ti.YELLOW)
        prompts.append(over(p, cells[name], ti.YELLOW))
    row = [cells[n] for n in NAMES] + prompts
    w, h = CELL * len(row), CELL
    atlas = [(0, 0, 0, 0)] * (w * h)
    for i, px in enumerate(row):
        for y in range(CELL):
            atlas[y * w + i * CELL:y * w + (i + 1) * CELL] = px[y * CELL:(y + 1) * CELL]
    ti.write_png(sys.argv[1], w, h, atlas)


if __name__ == '__main__':
    main()
