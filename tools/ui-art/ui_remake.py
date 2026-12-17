#!/usr/bin/env python3
"""The remade menu textures (owner 2026-12-15, notes/UI_REMAKE.md): the simple shell / online / options / HUD
pictures drawn again from scratch at a high resolution, so they stay crisp at 4K. Each keeps the original's layout,
proportions and colours (measured on the screen, written down here as numbers: no game file is read, copied or
traced); the program uses them on every install unless Display > "Original menu textures" is on.

    ui_remake.py <outdir>            writes every picture (RGBA PNG) into <outdir> (the repo keeps them in fsw/ui/assets/)
    ui_remake.py <outdir> <name>...  only the named ones

Pictures are drawn in the original's texel units ("design units") and scaled per axis to the output size, so the
layout matches the original wherever the game stretches it. Edges are anti-aliased analytically (box coverage);
round shapes are supersampled. Pure Python (no imaging library)."""
import array
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ui_art import write_png  # noqa: E402


class Canvas:
    """A premultiplied RGBA float picture of w x h pixels drawn in design units: a design point (x, y) lands on the
    pixel (x * sx, y * sy)."""

    def __init__(self, w, h, design_w, design_h):
        self.w, self.h = w, h
        self.sx, self.sy = w / design_w, h / design_h
        self.px = array.array('f', bytes(4 * 4 * w * h))

    def _over(self, i, r, g, b, a, cov):
        """composites a straight-alpha colour with coverage `cov` over pixel i (Porter-Duff over)"""
        k = a * cov
        if k <= 0:
            return
        p = self.px
        j = 4 * i
        inv = 1 - k
        p[j] = r * k + p[j] * inv
        p[j + 1] = g * k + p[j + 1] * inv
        p[j + 2] = b * k + p[j + 2] * inv
        p[j + 3] = k + p[j + 3] * inv

    @staticmethod
    def _spans(lo, hi, n):
        """[(pixel, coverage)] of the interval [lo, hi) (pixel units) over pixels 0 .. n - 1"""
        out = []
        for p in range(max(0, int(math.floor(lo))), min(n, int(math.ceil(hi)))):
            c = min(hi, p + 1) - max(lo, p)
            if c > 0:
                out.append((p, c))
        return out

    def rect(self, x0, y0, x1, y1, colour, px_min=0.0):
        """an axis-aligned rectangle in design units; px_min: the least size in pixels (thin lines stay visible and
        keep their centre)"""
        X0, X1, Y0, Y1 = x0 * self.sx, x1 * self.sx, y0 * self.sy, y1 * self.sy
        if X1 - X0 < px_min:
            c = (X0 + X1) / 2
            X0, X1 = c - px_min / 2, c + px_min / 2
        if Y1 - Y0 < px_min:
            c = (Y0 + Y1) / 2
            Y0, Y1 = c - px_min / 2, c + px_min / 2
        self.rect_px(X0, Y0, X1, Y1, colour)

    def rect_px(self, X0, Y0, X1, Y1, colour):
        r, g, b, a = colour[0] / 255, colour[1] / 255, colour[2] / 255, (colour[3] if len(colour) > 3 else 255) / 255
        xs = self._spans(X0, X1, self.w)
        for (y, cy) in self._spans(Y0, Y1, self.h):
            row = y * self.w
            for (x, cx) in xs:
                self._over(row + x, r, g, b, a, cx * cy)

    def shape(self, inside, colour, box, ss=4):
        """a shape given by inside(x, y) -> bool in design units, supersampled ss x ss inside the design box"""
        r, g, b, a = colour[0] / 255, colour[1] / 255, colour[2] / 255, (colour[3] if len(colour) > 3 else 255) / 255
        x0, y0, x1, y1 = box
        for y in range(max(0, int(y0 * self.sy)), min(self.h, int(math.ceil(y1 * self.sy)))):
            for x in range(max(0, int(x0 * self.sx)), min(self.w, int(math.ceil(x1 * self.sx)))):
                hits = 0
                for j in range(ss):
                    for i in range(ss):
                        if inside((x + (i + .5) / ss) / self.sx, (y + (j + .5) / ss) / self.sy):
                            hits += 1
                if hits:
                    self._over(y * self.w + x, r, g, b, a, hits / (ss * ss))

    def pixels(self):
        out = []
        p = self.px
        for i in range(self.w * self.h):
            a = p[4 * i + 3]
            if a <= 1e-6:
                out.append((0, 0, 0, 0))
                continue
            out.append((min(255, round(255 * p[4 * i] / a)), min(255, round(255 * p[4 * i + 1] / a)),
                        min(255, round(255 * p[4 * i + 2] / a)), min(255, round(255 * a))))
        return out


