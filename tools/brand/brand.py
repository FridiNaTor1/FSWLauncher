#!/usr/bin/env python3
"""The port's own branding art as SVG: the app icon (a gold bevelled five-pointed star with a white inner star) and
the WarriorSpy logos (a round yellow badge with a soldier silhouette, the "WARRIORSPY" wordmark and the "POWERED BY
WARRIORSPY" lock-up). Every shape is drawn here as plain polygons / paths (the letters too, no font), so the art has
no third-party parts.

    brand.py svg OUT_DIR       write the SVG sources (tools/brand/svg/ is the committed copy)

render.py turns the SVGs into every PNG / ICO the builds use."""
import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from soldier_paths import SOLDIER, SOLDIER_SMALL  # noqa: E402

YELLOW = '#fcb904'
WHITE = '#ffffff'
INK = '#000000'      # the dark outline around badge and letters
DISC = '#000000'     # the badge's inner disc
DISC_R = 230         # its radius in the 512-unit badge


def pts(points):
    return ' '.join(f'{x:.2f},{y:.2f}' for x, y in points)


def path_of(polys):
    return ' '.join('M' + ' L'.join(f'{x:.2f},{y:.2f}' for x, y in p) + ' Z' for p in polys)


def svg(w, h, body):
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{w:g}" height="{h:g}" viewBox="0 0 {w:g} {h:g}">\n'
            f'{body}</svg>\n')


# --- the star icon ---------------------------------------------------------------------------------------------

def star(cx, cy, r_out, r_in):
    """Ten points, outer tip first (pointing up), clockwise."""
    return [(cx + (r_out if i % 2 == 0 else r_in) * math.sin(i * math.pi / 5),
             cy - (r_out if i % 2 == 0 else r_in) * math.cos(i * math.pi / 5)) for i in range(10)]


def mix(a, b, t):
    a = [int(a[i:i + 2], 16) for i in (1, 3, 5)]
    b = [int(b[i:i + 2], 16) for i in (1, 3, 5)]
    return '#' + ''.join(f'{round(x + (y - x) * t):02x}' for x, y in zip(a, b))


def shade(p, q, cx, cy, dark, mid, light):
    """Colour of the facet on edge p-q: lit from the upper left by its outward normal."""
    nx, ny = q[1] - p[1], p[0] - q[0]
    mx, my = (p[0] + q[0]) / 2 - cx, (p[1] + q[1]) / 2 - cy
    if nx * mx + ny * my < 0:
        nx, ny = -nx, -ny
    n = math.hypot(nx, ny)
    d = (nx * -0.55 + ny * -0.83) / n          # light from the upper left
    return mix(mid, light, d) if d >= 0 else mix(mid, dark, -d)


def icon(small=False):
    """1024 x 1024. small: the 16 / 24 / 32 px master (thicker outlines, bigger inner star, fewer tones)."""
    size = 1024
    r = 500 if small else 470
    cx, cy = 512, 512 + (r - r * math.cos(math.pi / 5)) / 2
    ratio = 0.46 if small else 0.40                # inner / outer radius (0.382 = regular; a bit fuller here)
    outline = 60 if small else 36                  # dark edge, drawn outside the star
    outer = star(cx, cy, r - outline / 2, (r - outline / 2) * ratio)
    frame = 0.60 if small else 0.54                # where the gold bevel meets the inner star
    inner = star(cx, cy, r * frame, r * frame * ratio)
    hole_line = 44 if small else 44                # the dark line around the white star
    white_r = r * frame - hole_line * (1.3 if small else 1.6)
    white = star(cx, cy, white_r, white_r * ratio)
    body = [f'<polygon points="{pts(outer)}" fill="#3a2606" stroke="#3a2606" stroke-width="{outline}" '
            'stroke-linejoin="miter" stroke-miterlimit="10"/>']
    # gold bevel: one facet per star edge between the outer and the inner star
    for i in range(10):
        j = (i + 1) % 10
        quad = [outer[i], outer[j], inner[j], inner[i]]
        colour = shade(outer[i], outer[j], cx, cy, '#a65f00', '#f0a514', '#ffe27a')
        body.append(f'<polygon points="{pts(quad)}" fill="{colour}" stroke="{colour}" stroke-width="1.5" '
                    'stroke-linejoin="round"/>')
    if not small:
        # the light rim along the outer edge (the original's pale bevel lip)
        body.append(f'<polygon points="{pts(outer)}" fill="none" stroke="#fff1bf" stroke-opacity="0.55" '
                    'stroke-width="10" stroke-linejoin="miter" stroke-miterlimit="10"/>')
    body.append(f'<polygon points="{pts(inner)}" fill="#3a2606"/>')
    for i in range(10):
        j = (i + 1) % 10
        tri = [white[i], white[j], (cx, cy)]
        colour = '#ffffff' if small else shade(white[i], white[j], cx, cy, '#cfcfcf', '#f4f4f4', '#ffffff')
        body.append(f'<polygon points="{pts(tri)}" fill="{colour}" stroke="{colour}" stroke-width="1.5" '
                    'stroke-linejoin="round"/>')
    return svg(size, size, '\n'.join(body) + '\n')


