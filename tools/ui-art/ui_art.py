#!/usr/bin/env python3
"""Draws the port's own menu / HUD art: the pictures that are missing from at least one release of the game or differ
between releases (PS2 NTSC / PAL, Xbox, PC). Every install uses these on every platform, so all installs look the
same. Simple shapes in the menus' palette (dark red panels, orange edges, yellow focus), drawn from scratch here: no
game file is read, copied or traced. notes/MISSING_ASSETS.md lists each picture and what it stands in for.

    ui_art.py <outdir>            writes every picture (RGBA PNG) into <outdir> (the repo keeps them in fsw/ui/assets/)
    ui_art.py <outdir> <name>...  only the named ones

Pure Python (no imaging library); each pixel is 4 x 4 supersampled."""
import math
import os
import struct
import sys
import zlib

SS = 4

# The menus' palette (the shell's dark red buttons with an orange edge; a yellow edge has the focus).
FILL = (100, 18, 16, 244)
FILL_FOCUS = (124, 24, 18, 248)
EDGE = (173, 71, 36, 255)
FOCUS = (255, 217, 16, 255)
INK = (240, 232, 210, 255)      # symbols on a panel
SHADE = (24, 8, 6, 235)         # dark inner panels
WHITE = (255, 255, 255, 255)    # prompt glyphs (drawn white like the other prompt atlases; tinted by the menus)
CLEAR = (0, 0, 0, 0)


# ---- output ----
def write_png(path, w, h, pixels):
    rows = b''.join(b'\0' + bytes(c for p in pixels[y * w:(y + 1) * w] for c in p) for y in range(h))

    def chunk(tag, data):
        return struct.pack('>I', len(data)) + tag + data + struct.pack('>I', zlib.crc32(tag + data) & 0xffffffff)
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0)) +
                chunk(b'IDAT', zlib.compress(rows, 9)) + chunk(b'IEND', b''))


def render(w, h, shade):
    """shade(x, y) -> RGBA at a sample point (pixel units, y down); averaged over SS x SS samples, premultiplied."""
    out = []
    for y in range(h):
        for x in range(w):
            acc = [0.0, 0.0, 0.0, 0.0]
            for sy in range(SS):
                for sx in range(SS):
                    c = shade(x + (sx + .5) / SS, y + (sy + .5) / SS)
                    a = c[3] / 255.0
                    acc[0] += c[0] * a
                    acc[1] += c[1] * a
                    acc[2] += c[2] * a
                    acc[3] += a
            if acc[3] <= 0:
                out.append((0, 0, 0, 0))
            else:
                out.append((round(acc[0] / acc[3]), round(acc[1] / acc[3]), round(acc[2] / acc[3]),
                            round(255 * acc[3] / (SS * SS))))
    return out


# ---- shapes (signed distances: < 0 inside) ----
def box(x, y, x0, y0, x1, y1, r=0.0):
    """rounded rectangle [x0, x1] x [y0, y1] with corner radius r"""
    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
    hx, hy = (x1 - x0) / 2 - r, (y1 - y0) / 2 - r
    dx, dy = abs(x - cx) - hx, abs(y - cy) - hy
    return math.hypot(max(dx, 0), max(dy, 0)) + min(max(dx, dy), 0) - r


def chamfer(x, y, x0, y0, x1, y1, c):
    """rectangle with its four corners cut by c (an octagon: the shell's angular buttons)"""
    d = box(x, y, x0, y0, x1, y1)
    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
    diag = (abs(x - cx) + abs(y - cy) - ((x1 - x0) / 2 + (y1 - y0) / 2 - c)) / math.sqrt(2)
    return max(d, diag)


def circle(x, y, cx, cy, r):
    return math.hypot(x - cx, y - cy) - r