def poly_inside(x, y, pts):
    inside = False
    j = len(pts) - 1
    for i in range(len(pts)):
        (xi, yi), (xj, yj) = pts[i], pts[j]
        if (yi > y) != (yj > y) and x < (xj - xi) * (y - yi) / (yj - yi) + xi:
            inside = not inside
        j = i
    return inside


# ---- the list window (SHELL_LISTBOX, SHELL_LISTBOX_GLOW: the friends / join browser / profile / bonus lists) ----
# Design units: the original's 256 x 128. Opaque. A light outer frame line; at each side a rail of two orange lines
# and a column of short ruler ticks (35 ticks, every 11 / 3 units; two long ones at 18 and 80); a dark grid of 9-unit
# rows and 20 columns; a bar along the top and the bottom. GLOW (the list has the focus) lights the ticks and bars.
LIST_W, LIST_H = 256, 128
WINDOW_BG = (33, 26, 16)
WINDOW_GRID = (64, 34, 14)
WINDOW_FRAME = (200, 198, 196)
WINDOW_DARK = (15, 18, 14)
WINDOW_RAIL_DARK = (54, 49, 40)


def list_window(glow):
    W, H = 2048, 1024
    c = Canvas(W, H, LIST_W, LIST_H)
    px = 1.0 / c.sx  # one output pixel in design units (x and y scale alike here)
    tick = (236, 165, 18) if glow else (186, 83, 1)
    tick_dim = (172, 121, 18) if glow else (152, 70, 4)
    halo = (99, 52, 11) if glow else (82, 41, 13)
    rail_a = (163, 76, 7) if glow else (121, 57, 6)
    rail_b = (129, 63, 9) if glow else (98, 49, 9)
    bar = (129, 63, 9) if glow else (98, 49, 9)
    bar_light = (163, 76, 7) if glow else (121, 57, 6)

    c.rect(0, 0, LIST_W, LIST_H, WINDOW_BG)
    # the grid: thin lines (0.7 units, at least 1.5 pixels) at the original's places
    gw = 1.0
    for k in range(1, 14):
        y = 9 * k + .5
        c.rect(5.5, y - gw / 2, LIST_W - 5.5, y + gw / 2, WINDOW_GRID, 1.5)
    for k in range(20):
        x = 23.0 + k * (212.0 / 19)
        c.rect(x - gw / 2, 1, x + gw / 2, LIST_H - 1, WINDOW_GRID, 1.5)
    # the bars along the top and the bottom (x 27 .. 229): a 1.6-unit bar with a lighter centre line
    for y in (4.0, 121.4):
        c.rect(27, y - .3, 229, y + 1.9, WINDOW_DARK + (170,))
        c.rect(27.3, y, 228.7, y + 1.6, bar)
        c.rect(27.3, y + .5, 228.7, y + 1.1, bar_light)
    # the rails: the dark band, the two orange lines, the tick column (mirrored on the right)
    for side in (0, 1):
        def X(a, b):
            return (a, b) if side == 0 else (LIST_W - b, LIST_W - a)
        x0, x1 = X(1, 2.1)
        c.rect(x0, 0, x1, LIST_H, WINDOW_RAIL_DARK)
        x0, x1 = X(2.1, 3)
        c.rect(x0, 0, x1, LIST_H, WINDOW_DARK)
        x0, x1 = X(3, 4)
        c.rect(x0, 0, x1, LIST_H, rail_a)
        x0, x1 = X(4, 5)
        c.rect(x0, 0, x1, LIST_H, rail_b)
        x0, x1 = X(5, 6.3)
        c.rect(x0, 0, x1, LIST_H, WINDOW_DARK)
        # the grid rows cross the rails as short dark-red marks
        for k in range(1, 14):
            y = 9 * k + .5
            a, b = X(1, 5)
            c.rect(a, y - .5, b, y + .5, (83, 56, 38))
        # ruler ticks: 35 bars 6 units wide (two long ones), every 11 / 3 units: a bright core with dimmer sides
        # (2.6 units thick), a dark gap of about one unit between them
        for n in range(35):
            y = 4.3 + n * (11.0 / 3)
            if y > LIST_H - 2:
                break
            long_tick = abs(y - 18.97) < 1 or abs(y - 80.3) < 1
            right = 17 if long_tick else 13
            a, b = X(6.3, right + .7)
            c.rect(a, y - 1.25, b, y + 1.35, halo)
            a, b = X(7, right)
            c.rect(a, y - 1.05, b, y + 1.15, tick_dim)
            c.rect(a, y - .45, b, y + .55, tick)
    # the outer frame line (1 unit, at least 2 pixels)
    f = max(1.0, 2 * px)
    c.rect(0, 0, LIST_W, f, WINDOW_FRAME)
    c.rect(0, LIST_H - f, LIST_W, LIST_H, WINDOW_FRAME)
    c.rect(0, 0, f, LIST_H, WINDOW_FRAME)
    c.rect(LIST_W - f, 0, LIST_W, LIST_H, WINDOW_FRAME)
    return W, H, c.pixels()