# --- the WarriorSpy badge --------------------------------------------------------------------------------------

def soldier(small=False):
    """Yellow parts on the black disc: the owner's reference badge traced into outlines (soldier_paths.py, written
    by badge_trace.py), already in the badge's 512-unit space with the reference's disc on this one. small: the
    version for 64 px and below, the same silhouette without finger lines and the other details that only smear
    there."""
    return f'<path fill="{YELLOW}" fill-rule="evenodd" d="{(SOLDIER_SMALL if small else SOLDIER).strip()}"/>'


def badge(x=0, y=0, d=512, small=False):
    """The badge's SVG group, scaled to diameter d at x, y: a thin dark edge, the yellow ring, the black disc.
    small: the version for 64 px and below (no finger lines)."""
    s = d / 512
    return (f'<g transform="translate({x:g} {y:g}) scale({s:g})">\n'
            f'<circle cx="256" cy="256" r="254" fill="{INK}"/>\n'
            f'<circle cx="256" cy="256" r="246" fill="{YELLOW}"/>\n'
            f'<circle cx="256" cy="256" r="{DISC_R}" fill="{DISC}"/>\n'
            f'<clipPath id="disc"><circle cx="256" cy="256" r="{DISC_R - 2}"/></clipPath>\n'
            f'<g clip-path="url(#disc)">\n{soldier(small)}\n</g>\n</g>\n')


# --- the letters -----------------------------------------------------------------------------------------------
# Own squared letterforms on a 100-unit cap height: stems 28, bars 22, chamfered corners. A glyph is (advance, list
# of polygons); polygons that overlap merge, holes are separate polygons listed under 'holes'.

T, B, C = 28, 22, 16
H = 100