def seg(x, y, ax, ay, bx, by):
    dx, dy = bx - ax, by - ay
    t = max(0.0, min(1.0, ((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy)))
    return math.hypot(x - ax - t * dx, y - ay - t * dy)


def poly(x, y, pts):
    """inside a polygon (even-odd)"""
    inside = False
    j = len(pts) - 1
    for i in range(len(pts)):
        (xi, yi), (xj, yj) = pts[i], pts[j]
        if (yi > y) != (yj > y) and x < (xj - xi) * (y - yi) / (yj - yi) + xi:
            inside = not inside
        j = i
    return inside


def strokes(x, y, lines, width):
    return any(seg(x, y, *l) < width / 2 for l in lines)


# ---- a small stroke font (for prompt labels): letters on a 4 x 6 grid ----
FONT = {
    'A': [(0, 6, 0, 1.5), (0, 1.5, 2, 0), (2, 0, 4, 1.5), (4, 1.5, 4, 6), (0, 3.5, 4, 3.5)],
    'C': [(4, 0.5, 3, 0), (3, 0, 1, 0), (1, 0, 0, 1), (0, 1, 0, 5), (0, 5, 1, 6), (1, 6, 3, 6), (3, 6, 4, 5.5)],
    'E': [(4, 0, 0, 0), (0, 0, 0, 6), (0, 6, 4, 6), (0, 3, 3, 3)],
    'L': [(0, 0, 0, 6), (0, 6, 4, 6)],
    'R': [(0, 6, 0, 0), (0, 0, 3, 0), (3, 0, 4, 1), (4, 1, 4, 2), (4, 2, 3, 3), (3, 3, 0, 3), (2, 3, 4, 6)],
    'S': [(4, 0.5, 3, 0), (3, 0, 1, 0), (1, 0, 0, 1), (0, 1, 0, 2), (0, 2, 1, 3), (1, 3, 3, 3), (3, 3, 4, 4),
          (4, 4, 4, 5), (4, 5, 3, 6), (3, 6, 1, 6), (1, 6, 0, 5.5)],
    'T': [(0, 0, 4, 0), (2, 0, 2, 6)],
}


def text_lines(text, x0, y0, cell):
    """the strokes of `text` with its top left at (x0, y0), letters `cell` wide (4 grid units + 1 of spacing)"""
    s = cell / 5.0
    out = []
    for i, ch in enumerate(text):
        for (ax, ay, bx, by) in FONT[ch]:
            ox = x0 + i * cell
            out.append((ox + ax * s, y0 + ay * s, ox + bx * s, y0 + by * s))
    return out


def text_width(text, cell):
    return len(text) * cell - cell / 5.0


# ---- option controls (Options > Video / Audio / Controls pages; the PC shell's SHELL_PC_* exist only on PC) ----
def panel(w, h, focus, extra=None, cut=6):
    edge = FOCUS if focus else EDGE
    fill = FILL_FOCUS if focus else FILL

    def shade(x, y):
        d = chamfer(x, y, 0.5, 0.5, w - 0.5, h - 0.5, cut)
        if d > 0:
            return CLEAR
        c = edge if d > -2 else fill
        if extra:
            c = extra(x, y, c, edge) or c
        return c
    return w, h, render(w, h, shade)


def button(focus):
    def glint(x, y, c, edge):
        if c is not edge and 4 <= y < 5.5 and 10 < x < 246:   # a faint top bevel
            return (150, 46, 32, 244)
    return panel(256, 32, focus, glint)


def selector(focus):
    def arrows(x, y, c, edge):
        for tip, base in ((5, 15), (251, 241)):          # white arrows at both ends
            if poly(x, y, [(tip, 16), (base, 8), (base, 24)]):
                return WHITE
    return panel(256, 32, focus, arrows)


def track(focus):
    def ticks(x, y, c, edge):
        if c is edge:
            return None
        major = (x - 8) % 32 < 1.6 and 8 < x < 248
        minor = (x - 8) % 8 < 1.2 and 8 < x < 248
        if (major and (y < 11 or y > 21)) or (minor and (y < 8 or y > 24)):
            return edge
        if 15 <= y < 17 and 8 < x < 248:                  # the groove
            return (60, 10, 8, 250)
    return panel(256, 32, focus, ticks)


def slider_cursor(focus):
    w, h = 16, 32
    col = FOCUS if focus else EDGE

    def shade(x, y):
        # an hourglass marker: two triangles meeting at a stem
        if poly(x, y, [(2, 2), (14, 2), (8, 11)]) or poly(x, y, [(2, 30), (14, 30), (8, 21)]):
            return col
        if abs(x - 8) < 1.5 and 9 < y < 23:
            return col
        return CLEAR
    return w, h, render(w, h, shade)


def check_box(focus, checked):
    w, h = 64, 64
    edge = FOCUS if focus else EDGE

    def shade(x, y):
        d = box(x, y, 3, 8, 61, 56, 4)
        if d > 0:
            return CLEAR
        if checked and strokes(x, y, [(16, 32, 28, 44), (28, 44, 49, 18)], 7):
            return WHITE
        return edge if d > -4 else SHADE
    return w, h, render(w, h, shade)


# ---- online text entry: the on-screen keyboard's panel and cell cursor (missing on PC) ----
def edit_grid():
    w, h = 256, 256

    def shade(x, y):
        d = chamfer(x, y, 0.5, 0.5, w - 0.5, h - 0.5, 10)
        if d > 0:
            return CLEAR
        if d > -3:
            return EDGE
        if -7 < d < -6:
            return (90, 30, 18, 240)
        return SHADE
    return w, h, render(w, h, shade)


def edit_cursor():
    w, h = 16, 16

    def shade(x, y):
        corner = min(x, w - x) < 6 and min(y, h - y) < 6
        edge = min(x, w - x) < 2 or min(y, h - y) < 2
        return FOCUS if corner and edge else CLEAR
    return w, h, render(w, h, shade)


# ---- Join Game browser columns: voice on / off and private game (the releases' icons all differ) ----
def browser_icon(symbol):
    w, h = 64, 64

    def shade(x, y):
        d = box(x, y, 1, 1, 63, 63, 8)
        if d > 0:
            return CLEAR
        if d > -3:
            return EDGE
        return INK if symbol(x, y) else FILL
    return w, h, render(w, h, shade)


def headset(x, y):
    """headphones: a band over the head and two ear cups"""
    band = abs(math.hypot(x - 32, y - 35) - 17)
    if band < 2.4 and y < 37:
        return True
    return box(x, y, 12, 33, 21, 49, 3) < 0 or box(x, y, 43, 33, 52, 49, 3) < 0


def voice_on(x, y):
    return headset(x, y)


def voice_off(x, y):
    """the headphones struck through: voice chat off / muted"""
    d = seg(x, y, 12, 14, 52, 54)
    if d < 2.2:
        return True
    return d > 4.6 and headset(x, y)


def padlock(x, y):
    """a padlock: a private game"""
    if box(x, y, 18, 30, 46, 51, 3) < 0:
        return circle(x, y, 32, 38, 3.5) > 0 and not (abs(x - 32) < 1.6 and 38 < y < 46)
    ring = abs(math.hypot(x - 32, y - 24) - 9)
    return ring < 2.4 and (y < 24 or abs(x - 32) > 7.5) and y < 31


def trade(x, y):
    """two arrows passing each other: an equipment trade is offered (co-op HUD)"""
    if seg(x, y, 16, 24, 42, 24) < 2.6 or poly(x, y, [(40, 15), (52, 24), (40, 33)]):   # upper arrow, to the right
        return True
    return seg(x, y, 22, 40, 48, 40) < 2.6 or poly(x, y, [(24, 31), (12, 40), (24, 49)])  # lower arrow, to the left


# ---- Friends list rows (PC lacks these four; the PS2 / Xbox pictures differ): an online friend, a friend request
# received / sent, a game invite received. Same frame as the browser columns. ----
def person(x, y, cx):
    if circle(x, y, cx, 22, 7.5) < 0:
        return True
    return math.hypot(x - cx, (y - 52) * 1.1) < 15 and y < 50


def friend_online(x, y):
    return person(x, y, 32)


def request_received(x, y):
    """a person and an arrow coming in: someone asked to be your friend"""
    if person(x, y, 24):
        return True
    return seg(x, y, 54, 34, 44, 34) < 2.4 or poly(x, y, [(45, 26), (37, 34), (45, 42)])


def request_sent(x, y):
    """a person and an arrow going out: your request waits for an answer"""
    if person(x, y, 24):
        return True
    return seg(x, y, 37, 34, 47, 34) < 2.4 or poly(x, y, [(46, 26), (54, 34), (46, 42)])


def game_invite(x, y):
    """an envelope: a friend invited you to their game"""
    if abs(box(x, y, 12, 20, 52, 46, 1)) < 1.8:
        return True
    return (seg(x, y, 12, 20, 32, 35) < 1.8 or seg(x, y, 52, 20, 32, 35) < 1.8) and box(x, y, 12, 20, 52, 46) < 0


# ---- Vita: the touch remap page's diagrams (front / rear, the assigned zone highlighted) ----
def vita_zone(rear):
    """Options > Touch controls: the rear panel (the whole pad lit: a tap there is Facing) or the front (the top
    corners lit: the GPS and REPORT icons), ui/vita_touch.h"""
    w, h = 128, 80
    body = (6, 12, 122, 68)
    screen = (30, 18, 98, 62)

    def shade(x, y):
        d = box(x, y, *body, 22)
        if d > 0:
            return CLEAR
        if d > -2.5:
            return WHITE
        if rear:
            if box(x, y, 24, 18, 104, 62, 6) < 0:
                return FOCUS
            if circle(x, y, 64, 15, 1.6) < 0:          # camera
                return WHITE
            return (40, 34, 30, 255)
        s = box(x, y, *screen, 2)
        if s < 0:
            if s > -1.5:
                return WHITE
            sx = (x - screen[0]) / (screen[2] - screen[0])
            sy = (y - screen[1]) / (screen[3] - screen[1])
            if sy < 0.3 and (sx < 0.18 or sx >= 0.82):
                return FOCUS
            return (30, 40, 50, 255)
        if circle(x, y, 19, 30, 5) < 0 or circle(x, y, 109, 30, 5) < 0:   # the sticks' place
            return (110, 100, 90, 255)
        return (40, 34, 30, 255)
    return w, h, render(w, h, shade)


# ---- Vita button prompts: L / R, Select / Start and the rear touchpad (L3, the Facing tap), white glyphs in
# 128-pixel cells (the glyph 112 x 112 at (8, 8) of its cell; 4 cells a row): 0 L, 1 R, 2 Select, 3 Start, 4 the
# rear panel; 5..7 are empty (the GPS / REPORT prompts are the icons themselves, vita_touch_icons.py) ----
def vita_glyph(cell, x, y):
    """the glyph's coverage at (x, y) of a 112 x 112 glyph box: True = white, False = clear"""
    if cell in (0, 1):                                    # the shoulder buttons: a rounded tab, the letter cut out
        right = cell == 1
        gx = 112 - x if right else x
        if box(gx, y, 8, 18, 104, 94, 12) > 0:
            return False
        if gx < 44 and y < 54 and math.hypot(gx - 44, y - 54) > 36:   # the outer top corner, rounded wide
            return False
        letter = text_lines('R' if right else 'L', 41, 34, 36)
        return not strokes(x, y, letter, 9)
    if cell in (2, 3):                                    # Select / Start: the Vita's small pill with its label
        label = 'SELECT' if cell == 2 else 'START'
        size = 15
        lines = text_lines(label, 56 - text_width(label, size) / 2, 24, size)
        if strokes(x, y, lines, 3.6):
            return True
        return box(x, y, 26, 58, 86, 82, 12) < 0
    if cell != 4:
        return False
    body = box(x, y, 2, 16, 110, 96, 28)
    if body > 0:
        return False
    if body > -4:
        return True
    return box(x, y, 16, 28, 96, 84, 6) < 0


def vita_prompts():
    w, h = 512, 256

    def shade(x, y):
        cell = int(x // 128) + 4 * int(y // 128)
        gx, gy = x % 128 - 8, y % 128 - 8
        if cell > 7 or not (0 <= gx < 112 and 0 <= gy < 112):
            return CLEAR
        return WHITE if vita_glyph(cell, gx, gy) else CLEAR
    return w, h, render(w, h, shade)


# ---- Options > Controls > View Controls: a plain controller and a Vita (the releases show a DualShock 2 or an Xbox
# pad; the page labels each action with the active device's own button glyph) ----
BODY = (58, 56, 54, 255)
BODY_EDGE = (200, 190, 168, 255)
PART = (34, 33, 32, 255)
PART_EDGE = (150, 142, 128, 255)


def controller():
    w, h = 256, 160

    def grip(x, y):
        return min(circle(x, y, 62, 108, 40), circle(x, y, 194, 108, 40),
                   box(x, y, 34, 40, 222, 122, 30))

    def shade(x, y):
        # the shoulder buttons behind the body
        for x0, x1 in ((40, 92), (164, 216)):
            for y0 in (14, 26):
                d = box(x, y, x0, y0, x1, y0 + 16, 6)
                if d < 0 and grip(x, y) > 0:
                    return PART_EDGE if d > -2 else PART
        d = grip(x, y)
        if d > 0:
            return CLEAR
        if d > -2.5:
            return BODY_EDGE
        # D-pad
        dp = min(box(x, y, 52, 56, 64, 88, 2), box(x, y, 42, 66, 74, 78, 2))
        if dp < 0:
            return PART_EDGE if dp > -1.5 else PART
        # face buttons
        for cx, cy in ((196, 56), (180, 72), (212, 72), (196, 88)):
            c = circle(x, y, cx, cy, 7)
            if c < 0:
                return PART_EDGE if c > -1.5 else PART
        # sticks
        for cx in (96, 160):
            c = circle(x, y, cx, 98, 14)
            if c < 0:
                return PART_EDGE if c > -2 or circle(x, y, cx, 98, 7) < 0 else PART
        # Select / Start
        for cx in (112, 144):
            c = box(x, y, cx - 9, 66, cx + 9, 74, 4)
            if c < 0:
                return PART_EDGE if c > -1.5 else PART
        return BODY
    return w, h, render(w, h, shade)


def vita():
    w, h = 256, 160

    def shade(x, y):
        for x0, x1 in ((22, 74), (182, 234)):             # L / R on the top edge
            d = box(x, y, x0, 26, x1, 44, 8)
            if d < 0 and box(x, y, 8, 34, 248, 136, 46) > 0:
                return PART_EDGE if d > -2 else PART
        d = box(x, y, 8, 34, 248, 136, 46)
        if d > 0:
            return CLEAR
        if d > -2.5:
            return BODY_EDGE
        sd = box(x, y, 70, 46, 186, 124, 3)               # the screen
        if sd < 0:
            return BODY_EDGE if sd > -2 else (28, 36, 44, 255)
        dp = min(box(x, y, 34, 58, 42, 82, 2), box(x, y, 26, 66, 50, 74, 2))
        if dp < 0:
            return PART_EDGE if dp > -1.5 else PART
        for cx, cy in ((222, 58), (210, 70), (234, 70), (222, 82)):
            c = circle(x, y, cx, cy, 5.5)
            if c < 0:
                return PART_EDGE if c > -1.5 else PART
        for cx in (44, 212):                               # the sticks
            c = circle(x, y, cx, 104, 9)
            if c < 0:
                return PART_EDGE if c > -2 else PART
        for cx in (204, 224):                              # Select / Start
            c = box(x, y, cx - 7, 114, cx + 7, 120, 3)
            if c < 0:
                return PART_EDGE
        return BODY
    return w, h, render(w, h, shade)


ART = {
    'option-button': lambda: button(False), 'option-button-focus': lambda: button(True),
    'option-selector': lambda: selector(False), 'option-selector-focus': lambda: selector(True),
    'option-track': lambda: track(False), 'option-track-focus': lambda: track(True),
    'option-cursor': lambda: slider_cursor(False), 'option-cursor-focus': lambda: slider_cursor(True),
    'option-box': lambda: check_box(False, False), 'option-box-focus': lambda: check_box(True, False),
    'option-checked': lambda: check_box(False, True), 'option-checked-focus': lambda: check_box(True, True),
    'edit-grid': edit_grid, 'edit-cursor': edit_cursor,
    'browser-voice': lambda: browser_icon(voice_on), 'browser-voice-off': lambda: browser_icon(voice_off),
    'browser-lock': lambda: browser_icon(padlock), 'trade-available': lambda: browser_icon(trade),
    'friend-online': lambda: browser_icon(friend_online),
    'friend-request-received': lambda: browser_icon(request_received),
    'friend-request-sent': lambda: browser_icon(request_sent),
    'game-invite-received': lambda: browser_icon(game_invite),
    'vita-touch-rear': lambda: vita_zone(True), 'vita-touch-front': lambda: vita_zone(False),
    'controller': controller, 'controller-vita': vita,
    'vita-prompts': vita_prompts,
}

if __name__ == '__main__':
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    out = sys.argv[1]
    for name in sys.argv[2:] or ART:
        w, h, pixels = ART[name]()
        write_png(os.path.join(out, name + '.png'), w, h, pixels)