# ---- the list rows (SHELL_LISTBOX_ITEM, _SELECTED): a bar with raised end tabs; design units 64 x 16 ----
def list_row(selected):
    W, H = 1024, 128
    c = Canvas(W, H, 64, 16)
    edge = (202, 204, 55) if selected else (173, 26, 16)
    fill = (162, 164, 64, 190) if selected else (89, 13, 8, 190)
    light = (226, 228, 120) if selected else (214, 60, 40)
    halo = (fill[0], fill[1], fill[2], 24)
    ex, ey = .5, .8  # the edge in design units: the ends a half unit, the long sides 0.8 (as thick on the screen)
    # the outline: ends x 5 .. 59 with chamfered corners, the end tabs (x 5 .. 17, 47 .. 59) a unit higher than the
    # middle
    outer = [(5, 1), (6, 0), (17, 0), (17.6, 1), (46.4, 1), (47, 0), (58, 0), (59, 1), (59, 15), (58, 16), (47, 16),
             (46.4, 15), (17.6, 15), (17, 16), (6, 16), (5, 15)]
    glow = [(4, 1), (5.5, -.5), (58.5, -.5), (60, 1), (60, 15), (58.5, 16.5), (5.5, 16.5), (4, 15)]
    c.shape(lambda x, y: poly_inside(x, y, glow) and not poly_inside(x, y, outer), halo, (3.5, 0, 60.5, 16), 2)
    c.shape(lambda x, y: poly_inside(x, y, outer), edge, (4.5, 0, 59.5, 16))
    inner = [(5 + ex, 1 + ey * .5), (6 + ex * .5, ey), (17 - ex * .3, ey), (17.6, 1 + ey), (46.4, 1 + ey),
             (47 + ex * .3, ey), (58 - ex * .5, ey), (59 - ex, 1 + ey * .5), (59 - ex, 15 - ey * .5),
             (58 - ex * .5, 16 - ey), (47 + ex * .3, 16 - ey), (46.4, 15 - ey), (17.6, 15 - ey), (17 - ex * .3, 16 - ey),
             (6 + ex * .5, 16 - ey), (5 + ex, 15 - ey * .5)]
    # cut the fill out of the edge, then lay the translucent fill
    p = c.px
    for y in range(H):
        for x in range(W):
            hits = 0
            for j in range(3):
                for i in range(3):
                    if poly_inside((x + (i + .5) / 3) / c.sx, (y + (j + .5) / 3) / c.sy, inner):
                        hits += 1
            if hits:
                k = 4 * (y * W + x)
                keep = 1 - hits / 9
                for n in range(4):
                    p[k + n] *= keep
                c._over(y * W + x, fill[0] / 255, fill[1] / 255, fill[2] / 255, fill[3] / 255, hits / 9)
    # a fine highlight just inside the tabs' top edge
    for x0, x1 in ((6.5, 16.6), (47.4, 57.5)):
        c.rect(x0, ey + .1, x1, ey + .1 + 1.2 / c.sy, light + (150,))
    return W, H, c.pixels()