def glyphs():
    g = {}
    g['I'] = (T, [[(0, 0), (T, 0), (T, H), (0, H)]], [])
    w = 86
    g['O'] = (w, [[(C, 0), (w - C, 0), (w, C), (w, H - C), (w - C, H), (C, H), (0, H - C), (0, C)]],
              [[(T, B), (w - T, B), (w - T, H - B), (T, H - B)]])
    w, bowl = 82, 60
    p_outer = [(0, 0), (w - C, 0), (w, C), (w, bowl - C), (w - C, bowl), (T, bowl), (T, H), (0, H)]
    g['P'] = (w, [p_outer], [[(T, B), (w - T, B), (w - T, bowl - B), (T, bowl - B)]])
    w, bowl = 86, 58
    r_outer = [(0, 0), (w - 4 - C, 0), (w - 4, C), (w - 4, bowl - C), (w - 4 - C, bowl), (T, bowl), (T, H), (0, H)]
    leg = [(w - 4 - T - 14, bowl - 12), (w - 4 - 8, bowl - 12), (w, H), (w - T - 4, H)]
    g['R'] = (w, [r_outer, leg], [[(T, B), (w - 4 - T, B), (w - 4 - T, bowl - B), (T, bowl - B)]])
    w, k = 94, 30
    g['A'] = (w, [[(0, H), (0, k), (k, 0), (w - k, 0), (w, k), (w, H), (w - T, H), (w - T, 68), (T, 68), (T, H)]],
              [[(T + 8, B), (w - T - 8, B), (w - T, B + 8), (w - T, 68 - B), (T, 68 - B), (T, B + 8)]])
    w = 84
    m0, m1 = 39, 61
    g['S'] = (w, [[(C, 0), (w, 0), (w, B), (T, B), (T, m0), (w - C, m0), (w, m0 + C), (w, H - C), (w - C, H),
                   (0, H), (0, H - B), (w - T, H - B), (w - T, m1), (C, m1), (0, m1 - C), (0, C)]], [])
    w = 126
    g['W'] = (w, [[(0, 0), (T, 0), (40, 64), (52, 20), (74, 20), (86, 64), (98, 0), (w, 0), (106, H), (80, H),
                   (63, 46), (46, H), (20, H)]], [])
    w = 98
    g['Y'] = (w, [[(0, 0), (30, 0), (49, 34), (68, 0), (w, 0), (63, 58), (63, H), (35, H), (35, 58)]], [])
    w = 80
    g['E'] = (w, [[(0, 0), (w, 0), (w, B), (T, B), (T, m0), (w - 10, m0), (w - 10, m1), (T, m1), (T, H - B),
                   (w, H - B), (w, H), (0, H)]], [])
    w = 86
    g['B'] = (w, [[(0, 0), (w - C, 0), (w, C), (w, 42), (w - 8, 50), (w, 58), (w, H - C), (w - C, H), (0, H)]],
              [[(T, B), (w - T, B), (w - T, m0), (T, m0)], [(T, m1), (w - T, m1), (w - T, H - B), (T, H - B)]])
    w, k = 88, 26
    g['D'] = (w, [[(0, 0), (w - k, 0), (w, k), (w, H - k), (w - k, H), (0, H)]],
              [[(T, B), (w - T - 10, B), (w - T, B + 10), (w - T, H - B - 10), (w - T - 10, H - B), (T, H - B)]])
    return g


GAP = 13        # letter spacing
SPACE = 40


def word(text, x, y, scale, fill, skew=-10):
    """Letter polygons (fill layer, hole layer) for one run of text, the baseline's top-left at x, y."""
    g = glyphs()
    solids, holes = [], []
    pen = 0.0
    sk = math.tan(math.radians(skew))
    for ch in text:
        if ch == ' ':
            pen += SPACE
            continue
        adv, polys, hs = g[ch]
        place = lambda p: [(x + (pen + px - (py - H) * sk) * scale, y + py * scale) for px, py in p]
        solids += [place(p) for p in polys]
        holes += [place(p) for p in hs]
        pen += adv + GAP
    return {'fill': fill, 'solids': solids, 'holes': holes, 'width': (pen - GAP) * scale}


def width_of(text, scale):
    return word(text, 0, 0, scale, WHITE)['width']


def letters(runs, outline):
    """Draws runs: first every outline (dark, merged), then the fills, then the counters in dark."""
    out = []
    for r in runs:
        o = r.get('outline', outline)
        out.append(f'<path d="{path_of(r["solids"])}" fill="{INK}" stroke="{INK}" stroke-width="{o * 2:g}" '
                   'stroke-linejoin="round"/>')
    for r in runs:
        out.append(f'<path d="{path_of(r["solids"])}" fill="{r["fill"]}"/>')
        if r['holes']:
            out.append(f'<path d="{path_of(r["holes"])}" fill="{INK}"/>')
    return '\n'.join(out) + '\n'


def wordmark_runs(x, y, scale):
    a = word('WARRIOR', x, y, scale, YELLOW)
    b = word('SPY', x + a['width'] + GAP * scale, y, scale, WHITE)
    return [a, b], a['width'] + GAP * scale + b['width']


# --- lock-ups --------------------------------------------------------------------------------------------------

PAD = 16


def logo_badge(small=False):
    return svg(512 + 2 * PAD, 512 + 2 * PAD, badge(PAD, PAD, 512, small))


