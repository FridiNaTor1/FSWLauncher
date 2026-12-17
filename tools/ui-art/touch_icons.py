#!/usr/bin/env python3
"""Draws the Android touch controls' icons (notes/TOUCH.md (d)): simple flat glyphs, white with a dark outline, in one
atlas of 160-pixel cells. The game tints them at run time with the HUD's D-pad colour (ui.ini RINameColor, 226 138 12),
so they match the D-pad exactly. Shapes are made here from scratch (signed distances); no game file and no console
button symbol is used.

    touch_icons.py <atlas.png>                 the atlas (fsw/ui/assets/touch-icons.png)
    touch_icons.py <atlas.png> <sheet.png>     also a labelled contact sheet, tinted, on a dark background

Combined press / hold icons put the press action top-left, a slash, and the hold action bottom-right.
Pure Python (no imaging library)."""
import math
import struct
import sys
import zlib

CELL = 160
COLS = 8
SS = 4
OUTLINE = 5.0           # dark rim around every glyph (pixels)
YELLOW = (226, 138, 12)  # s_RINameColor (ui.ini [RoleIndicators] RINameColor), the D-pad's colour

# The atlas order: the game's touch_ui.cpp uses the same indices (TouchIcon).
NAMES = ['move', 'go_bound', 'aim', 'specials', 'fire_suppress', 'fire', 'stop_cover', 'back',
         'team', 'face', 'facing', 'zoom', 'soldier', 'gps', 'report', 'pause',
         'throw', 'page', 'help', 'recon', 'rim', 'disc', 'stick']


def write_png(path, w, h, pixels):
    rows = b''.join(b'\0' + bytes(c for p in pixels[y * w:(y + 1) * w] for c in p) for y in range(h))

    def chunk(tag, data):
        return struct.pack('>I', len(data)) + tag + data + struct.pack('>I', zlib.crc32(tag + data) & 0xffffffff)
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0)) +
                chunk(b'IDAT', zlib.compress(rows, 9)) + chunk(b'IEND', b''))


# ---- signed distance primitives (< 0 inside); each returns (fn, bbox) ----
def circle(cx, cy, r):
    return (lambda x, y: math.hypot(x - cx, y - cy) - r), (cx - r, cy - r, cx + r, cy + r)


def ring(cx, cy, r, w):
    return (lambda x, y: abs(math.hypot(x - cx, y - cy) - r) - w / 2), (cx - r - w, cy - r - w, cx + r + w, cy + r + w)