# ---- the list scroll arrows (SHELL_LIST_UPARROW / DOWNARROW): an orange triangle with a black rim; 32 x 32 ----
def list_arrow(up):
    W = H = 128
    c = Canvas(W, H, 32, 32)

    def tri(inset):
        a, b = (16, 1 + inset * 1.9), (30.5 - inset * 1.7, 29.5 - inset)
        d = (1.5 + inset * 1.7, 29.5 - inset)
        pts = [a, b, d]
        if not up:
            pts = [(x, 31 - y) for x, y in pts]
        return pts
    c.shape(lambda x, y: poly_inside(x, y, tri(0)), (0, 0, 0, 255), (0, 0, 32, 32))
    c.shape(lambda x, y: poly_inside(x, y, tri(2.4)), (235, 174, 47, 255), (0, 0, 32, 32))
    # a soft lighter top edge on the face
    return W, H, c.pixels()


# ---- signed-distance painting (uniform scale: design units x c.sx) ----
def paint(c, dist, colour, box=None, grow=0.0):
    """fills where dist(x, y) < 0 (design units), anti-aliased over one output pixel; colour is RGBA or a function
    (x, y, d) -> RGBA (d: the distance, for edge bands and glows). grow widens the box by design units."""
    s = c.sx
    x0, y0, x1, y1 = box or (0, 0, c.w / s, c.h / c.sy)
    x0, y0, x1, y1 = x0 - grow, y0 - grow, x1 + grow, y1 + grow
    fn = colour if callable(colour) else None
    for y in range(max(0, int(y0 * c.sy)), min(c.h, int(math.ceil(y1 * c.sy)))):
        dy = (y + .5) / c.sy
        for x in range(max(0, int(x0 * s)), min(c.w, int(math.ceil(x1 * s)))):
            dx = (x + .5) / s
            d = dist(dx, dy)
            cov = .5 - d * s
            if cov <= 0:
                continue
            col = fn(dx, dy, d) if fn else colour
            if col is None:
                continue
            a = (col[3] if len(col) > 3 else 255) / 255
            c._over(y * c.w + x, col[0] / 255, col[1] / 255, col[2] / 255, a, min(1.0, cov))


def rbox(x, y, x0, y0, x1, y1, r):
    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
    hx, hy = (x1 - x0) / 2 - r, (y1 - y0) / 2 - r
    dx, dy = abs(x - cx) - hx, abs(y - cy) - hy
    return math.hypot(max(dx, 0), max(dy, 0)) + min(max(dx, dy), 0) - r


def mix(a, b, t):
    t = max(0.0, min(1.0, t))
    return tuple(round(a[i] + (b[i] - a[i]) * t) for i in range(len(a)))


def glow(c, dist, colour, width, strength, box, power=2.0):
    """a soft halo outside the shape: alpha falls from `strength` at the edge to 0 at `width` design units
    (power shapes the fall: 2 fades fast, lower values keep the shine further out)"""
    def col(x, y, d):
        d += width  # the distance from the shape
        if d <= 0:
            return None
        k = max(0.0, 1 - d / width) ** power * strength
        return colour[:3] + (round(255 * k),)
    paint(c, lambda x, y: dist(x, y) - width, col, box, width)


# ---- the shell buttons (SHELL_Launch_Button, _Selected; SHELL_Selector_Button, _Selected): a dark red pill with an
# olive rim; the focused one a yellow rim with a bright inner line and a glow. Design units 256 x 32. ----
OLIVE = (162, 164, 64)
BTN_FILL = (80, 14, 9)
BTN_SHADE = (100, 39, 14)
FOCUS_YELLOW = (200, 230, 8)
FOCUS_LIGHT = (244, 255, 181)


def shell_button(focus, arrows):
    W, H = 2048, 256
    c = Canvas(W, H, 256, 32)
    body = (11, 4, 245, 28)

    def d(x, y):
        return rbox(x, y, *body, 7.5)
    if focus:
        # the original's shine: bright at the yellow rim, a smooth fade over the 4 texels around the pill (owner
        # 2026-12-15: keep the fade that shows the selection, without the original's dithered edge)
        glow(c, d, FOCUS_YELLOW, 4.0, .95, body, 1.4)

        def col(x, y, k):
            if k > -2.2:
                return FOCUS_YELLOW + (255,)
            if k > -3.3:
                return FOCUS_LIGHT + (255,)
            if k > -5.5:
                return mix((140, 122, 9), (110, 67, 9), (-k - 3.3) / 2.2) + (255,)
            return BTN_FILL + (255,)
    else:
        def col(x, y, k):
            if k > -2.1:
                return OLIVE + (255,)
            if k > -3.0:
                return BTN_SHADE + (255,)
            return BTN_FILL + (255,)
    paint(c, d, col, body)
    if arrows:
        def tri(x, y):
            # left arrow: tip (18, 15.75), base x 23.5 over y 10 .. 21.5 (and mirrored)
            xx = x if x < 128 else 256 - x
            if xx < 17 or xx > 24:
                return 1.0
            e1 = 23.5 - xx
            half = (xx - 18) * (5.75 / 5.5)
            e2 = half - abs(y - 15.75)
            return -min(e1, e2) / 1.2
        paint(c, tri, (255, 255, 255, 255), (16, 9, 240, 23))
    return W, H, c.pixels()