def logo_stacked():
    scale = 1.0
    runs, w = wordmark_runs(0, 0, scale)
    outline = 9
    width = w + 2 * (outline + PAD) + 20
    d = w * 0.52
    top = PAD
    text_y = top + d - 6
    x0 = (width - w) / 2 + 8
    runs, _ = wordmark_runs(x0, text_y, scale)
    height = text_y + H * scale + outline + PAD
    return svg(round(width), round(height), badge((width - d) / 2, top, d) + letters(runs, outline))


def logo_horizontal():
    scale = 1.0
    outline = 9
    d = 150
    gap = 24
    runs, w = wordmark_runs(0, 0, scale)
    width = PAD + d + gap + w + outline + PAD + 14
    height = PAD * 2 + d
    runs, _ = wordmark_runs(PAD + d + gap + 14, PAD + (d - H) / 2, scale)
    return svg(round(width), round(height), badge(PAD, PAD, d) + letters(runs, outline))


def logo_powered():
    scale = 1.0
    outline = 9
    small = 0.42
    gap_y = 14
    runs, w = wordmark_runs(0, 0, scale)
    block = H * small + gap_y + H
    d = block + 2 * outline + 12
    gap = 22
    x = PAD + d + gap + 10
    top = PAD + (d - block) / 2
    pw = word('POWERED BY', x, top, small, WHITE)
    pw['outline'] = outline * 0.6
    runs, _ = wordmark_runs(x, top + H * small + gap_y, scale)
    width = x + w + outline + PAD
    height = PAD * 2 + d
    return svg(round(width), round(height), badge(PAD, PAD, d) + letters([pw] + runs, outline))


OLIVE = '#1d2a20'    # plain background of the app-icon tiles and the fallback LiveArea pictures


def place(art, x, y, w):
    """Nests one of the SVGs above at x, y, scaled to width w."""
    head, rest = art.split('>', 1)
    vw, vh = (float(v) for v in head.split('viewBox="0 0 ')[1].split('"')[0].split())
    return (f'<svg x="{x:g}" y="{y:g}" width="{w:g}" height="{w * vh / vw:g}" viewBox="0 0 {vw:g} {vh:g}">'
            + rest.rsplit('</svg>', 1)[0] + '</svg>\n')


def height_for(art, w):
    vw, vh = (float(v) for v in art.split('viewBox="0 0 ')[1].split('"')[0].split())
    return w * vh / vw


def icon_tile():
    """The star on the plain square (Vita bubble, Android legacy icon; the system masks the corners)."""
    return svg(1024, 1024, f'<rect width="1024" height="1024" fill="{OLIVE}"/>\n' + place(icon(False), 92, 92, 840))


def icon_foreground():
    """Android adaptive-icon foreground: 108 dp canvas, the star inside the 66 dp safe circle."""
    return svg(108, 108, place(icon(False), 21, 21, 66))


def livearea_own(w, h):
    """Fallback LiveArea picture: star and the Powered by lock-up on the plain background."""
    lock = logo_powered()
    lw = w * 0.62
    lh = height_for(lock, lw)
    star_w = (h - lh) * 0.78
    top = (h - star_w - lh) / 2
    return svg(w, h, f'<rect width="{w}" height="{h}" fill="{OLIVE}"/>\n' +
               place(icon(w < 400), (w - star_w) / 2, top, star_w) + place(lock, (w - lw) / 2, top + star_w, lw))


SOURCES = {
    'icon.svg': lambda: icon(False),
    'icon-small.svg': lambda: icon(True),
    'warriorspy-badge.svg': logo_badge,
    'warriorspy-badge-small.svg': lambda: logo_badge(True),
    'warriorspy-stacked.svg': logo_stacked,
    'warriorspy-horizontal.svg': logo_horizontal,
    'warriorspy-poweredby.svg': logo_powered,
    'icon-tile.svg': icon_tile,
    'icon-foreground.svg': icon_foreground,
    'livearea-bg-own.svg': lambda: livearea_own(840, 500),
    'livearea-startup-own.svg': lambda: livearea_own(280, 158),
}


def main():
    if len(sys.argv) != 3 or sys.argv[1] != 'svg':
        raise SystemExit(__doc__)
    out = Path(sys.argv[2])
    out.mkdir(parents=True, exist_ok=True)
    for name, make in SOURCES.items():
        (out / name).write_text(make())


if __name__ == '__main__':
    main()