def seg_d(x, y, ax, ay, bx, by):
    dx, dy = bx - ax, by - ay
    t = max(0.0, min(1.0, ((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy or 1)))
    return math.hypot(x - ax - t * dx, y - ay - t * dy)


def line(ax, ay, bx, by, w):
    return (lambda x, y: seg_d(x, y, ax, ay, bx, by) - w / 2), (min(ax, bx) - w, min(ay, by) - w,
                                                                 max(ax, bx) + w, max(ay, by) + w)


def box(x0, y0, x1, y1, r=0.0):
    cx, cy, hx, hy = (x0 + x1) / 2, (y0 + y1) / 2, (x1 - x0) / 2 - r, (y1 - y0) / 2 - r

    def f(x, y):
        dx, dy = abs(x - cx) - hx, abs(y - cy) - hy
        return math.hypot(max(dx, 0), max(dy, 0)) + min(max(dx, dy), 0) - r
    return f, (x0, y0, x1, y1)


def poly(pts):
    def f(x, y):
        inside = False
        d = 1e9
        j = len(pts) - 1
        for i in range(len(pts)):
            (xi, yi), (xj, yj) = pts[i], pts[j]
            if (yi > y) != (yj > y) and x < (xj - xi) * (y - yi) / (yj - yi) + xi:
                inside = not inside
            d = min(d, seg_d(x, y, xi, yi, xj, yj))
            j = i
        return -d if inside else d
    xs, ys = [p[0] for p in pts], [p[1] for p in pts]
    return f, (min(xs), min(ys), max(xs), max(ys))


def arc(cx, cy, r, a0, a1, w):
    """an arc from angle a0 to a1 (degrees, y down: 0 right, 90 down)"""
    def f(x, y):
        a = math.degrees(math.atan2(y - cy, x - cx))
        lo, hi = min(a0, a1), max(a0, a1)
        for k in (-360, 0, 360):
            if lo <= a + k <= hi:
                return abs(math.hypot(x - cx, y - cy) - r) - w / 2
        e = [(cx + r * math.cos(math.radians(t)), cy + r * math.sin(math.radians(t))) for t in (a0, a1)]
        return min(math.hypot(x - px, y - py) for px, py in e) - w / 2
    return f, (cx - r - w, cy - r - w, cx + r + w, cy + r + w)


def cut(shape, hole):
    """shape minus hole"""
    (f, b), (g, _) = shape, hole
    return (lambda x, y: max(f(x, y), -g(x, y))), b


# ---- a stroke font on a 4 x 6 grid (capitals, digits, '?', '/') ----
FONT = {
    'A': [(0, 6, 0, 1.5), (0, 1.5, 2, 0), (2, 0, 4, 1.5), (4, 1.5, 4, 6), (0, 3.5, 4, 3.5)],
    'B': [(0, 0, 0, 6), (0, 0, 3, 0), (3, 0, 4, 1), (4, 1, 4, 2), (4, 2, 3, 3), (0, 3, 3, 3), (3, 3, 4, 4),
          (4, 4, 4, 5), (4, 5, 3, 6), (3, 6, 0, 6)],
    'C': [(4, 0.5, 3, 0), (3, 0, 1, 0), (1, 0, 0, 1), (0, 1, 0, 5), (0, 5, 1, 6), (1, 6, 3, 6), (3, 6, 4, 5.5)],
    'D': [(0, 0, 0, 6), (0, 0, 2.5, 0), (2.5, 0, 4, 1.5), (4, 1.5, 4, 4.5), (4, 4.5, 2.5, 6), (2.5, 6, 0, 6)],
    'E': [(4, 0, 0, 0), (0, 0, 0, 6), (0, 6, 4, 6), (0, 3, 3, 3)],
    'F': [(4, 0, 0, 0), (0, 0, 0, 6), (0, 3, 3, 3)],
    'G': [(4, 0.5, 3, 0), (3, 0, 1, 0), (1, 0, 0, 1), (0, 1, 0, 5), (0, 5, 1, 6), (1, 6, 3, 6), (3, 6, 4, 5),
          (4, 5, 4, 3.5), (4, 3.5, 2.2, 3.5)],
    'H': [(0, 0, 0, 6), (4, 0, 4, 6), (0, 3, 4, 3)],
    'I': [(1, 0, 3, 0), (2, 0, 2, 6), (1, 6, 3, 6)],
    'J': [(4, 0, 4, 5), (4, 5, 3, 6), (3, 6, 1, 6), (1, 6, 0, 5)],
    'K': [(0, 0, 0, 6), (4, 0, 0, 3.5), (1.3, 2.7, 4, 6)],
    'L': [(0, 0, 0, 6), (0, 6, 4, 6)],
    'M': [(0, 6, 0, 0), (0, 0, 2, 3), (2, 3, 4, 0), (4, 0, 4, 6)],
    'N': [(0, 6, 0, 0), (0, 0, 4, 6), (4, 6, 4, 0)],
    'O': [(1, 0, 3, 0), (3, 0, 4, 1), (4, 1, 4, 5), (4, 5, 3, 6), (3, 6, 1, 6), (1, 6, 0, 5), (0, 5, 0, 1),
          (0, 1, 1, 0)],
    'P': [(0, 6, 0, 0), (0, 0, 3, 0), (3, 0, 4, 1), (4, 1, 4, 2), (4, 2, 3, 3), (3, 3, 0, 3)],
    'R': [(0, 6, 0, 0), (0, 0, 3, 0), (3, 0, 4, 1), (4, 1, 4, 2), (4, 2, 3, 3), (3, 3, 0, 3), (2, 3, 4, 6)],
    'S': [(4, 0.5, 3, 0), (3, 0, 1, 0), (1, 0, 0, 1), (0, 1, 0, 2), (0, 2, 1, 3), (1, 3, 3, 3), (3, 3, 4, 4),
          (4, 4, 4, 5), (4, 5, 3, 6), (3, 6, 1, 6), (1, 6, 0, 5.5)],
    'T': [(0, 0, 4, 0), (2, 0, 2, 6)],
    'U': [(0, 0, 0, 5), (0, 5, 1, 6), (1, 6, 3, 6), (3, 6, 4, 5), (4, 5, 4, 0)],
    'V': [(0, 0, 2, 6), (2, 6, 4, 0)],
    'W': [(0, 0, 1, 6), (1, 6, 2, 3), (2, 3, 3, 6), (3, 6, 4, 0)],
    'Y': [(0, 0, 2, 3), (4, 0, 2, 3), (2, 3, 2, 6)],
    'Q': [(1, 0, 3, 0), (3, 0, 4, 1), (4, 1, 4, 5), (4, 5, 3, 6), (3, 6, 1, 6), (1, 6, 0, 5), (0, 5, 0, 1),
          (0, 1, 1, 0), (2.5, 4.5, 4, 6)],
    'X': [(0, 0, 4, 6), (4, 0, 0, 6)],
    'Z': [(0, 0, 4, 0), (4, 0, 0, 6), (0, 6, 4, 6)],
    '3': [(0, 0.5, 1, 0), (1, 0, 3, 0), (3, 0, 4, 1), (4, 1, 4, 2), (4, 2, 3, 3), (1.5, 3, 3, 3), (3, 3, 4, 4),
          (4, 4, 4, 5), (4, 5, 3, 6), (3, 6, 1, 6), (1, 6, 0, 5.5)],
    '?': [(0, 1, 1, 0), (1, 0, 3, 0), (3, 0, 4, 1), (4, 1, 4, 2), (4, 2, 2, 3.4), (2, 3.4, 2, 4.4), (2, 5.8, 2, 6)],
    '/': [(4, 0, 0, 6)],
}


def text(s, cx, top, h, w=None):
    """`s` centred on cx, letters h pixels high; stroke width w"""
    gx = h / 6.0
    adv = 5.0 * gx
    total = len(s) * adv - gx
    x0 = cx - total / 2
    w = w or max(3.0, h / 5.0)
    out = []
    for i, ch in enumerate(s):
        for (ax, ay, bx, by) in FONT[ch]:
            ox = x0 + i * adv
            out.append(line(ox + ax * gx, top + ay * gx, ox + bx * gx, top + by * gx, w))
    return out


# ---- glyph pieces (centred on (cx, cy), size s = half extent) ----
def crosshair(cx, cy, s):
    w = s * 0.16
    return [ring(cx, cy, s * 0.62, w), line(cx - s, cy, cx - s * 0.3, cy, w), line(cx + s * 0.3, cy, cx + s, cy, w),
            line(cx, cy - s, cx, cy - s * 0.3, w), line(cx, cy + s * 0.3, cx, cy + s, w), circle(cx, cy, w * 0.6)]


def grenade(cx, cy, s):
    body = circle(cx, cy + s * 0.15, s * 0.62)
    return [cut(body, box(cx - s, cy + s * 0.08, cx + s, cy + s * 0.2)),  # a groove
            box(cx - s * 0.25, cy - s * 0.72, cx + s * 0.22, cy - s * 0.38, s * 0.05),  # fuse head
            line(cx + s * 0.22, cy - s * 0.62, cx + s * 0.75, cy - s * 0.2, s * 0.16),  # lever
            ring(cx - s * 0.45, cy - s * 0.68, s * 0.18, s * 0.09)]  # pin ring


def burst(cx, cy, s):
    pts = []
    for i in range(16):
        r = s if i % 2 == 0 else s * 0.45
        a = math.pi * 2 * i / 16 - math.pi / 2
        pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return [poly(pts)]


def tracers(cx, cy, s):
    w = s * 0.16
    out = []
    for k in (-1, 0, 1):
        oy = k * s * 0.55
        out.append(line(cx - s, cy + oy + s * 0.25, cx + s * 0.55, cy + oy - s * 0.25, w))
        out.append(circle(cx + s * 0.75, cy + oy - s * 0.31, w * 0.9))
    return out


def hand(cx, cy, s):
    w = s * 0.22
    out = [box(cx - s * 0.5, cy - s * 0.1, cx + s * 0.45, cy + s * 0.75, s * 0.2)]
    for i, h in enumerate((0.55, 0.8, 0.85, 0.7)):
        fx = cx - s * 0.38 + i * s * 0.26
        out.append(line(fx, cy, fx, cy - s * h, w))
    out.append(line(cx - s * 0.45, cy + s * 0.3, cx - s * 0.85, cy - s * 0.1, w))  # thumb
    return out


def person(cx, cy, s, crouch=False):
    w = s * 0.24
    if crouch:
        return [circle(cx, cy - s * 0.45, s * 0.25), line(cx, cy - s * 0.15, cx - s * 0.2, cy + s * 0.35, w * 1.3)]
    return [circle(cx, cy - s * 0.62, s * 0.24), box(cx - s * 0.3, cy - s * 0.32, cx + s * 0.3, cy + s * 0.35, s * 0.12),
            line(cx - s * 0.16, cy + s * 0.3, cx - s * 0.2, cy + s, w), line(cx + s * 0.16, cy + s * 0.3, cx + s * 0.2, cy + s, w)]


def wall(cx, cy, s):
    out = []
    for row in range(2):
        y0 = cy + row * s * 0.42
        off = 0 if row == 0 else s * 0.33
        x = cx - s + off - (s * 0.66 if row else 0)
        while x < cx + s - 1:
            x0, x1 = max(x, cx - s), min(x + s * 0.6, cx + s)
            if x1 - x0 > s * 0.12:
                out.append(box(x0, y0, x1, y0 + s * 0.34, s * 0.04))
            x += s * 0.66
    return out


def arrow(ax, ay, bx, by, w, head):
    a = math.atan2(by - ay, bx - ax)
    l1 = (bx - head * math.cos(a - 0.5), by - head * math.sin(a - 0.5))
    l2 = (bx - head * math.cos(a + 0.5), by - head * math.sin(a + 0.5))
    return [line(ax, ay, bx - head * 0.5 * math.cos(a), by - head * 0.5 * math.sin(a), w), poly([(bx, by), l1, l2])]


def slash():
    return [line(96, 52, 64, 108, 7)]


# The glyph area: inside the button rim (radius ~ 0.8 of the cell half), so roughly 26..134.
def icon(name):
    C = CELL / 2
    if name == 'move':
        out = [ring(100, 50, 19, 8), circle(100, 50, 5)]
        for i, (fx, fy) in enumerate(((40, 92), (56, 78), (70, 62))):
            dx = -6 if i % 2 else 6
            out.append(box(fx - 6 + dx, fy - 10, fx + 6 + dx, fy + 8, 6))
        return out + text('MOVE', C, 108, 20)
    if name == 'go_bound':
        return text('GO', 56, 34, 28, 6) + slash() + text('BOUND', 98, 104, 16, 4)
    if name == 'aim':
        return crosshair(C, 60, 34) + text('AIM', C, 106, 20)
    if name == 'specials':
        # the D-pad's cross (the game's own special-item picker) around a grenade
        w = 12
        arms = [box(C - w, 22, C + w, 42, 4), box(C - w, 84, C + w, 104, 4),
                box(C - 56, 63 - w, C - 34, 63 + w, 4), box(C + 34, 63 - w, C + 56, 63 + w, 4)]
        return arms + grenade(C, 62, 22) + text('SPECIALS', C, 112, 13)
    if name == 'fire_suppress':
        return burst(56, 58, 26) + slash() + tracers(104, 106, 24)
    if name == 'fire':
        return burst(C, 62, 32) + text('FIRE', C, 106, 18)
    if name == 'stop_cover':
        return hand(56, 60, 30) + slash() + [circle(104, 88, 11), box(90, 96, 118, 112, 6)] + wall(106, 112, 22)
    if name == 'back':
        return [arc(C + 4, C + 6, 34, -180, 60, 11)] + arrow(46, C + 18, 44, C + 4, 0, 0)[:0] + \
            [poly([(C - 44, C - 6), (C - 16, C - 6), (C - 30, C + 18)])]
    if name == 'team':
        return person(44, 50, 22) + person(70, 50, 22) + arrow(36, 84, 78, 84, 6, 14) + slash() + \
            text('3RD', 106, 98, 20)
    if name == 'face':
        return [ring(C, C + 14, 26, 8)] + arrow(C, C + 4, C, C - 50, 9, 24)
    if name == 'facing':
        return [ring(C, C + 10, 34, 8), circle(C, C + 10, 7)] + arrow(C + 6, C + 4, C + 46, C - 34, 8, 22)
    if name == 'zoom':
        return [ring(56, 86, 20, 10), ring(104, 86, 20, 10), box(70, 62, 90, 82, 4),
                box(44, 52, 68, 70, 5), box(92, 52, 116, 70, 5)]
    if name == 'soldier':
        w = 7
        b = [line(36, 36, 56, 36, w), line(36, 36, 36, 56, w), line(124, 36, 104, 36, w), line(124, 36, 124, 56, w),
             line(36, 124, 56, 124, w), line(36, 124, 36, 104, w), line(124, 124, 104, 124, w), line(124, 124, 124, 104, w)]
        return b + person(C, C + 6, 36)
    if name == 'gps':
        pin = poly([(C - 22, 60), (C, 100), (C + 22, 60)])
        return [cut(circle(C, 54, 24), circle(C, 54, 9)), cut(pin, circle(C, 54, 9))] + text('GPS', C, 108, 20)
    if name == 'report':
        return [box(54, 56, 92, 124, 8), line(62, 56, 62, 28, 7), box(62, 70, 84, 86, 3)] + \
            [arc(96, 58, r, -70, 10, 6) for r in (16, 28)]
    if name == 'pause':
        return [box(52, 42, 72, 118, 4), box(88, 42, 108, 118, 4)]
    if name == 'throw':
        out = []
        for i in range(6):
            t0, t1 = 200 + i * 22, 212 + i * 22
            out.append(arc(C, C + 30, 46, t0, t1, 7))
        return out + grenade(C + 46, C + 26, 20)
    if name == 'page':
        page = box(52, 28, 108, 98, 5)
        for y in (44, 58, 72, 86):
            page = cut(page, box(62, y - 3, 98, y + 3, 2))
        return [page] + text('OBJ', C, 108, 20)
    if name == 'help':
        return text('?', C, 36, 84, 13)
    if name == 'recon':
        plane = poly([(C, 24), (C + 6, 44), (C + 40, 60), (C + 40, 66), (C + 6, 58), (C + 4, 76), (C + 14, 84),
                      (C + 14, 88), (C, 84), (C - 14, 88), (C - 14, 84), (C - 4, 76), (C - 6, 58), (C - 40, 66),
                      (C - 40, 60), (C - 6, 44)])
        return [plane] + text('RECON', C, 104, 16)
    if name == 'rim':
        return [ring(C, C, 72, 6)]
    if name == 'disc':
        return [circle(C, C, 75)]
    if name == 'stick':
        return [ring(C, C, 66, 3), circle(C, C, 16)]
    raise KeyError(name)


def render_icon(prims, outline):
    """RGBA rows: white inside, dark outline, clear outside"""
    w = h = CELL
    pad = outline + 2
    px = [(0, 0, 0, 0)] * (w * h)

    def dist(x, y):
        d = 1e9
        for f, (x0, y0, x1, y1) in prims:
            if x0 - pad <= x <= x1 + pad and y0 - pad <= y <= y1 + pad:
                d = min(d, f(x, y))
        return d

    def colour(d):
        if d < 0:
            return (255, 255, 255, 255)
        if d < outline:
            return (20, 12, 4, 230)
        return None

    for y in range(h):
        for x in range(w):
            dc = dist(x + .5, y + .5)
            if dc > outline + 1.5:
                continue
            if dc < -1.5 or (1.5 < dc < outline - 1.5):
                c = colour(dc)
                px[y * w + x] = c
                continue
            acc = [0.0, 0.0, 0.0, 0.0]
            for sy in range(SS):
                for sx in range(SS):
                    c = colour(dist(x + (sx + .5) / SS, y + (sy + .5) / SS))
                    if c:
                        a = c[3] / 255.0
                        acc[0] += c[0] * a
                        acc[1] += c[1] * a
                        acc[2] += c[2] * a
                        acc[3] += a
            if acc[3] > 0:
                px[y * w + x] = (round(acc[0] / acc[3]), round(acc[1] / acc[3]), round(acc[2] / acc[3]),
                                 round(255 * acc[3] / (SS * SS)))
    return px


def main():
    rows = (len(NAMES) + COLS - 1) // COLS
    W, H = COLS * CELL, rows * CELL
    atlas = [(0, 0, 0, 0)] * (W * H)
    cells = {}
    for i, name in enumerate(NAMES):
        outline = 0.0 if name in ('rim', 'disc', 'stick') else OUTLINE
        px = render_icon(icon(name), outline)
        cells[name] = px
        ox, oy = (i % COLS) * CELL, (i // COLS) * CELL
        for y in range(CELL):
            atlas[(oy + y) * W + ox:(oy + y) * W + ox + CELL] = px[y * CELL:(y + 1) * CELL]
    write_png(sys.argv[1], W, H, atlas)
    if len(sys.argv) > 2:
        # the contact sheet: each icon tinted on the button disc, its name below
        cw, ch = CELL + 20, CELL + 44
        SW, SH = COLS * cw, rows * ch
        sheet = [(38, 40, 36, 255)] * (SW * SH)
        disc, rim = cells['disc'], cells['rim']
        for i, name in enumerate(NAMES):
            ox, oy = (i % COLS) * cw + 10, (i // COLS) * ch + 8
            px = cells[name]
            for y in range(CELL):
                for x in range(CELL):
                    base = sheet[(oy + y) * SW + ox + x]
                    layers = []
                    if name not in ('rim', 'disc', 'stick'):
                        layers += [((12, 10, 8), disc[y * CELL + x][3] * 0.55), (YELLOW, rim[y * CELL + x][3])]
                    p = px[y * CELL + x]
                    layers.append(((p[0] * YELLOW[0] // 255, p[1] * YELLOW[1] // 255, p[2] * YELLOW[2] // 255), p[3]))
                    r, g, b = base[:3]
                    for (cr, cg, cb), a in layers:
                        a /= 255.0
                        r, g, b = r + (cr - r) * a, g + (cg - g) * a, b + (cb - b) * a
                    sheet[(oy + y) * SW + ox + x] = (round(r), round(g), round(b), 255)
            label = name.upper().replace('_', '/')
            prims = [p for p in text(''.join(c for c in label if c in FONT), cw // 2, 0, 14, 2.5)]
            for y in range(18):
                for x in range(cw):
                    d = min((f(x + .5, y + .5) for f, _ in prims), default=1e9)
                    if d < 0.5:
                        sheet[(oy + CELL + 10 + y) * SW + (i % COLS) * cw + x] = (230, 225, 210, 255)
        write_png(sys.argv[2], SW, SH, sheet)


if __name__ == '__main__':
    main()