# ---- the slider track (slider_noselect / slider_select): an olive pill frame around a dark panel with a brown
# grid (columns every 10 units, rows at 10 and 20) and an olive centre line; the focused one has white rims, a white
# centre line and the yellow glow. The cursor (slider_cursor_*): a rounded bar shaded like a cylinder. ----
GRID_DARK = (33, 26, 16)
GRID_BROWN = (95, 51, 25)


def slider_track(focus):
    W, H = 2048, 256
    c = Canvas(W, H, 256, 32)
    body = (11, 4, 245, 28)

    def d(x, y):
        return rbox(x, y, *body, 7.5)
    if focus:
        glow(c, d, FOCUS_YELLOW, 4.0, .95, body, 1.4)
    rim = (255, 255, 255) if focus else OLIVE
    centre = (255, 255, 255) if focus else OLIVE

    def col(x, y, k):
        if k > -3.0:
            if not focus:
                return OLIVE + (255,)
            return (rim if -2.2 < k <= -1.1 else FOCUS_YELLOW) + (255,)
        if abs(y - 16.5) < .55:
            return centre + (255,)
        if abs(y - 10.5) < .45 or abs(y - 20.5) < .45 or (14 < x < 242 and abs((x - 17.5) % 10 - 5) > 4.55):
            return GRID_BROWN + (255,)
        return GRID_DARK + (255,)
    paint(c, d, col, body)
    return W, H, c.pixels()


def slider_cursor(focus, timeline=False):
    W, H = 64, 256
    c = Canvas(W, H, 8, 32)
    if timeline:
        dark, light = (81, 22, 29), (120, 66, 37)
    elif focus:
        dark, light = (110, 77, 39), (161, 163, 63)
    else:
        dark, light = (99, 48, 30), (146, 122, 50)

    def col(x, y, k):
        t = max(0.0, 1 - abs(y - 15.5) / 14)
        base = mix(dark, light, t ** .7)
        side = min(1.0, (4 - abs(x - 4)) / 1.2)
        return mix(dark, base, side) + (255 if abs(x - 4) < 3 else 220,)
    paint(c, lambda x, y: rbox(x, y, 0, 2, 8, 30, 1.5), col)
    return W, H, c.pixels()


# ---- the host page's checkpoint timeline (timeline_noselect / _select): a long hexagon, a dark red rim, tan fill
# (olive with a pale glow when focused), a dark centre line and three ticks above and below (the middle one long). --
def timeline_bar(focus):
    W, H = 2048, 256
    c = Canvas(W, H, 256, 32)
    rim = (91, 11, 9) if not focus else (92, 17, 15)
    fill = (139, 106, 37) if not focus else OLIVE

    def hexagon(x, y):
        # flat top / bottom at y 5 / 27, points at x 12 / 244 (y 15.5 .. 16.5)
        e = max(5 - y, y - 27)
        slope = max((12 + abs(y - 16) * (11.0 / 11)) - x, x - (244 - abs(y - 16) * (11.0 / 11)))
        return max(e, slope / math.sqrt(2))
    if focus:
        glow(c, hexagon, (194, 195, 131), 3.5, .9, (10, 4, 246, 28))

    def col(x, y, k):
        if k > -3.0 or abs(y - 16) < 1.0:
            return rim + (255,)
        return fill + (255,)
    paint(c, hexagon, col, (10, 4, 246, 28))
    for x0, long_tick in ((68, False), (126.5, True), (185, False)):
        w = 4 if long_tick else 3
        top = 0 if long_tick else 2
        c.rect(x0, top, x0 + w, 5.2, rim)
        c.rect(x0, 26.8, x0 + w, 32 - top, rim)
    return W, H, c.pixels()


