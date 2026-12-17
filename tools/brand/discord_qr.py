#!/usr/bin/env python3
"""Draws the "Join our Discord" QR card (the Online menu's Discord screen, fsw/ui/discord_menu.cpp) and writes:

  tools/brand/svg/discord-qr.svg          the source (the WarriorSpy logos embedded)
  tools/brand/png/discord-qr.png          the master, 1144 x 1444
  fsw/ui/assets/discord-qr.png            the picture the game shows (desktop, Android): the master
  fsw/ui/assets/discord-qr-vita.png       the Vita's copy, 512 lines high (still decodes down to about 140 px wide)

Build-time tool only, nothing of it ships: needs rsvg-convert and the segno QR code library (BSD-3-Clause,
https://github.com/heuer/segno), which is not part of the repository. Install it into a scratch folder:

    pip install --target /tmp/segno segno
    PYTHONPATH=/tmp/segno tools/brand/discord_qr.py

The logos come from tools/brand/png (render.py). The two text lines are set in DejaVu Sans by rsvg-convert (the
font must be installed; the PNGs carry the drawn text). Error correction H with a 9 x 9 module hole in the middle
for the badge (well under H's 30 % budget); the three finder patterns are drawn rounded but whole."""
import base64
import subprocess
import sys
from pathlib import Path

try:
    import segno
except ImportError:
    sys.exit('discord_qr.py needs segno: pip install --target <dir> segno, then PYTHONPATH=<dir>')

ROOT = Path(__file__).resolve().parents[2]
HERE = ROOT / 'tools/brand'
URL = 'https://discord.gg/yAqEFXQV2f'
SHOWN = 'discord.gg/yAqEFXQV2f'
VITA_HEIGHT = 512               # the Vita keeps menu pictures of at most 512 texels a side (ui/our_art.cpp)

GOLD = '#fcb904'
DARK = '#11110f'                # the front end's side bar colour (ui::kSideBarColour on screen)
MOD = 24                        # pixels per module
QUIET = 4                       # quiet zone, modules
HOLE = 4                        # the badge hole: the centre module +- 4
TOP = 260                       # the wordmark band


def b64(path):
    return base64.b64encode(path.read_bytes()).decode()


def card():
    q = segno.make(URL, error='h', micro=False)
    m = [list(r) for r in q.matrix]
    n = len(m)
    qsize = (n + 2 * QUIET) * MOD
    w = qsize + 2 * 80
    h = TOP + qsize + 200
    out = [f'<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" width="{w}" '
           f'height="{h}" viewBox="0 0 {w} {h}">',
           f'<rect width="{w}" height="{h}" rx="48" fill="{DARK}"/>',
           f'<rect x="12" y="12" width="{w - 24}" height="{h - 24}" rx="40" fill="none" stroke="{GOLD}" '
           f'stroke-width="8"/>']
    # the WarriorSpy wordmark (1600 x 243)
    wm_w = w - 240
    wm_h = wm_w * 243 / 1600
    out.append(f'<image x="120" y="{(TOP - wm_h) / 2 + 10}" width="{wm_w}" height="{wm_h}" '
               f'xlink:href="data:image/png;base64,{b64(HERE / "png/warriorspy-horizontal.png")}"/>')
    ox, oy = 80, TOP
    out.append(f'<rect x="{ox}" y="{oy}" width="{qsize}" height="{qsize}" rx="28" fill="{GOLD}"/>')
    c = n // 2

    def in_hole(r, k):
        return abs(r - c) <= HOLE and abs(k - c) <= HOLE

    def finder(r, k):
        return (r < 7 and k < 7) or (r < 7 and k >= n - 7) or (r >= n - 7 and k < 7)

    for r in range(n):
        for k in range(n):
            if m[r][k] and not in_hole(r, k) and not finder(r, k):
                x = ox + (k + QUIET) * MOD
                y = oy + (r + QUIET) * MOD
                out.append(f'<rect x="{x + 1}" y="{y + 1}" width="{MOD - 2}" height="{MOD - 2}" rx="5" '
                           f'fill="{DARK}"/>')
    for r0, k0 in [(0, 0), (0, n - 7), (n - 7, 0)]:
        x = ox + (k0 + QUIET) * MOD
        y = oy + (r0 + QUIET) * MOD
        out.append(f'<rect x="{x}" y="{y}" width="{7 * MOD}" height="{7 * MOD}" rx="{1.6 * MOD}" fill="{DARK}"/>')
        out.append(f'<rect x="{x + MOD}" y="{y + MOD}" width="{5 * MOD}" height="{5 * MOD}" rx="{1.1 * MOD}" '
                   f'fill="{GOLD}"/>')
        out.append(f'<rect x="{x + 2 * MOD}" y="{y + 2 * MOD}" width="{3 * MOD}" height="{3 * MOD}" '
                   f'rx="{0.7 * MOD}" fill="{DARK}"/>')
    # the badge in the hole
    hs = (2 * HOLE + 1) * MOD
    hx = ox + (c - HOLE + QUIET) * MOD
    hy = oy + (c - HOLE + QUIET) * MOD
    pad = MOD * 0.4
    out.append(f'<image x="{hx + pad}" y="{hy + pad}" width="{hs - 2 * pad}" height="{hs - 2 * pad}" '
               f'xlink:href="data:image/png;base64,{b64(HERE / "png/warriorspy-badge.png")}"/>')
    ty = TOP + qsize + 95
    out.append(f'<text x="{w / 2}" y="{ty}" text-anchor="middle" font-family="DejaVu Sans" font-weight="bold" '
               f'font-size="64" letter-spacing="6" fill="{GOLD}">JOIN OUR DISCORD</text>')
    out.append(f'<text x="{w / 2}" y="{ty + 70}" text-anchor="middle" font-family="DejaVu Sans" font-size="40" '
               f'fill="#d9d4c3">{SHOWN}</text>')
    out.append('</svg>')
    return '\n'.join(out) + '\n', w, h


def rsvg(svg, out, height=None):
    out.parent.mkdir(parents=True, exist_ok=True)
    size = ['-h', str(height)] if height else []
    subprocess.run(['rsvg-convert', *size, str(svg), '-o', str(out)], check=True)


def main():
    text, w, h = card()
    svg = HERE / 'svg/discord-qr.svg'
    svg.write_text(text)
    rsvg(svg, HERE / 'png/discord-qr.png')
    rsvg(svg, ROOT / 'fsw/ui/assets/discord-qr.png')
    rsvg(svg, ROOT / 'fsw/ui/assets/discord-qr-vita.png', VITA_HEIGHT)
    print(f'discord-qr: {w} x {h}')


if __name__ == '__main__':
    main()