# ---- frames drawn in nine parts (XBSurfaceRef::sliceUV): the texture holds the border band at a high resolution,
# the program draws it as wide as the original's band on the stretched quad. T: texture size, B: band in texels,
# b: the band in the original's texels; profile(t) -> RGBA at t original texels from the outer edge. ----
def band_frame(T, B, b, profile, ss=4):
    out = []
    k = b / B  # original texels per texture texel
    for y in range(T):
        for x in range(T):
            acc = [0.0, 0.0, 0.0, 0.0]
            for j in range(ss):
                for i in range(ss):
                    px, py = x + (i + .5) / ss, y + (j + .5) / ss
                    t = min(px, py, T - px, T - py) * k
                    c = profile(t) if t < b else (0, 0, 0, 0)
                    a = c[3] / 255
                    acc[0] += c[0] * a
                    acc[1] += c[1] * a
                    acc[2] += c[2] * a
                    acc[3] += a
            n = ss * ss
            out.append((0, 0, 0, 0) if acc[3] <= 0 else (round(acc[0] / acc[3]), round(acc[1] / acc[3]),
                                                          round(acc[2] / acc[3]), round(255 * acc[3] / n)))
    return T, T, out


def panel_frame(t):
    """SHELL_DEPLOY_HIGHLIGHT (the option / deploy panels' frame): a one-texel pale line and a soft inner glow"""
    if t < 1:
        return (205, 207, 136, 255)
    return (205, 207, 136, round(255 * .36 * math.exp(-(t - 1) * .85)))


def video_border(t):
    """SHELL_VIDEO_BORDER (the movie / picture frames): a two-texel grey line"""
    return (153, 153, 153, 255) if t < 2 else (0, 0, 0, 0)


# ---- the text field (SHELL_EDIT_BOX, 128 x 16): a dark panel, orange rims, a brown grid, a small bracket at each
# end ----
def edit_box():
    W, H = 1024, 128
    c = Canvas(W, H, 128, 16)
    c.rect(0, 0, 128, 16, (20, 21, 17, 238))
    c.rect(.5, .5, 127.5, 15.5, (31, 26, 16))
    for k in range(1, 18):                      # the grid: columns every 7 units, rows at 5 and 10
        x = 2.5 + 7 * k
        if x < 125:
            c.rect(x - .5, 2.5, x + .5, 13.5, (58, 33, 15))
    for y in (5.5, 10.5):
        c.rect(2.5, y - .5, 125.5, y + .5, (58, 33, 15))
    for y in (2.5, 13.5):                       # the inner lines and the outer rims
        c.rect(2.5, y - .5, 125.5, y + .5, (95, 50, 12))
    for y in (1.5, 14.5):
        c.rect(.5, y - .5, 127.5, y + .5, (125, 62, 10))
    for x in (1.5, 126.5):
        c.rect(x - .5, 1, x + .5, 15, (125, 62, 10))
    for x in (2.5, 125.5):
        c.rect(x - .5, 2, x + .5, 14, (146, 70, 8))
    for x0 in (3.6, 122.4):                     # the brackets (I-beams)
        c.rect(x0 + .6, 3.2, x0 + 1.4, 12.8, (157, 114, 18))
        c.rect(x0, 3, x0 + 2, 3.8, (157, 114, 18))
        c.rect(x0, 12.2, x0 + 2, 13, (157, 114, 18))
    return W, H, c.pixels()


# ---- the password boxes (SHELL_Password / _Select, 32 x 32): a rounded square with an orange rim over a
# translucent dark panel with a 3 x 3 grid; the focused one shows a glowing asterisk ----
def password_box(select):
    W = H = 256
    c = Canvas(W, H, 32, 32)
    body = (1, 1, 31, 31)

    def d(x, y):
        return rbox(x, y, *body, 4)

    def col(x, y, k):
        if k > -2:
            return (170, 78, 7, 255)
        if abs(x - 10.5) < .5 or abs(x - 20.5) < .5 or abs(y - 10.5) < .5 or abs(y - 20.5) < .5:
            return (70, 36, 14, 255)
        return (33, 26, 16, 166)
    paint(c, d, col, body)
    if select:
        def star(x, y):
            r = math.hypot(x - 16, y - 16)
            a = math.atan2(y - 16, x - 16)
            arm = min(abs(((a / (math.pi / 3)) % 1) - .5) for _ in (0,))  # 0 on an arm (6 arms), .5 between
            w = r * math.sin(abs(arm - .5) * math.pi / 3)  # distance to the nearest arm's axis
            return max(w - 1.3, r - 8.5)
        glow(c, star, (255, 214, 60), 4, .8, (4, 4, 28, 28))
        paint(c, star, (255, 250, 220, 255), (6, 6, 26, 26))
    return W, H, c.pixels()


# ---- the busy box (SHELL_popup_animgfx, 16 x 16): a dark gold square with a lighter rim ----
def popup_box():
    W = H = 64
    c = Canvas(W, H, 16, 16)
    c.rect(0, 0, 16, 16, (197, 153, 17))
    c.rect(1, 1, 15, 15, (110, 76, 11))
    c.rect(2, 2, 14, 14, (80, 52, 9))
    return W, H, c.pixels()


# ---- the HUD squad guide's panels (_HUD_DPAD_ICON_<role>_BACK, 32 x 32): a black rounded box with a faint pale rim;
# the frames (_HUD_DPAD_ICON_<role>): a 2-px gold ring, brighter on the side that faces away from the guide's centre.
# TL sits above the centre, G below, AR left, R right; the HUD tints both. -------------------------------------------
HUD_ROLE = {'tl': ((1, 3, 31, 29), (0, 2, 32, 30), 'top'), 'g': ((1, 3, 31, 29), (0, 2, 32, 30), 'bottom'),
            'ar': ((3, 1, 29, 31), (2, 0, 30, 32), 'left'), 'r': ((3, 1, 29, 31), (2, 0, 30, 32), 'right')}


def hud_back(role):
    W = H = 128
    c = Canvas(W, H, 32, 32)
    body = HUD_ROLE[role][0]

    def col(x, y, k):
        return (220, 220, 220, 48) if k > -1 else (0, 0, 0, 255)
    paint(c, lambda x, y: rbox(x, y, *body, 2), col, body)
    return W, H, c.pixels()


def hud_frame(role):
    W = H = 128
    c = Canvas(W, H, 32, 32)
    box, side = HUD_ROLE[role][1], HUD_ROLE[role][2]
    x0, y0, x1, y1 = box

    def col(x, y, k):
        if k < -2:
            return None
        far = {'top': y < y0 + 2, 'bottom': y > y1 - 2, 'left': x < x0 + 2, 'right': x > x1 - 2}[side]
        return (231, 211, 164, 214) if far else (176, 160, 121, 160)
    paint(c, lambda x, y: rbox(x, y, *box, 2), col, box)
    return W, H, c.pixels()


ART = {
    'list-window': lambda: list_window(False), 'list-window-focus': lambda: list_window(True),
    'list-row': lambda: list_row(False), 'list-row-focus': lambda: list_row(True),
    'list-arrow-up': lambda: list_arrow(True), 'list-arrow-down': lambda: list_arrow(False),
    'shell-button': lambda: shell_button(False, False), 'shell-button-focus': lambda: shell_button(True, False),
    'shell-selector': lambda: shell_button(False, True), 'shell-selector-focus': lambda: shell_button(True, True),
    'slider': lambda: slider_track(False), 'slider-focus': lambda: slider_track(True),
    'slider-cursor': lambda: slider_cursor(False), 'slider-cursor-focus': lambda: slider_cursor(True),
    'timeline-bar': lambda: timeline_bar(False), 'timeline-bar-focus': lambda: timeline_bar(True),
    'timeline-cursor': lambda: slider_cursor(False, True), 'timeline-cursor-focus': lambda: slider_cursor(True),
    'edit-box': edit_box, 'password': lambda: password_box(False), 'password-focus': lambda: password_box(True),
    'busy-box': popup_box,
    **{'hud-back-' + r: (lambda r=r: hud_back(r)) for r in HUD_ROLE},
    **{'hud-frame-' + r: (lambda r=r: hud_frame(r)) for r in HUD_ROLE},
    'panel-frame': lambda: band_frame(256, 64, 6, panel_frame), 'video-border': lambda: band_frame(128, 32, 4, video_border),
}

if __name__ == '__main__':
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    out = sys.argv[1]
    for name in sys.argv[2:] or ART:
        w, h, pixels = ART[name]()
        write_png(os.path.join(out, name + '.png'), w, h, pixels)
        print(name, w, h)
