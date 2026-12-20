#!/usr/bin/env python3
"""Traces the WarriorSpy badge's soldier from the owner's reference picture (a 1774 x 887 PNG: the badge is its upper
circle) and writes the outlines as SVG path data in the badge's own 512-unit space (soldier_paths.py, which brand.py
draws). Needs numpy, scipy and Pillow (a private venv is fine); brand.py and render.py need none of them.

    badge_trace.py REFERENCE.png [--out soldier_paths.py]

badge_check.py measures the result against the reference and writes the comparison pictures.

How it works: the picture's "yellowness" (0 black ... 1 the badge's yellow) is a smooth field whose 0.5 level is the
edge of every yellow shape with sub-pixel accuracy. The ring's edges give the badge's centre and radii; marching
squares follows the 0.5 level inside the disc; each closed outline is cut at its corners and every run between two
corners is fitted with straight lines and cubic Bezier curves (Schneider's least-squares fit) to within TOLERANCE
reference pixels. The small version (64 px and below) is traced the same way from the mask after closing gaps
narrower than SMALL_GAP (the finger lines, the magazine's line) and filling holes smaller than SMALL_HOLE (the
front sight's and the flash hider's): the same silhouette without the details that only smear at those sizes."""
import argparse
import math
from pathlib import Path

import numpy as np
from PIL import Image
from scipy import ndimage as ndi

TOLERANCE = 0.30        # curve fit error, reference pixels (the badge is about 620 pixels across there)
LINE_TOLERANCE = 0.30   # a run that stays this close to its chord becomes a straight line
CORNER_ANGLE = 26.0     # degrees of turn that make a corner ...
CORNER_REACH = 5.0      # ... measured between the points this many pixels along the outline on each side
CORNER_NEAR = 2.0       # the reach of the close-up measurement
CORNER_SHARE = 0.55     # share of the turn that must show in the close-up
DISC_R = 230.0          # the badge's black disc in its 512-unit space (brand.DISC_R): the reference's disc maps onto it
SMALL_GAP = 5.2         # small version: black gaps narrower than this close (reference pixels)
SMALL_HOLE = 200.0      # small version: black holes smaller than this are filled (square pixels)
FINE = 3                # the small version's mask is worked on at this many times the reference's resolution
MIN_AREA = 6.0          # outlines smaller than this (square pixels) are picture noise


# --- the reference: yellowness field, circle -------------------------------------------------------------------

def load(path):
    return np.asarray(Image.open(path).convert('RGBA')).astype(float)


def badge_yellow(rgba, centre, disc_r):
    """The ring's colour: the median of the clearly yellow pixels just outside the disc."""
    h, w = rgba.shape[:2]
    yy, xx = np.mgrid[0:h, 0:w]
    rad = np.hypot(xx - centre[0], yy - centre[1])
    r, g, b, a = (rgba[..., i] for i in range(4))
    ring = (rad > disc_r + 5) & (rad < disc_r + 15) & (r > 200) & (g > 140) & (b < 80) & (a > 250)
    return np.median(rgba[ring][:, :3], axis=0)


def yellowness(rgba, yellow):
    """0 for black (and for grey / white / transparent), 1 for the badge's yellow, linear in between, so a pixel
    half covered by yellow reads 0.5."""
    r, g, b, a = (rgba[..., i] for i in range(4))
    full = yellow[0] + yellow[1] - 2 * yellow[2]
    return np.clip((r + g - 2 * b) / full, 0, 1) * (a / 255)


def fit_circle(points):
    p = np.asarray(points)
    lhs = np.c_[2 * p[:, 0], 2 * p[:, 1], np.ones(len(p))]
    sol = np.linalg.lstsq(lhs, (p ** 2).sum(1), rcond=None)[0]
    centre = sol[:2]
    return centre, math.sqrt(sol[2] + centre @ centre)


def measure_badge(rgba, field, guess=(878.0, 320.0), guess_r=278.0):
    """Centre and radii (disc, ring's outer edge, the rim's outer edge) from edge points on rays. The reference's
    circle is not exact (two flat spots about 5 pixels deep), so the radii are medians and the centre comes from
    the rays that agree with them; rays into the wordmark below the badge are left out."""
    centre = np.array(guess, float)
    alpha = rgba[..., 3] / 255
    radii = None
    for _ in range(3):
        inner, outer, rim = [], [], []
        for ang in np.arange(0, 360, 0.5):
            t = math.radians(ang)
            rr = np.arange(guess_r - 25, guess_r + 50, 0.25)
            xs, ys = centre[0] + rr * math.cos(t), centre[1] - rr * math.sin(t)
            if ys.max() > centre[1] + guess_r - 3:
                continue
            v = ndi.map_coordinates(field, [ys, xs], order=1)
            al = ndi.map_coordinates(alpha, [ys, xs], order=1)
            solid = np.nonzero(al > 0.5)[0]
            if not len(solid):
                continue
            k = solid[-1]
            yellow = np.nonzero(v[:k] > 0.5)[0]
            if not len(yellow):
                continue
            ko = yellow[-1]
            j = ko
            while j > 0 and v[j] > 0.5:
                j -= 1
            if j == 0 or rr[ko] - rr[j] < 8:
                continue
            fi = (0.5 - v[j]) / (v[j + 1] - v[j])
            fo = (v[ko] - 0.5) / (v[ko] - v[ko + 1])
            inner.append((xs[j] + fi * (xs[j + 1] - xs[j]), ys[j] + fi * (ys[j + 1] - ys[j])))
            outer.append((xs[ko] + fo * (xs[ko + 1] - xs[ko]), ys[ko] + fo * (ys[ko + 1] - ys[ko])))
            rim.append((xs[k], ys[k]))
        inner, outer, rim = (np.array(p) for p in (inner, outer, rim))
        dist = np.hypot(*(inner - centre).T)
        good = np.abs(dist - np.median(dist)) < 1.0
        centre, _ = fit_circle(inner[good])
        radii = tuple(float(np.median(np.hypot(*(p - centre).T))) for p in (inner, outer, rim))
    return centre, radii


# --- marching squares ------------------------------------------------------------------------------------------

# cell corners: 1 top left, 2 top right, 4 bottom right, 8 bottom left; edges T R B L
SEGMENTS = {1: ['LT'], 2: ['TR'], 3: ['LR'], 4: ['RB'], 6: ['TB'], 7: ['LB'], 8: ['LB'], 9: ['TB'], 11: ['RB'],
            12: ['LR'], 13: ['TR'], 14: ['LT']}


def contours(field, level=0.5):
    """Closed outlines of field >= level as arrays of (x, y) in pixel-index coordinates (a pixel's centre is its
    index). The field must be below level on its border."""
    inside = field >= level
    code = (inside[:-1, :-1] * 1 + inside[:-1, 1:] * 2 + inside[1:, 1:] * 4 + inside[1:, :-1] * 8)
    links = {}

    def edge(kind, i, j):
        return ('h', i, j) if kind == 'T' else ('h', i + 1, j) if kind == 'B' else \
               ('v', i, j) if kind == 'L' else ('v', i, j + 1)

    for i, j in zip(*np.nonzero((code > 0) & (code < 15))):
        c = int(code[i, j])
        if c in (5, 10):
            mid = field[i:i + 2, j:j + 2].mean() >= level
            segs = (['TR', 'LB'] if mid else ['LT', 'RB']) if c == 5 else (['LT', 'RB'] if mid else ['TR', 'LB'])
        else:
            segs = SEGMENTS[c]
        for a, b in segs:
            ea, eb = edge(a, i, j), edge(b, i, j)
            links.setdefault(ea, []).append(eb)
            links.setdefault(eb, []).append(ea)

    def point(e):
        kind, i, j = e
        if kind == 'h':
            a, b = field[i, j], field[i, j + 1]
            return (j + (level - a) / (b - a), float(i))
        a, b = field[i, j], field[i + 1, j]
        return (float(j), i + (level - a) / (b - a))

    loops = []
    seen = set()
    for start in links:
        if start in seen:
            continue
        loop = [start]
        seen.add(start)
        prev, cur = None, start
        while True:
            nxt = [e for e in links[cur] if e != prev]
            step = nxt[0] if nxt[0] not in seen or len(nxt) == 1 else nxt[-1]
            if step in seen:
                break
            seen.add(step)
            loop.append(step)
            prev, cur = cur, step
        loops.append(np.array([point(e) for e in loop]))
    return loops


def area(poly):
    x, y = poly[:, 0], poly[:, 1]
    return 0.5 * float(np.sum(x * np.roll(y, -1) - np.roll(x, -1) * y))


# --- corners and curve fitting ---------------------------------------------------------------------------------
# An outline is cut at its corners. Each run between two corners is split into straight stretches and curved ones;
# a straight stretch becomes one line (least squares), a curved one cubic Bezier pieces. The reference's corners are
# slightly rounded by its resolution: where the two edges meeting at a corner cross close to it, the corner is drawn
# sharp at their crossing point; a tip too pointed for that, and the end of every thin line (finger lines), keeps
# its small rounded cap.

STEP = 0.5              # spacing of the outline samples, pixels
TRIM = 2.0              # pixels next to a corner that are left out when its edges are measured
SHARP_MAX = 1.6         # a corner is drawn sharp when its edges cross within this distance of the outline
MIN_STRAIGHT = 9.0      # a stretch inside a run at least this long (pixels) that stays within
STRAIGHT_TOLERANCE = 0.16   # this of its own line becomes a line ...
BOW_MAX = 0.06          # ... unless it bows by more than this (a piece of a gentle arc, not a line)
SHORT_RUN = 6.0         # a run between two corners closer than this is fitted as it is ...
SHORT_LINE = 0.5        # ... or is a straight edge when it stays this close to its chord
ABSORB = 6              # samples: a leftover this short between a line and a corner belongs to the line
CURVE_REACH = 6.0       # pixels of a curved stretch that give its direction at a corner
TIP_REACH = 8.0         # a tip: the outline turns by TIP_ANGLE between the points this far along it on each
TIP_ANGLE = 120.0       # side, and those two points are no more than TIP_WIDTH apart
TIP_WIDTH = 4.5
TIP_TRIM = 4.0          # pixels on each side of a tip that its rounded cap covers


def resample(poly, step=STEP):
    """The closed outline as points step apart along it."""
    closed = np.vstack([poly, poly[:1]])
    seg = np.hypot(*np.diff(closed, axis=0).T)
    s = np.concatenate([[0], np.cumsum(seg)])
    n = max(8, int(round(s[-1] / step)))
    at = np.linspace(0, s[-1], n, endpoint=False)
    return np.c_[np.interp(at, s, closed[:, 0]), np.interp(at, s, closed[:, 1])]


def turn(p, k):
    """Degrees the outline turns at each point, measured between the chords to the points k samples away."""
    ahead = np.roll(p, -k, axis=0) - p
    back = p - np.roll(p, k, axis=0)
    return np.degrees(np.abs(np.arctan2(ahead[:, 0] * back[:, 1] - ahead[:, 1] * back[:, 0], (ahead * back).sum(1))))


def find_corners(p):
    """Indices of the corners: the outline turns by CORNER_ANGLE or more around the point (CORNER_REACH on each
    side) and most of that turn happens right at it (within CORNER_NEAR), which a round bend does not do."""
    n = len(p)
    far = turn(p, max(2, min(int(round(CORNER_REACH / STEP)), n // 6)))
    k = max(1, min(int(round(CORNER_NEAR / STEP)), n // 12))
    near = turn(p, k)
    corners = []
    for i in np.argsort(-near):
        if near[i] < CORNER_ANGLE * CORNER_SHARE:
            break
        if far[i] >= CORNER_ANGLE and near[i] >= CORNER_SHARE * far[i] and \
                all(min((i - c) % n, (c - i) % n) > k for c in corners):
            corners.append(int(i))
    # the ends of thin lines (finger lines and the like): one joint each, whatever corners their few pixels show
    tips = find_tips(p)
    reach = int(TIP_TRIM / STEP) + 2
    corners = [c for c in corners if all(min((c - t) % n, (t - c) % n) > reach for t in tips)]
    return sorted([(c, False) for c in corners] + [(t, True) for t in tips])


def find_tips(p):
    """Indices where the outline doubles back on itself around something at most TIP_WIDTH wide."""
    n = len(p)
    k = int(TIP_REACH / STEP)
    if n < 6 * k:
        return []
    far = turn(p, k)
    width = np.hypot(*(np.roll(p, -k, axis=0) - np.roll(p, k, axis=0)).T)
    tips = []
    for i in np.argsort(-far):
        if far[i] < TIP_ANGLE:
            break
        if width[i] <= TIP_WIDTH and all(min((i - t) % n, (t - i) % n) > 2 * k for t in tips):
            tips.append(int(i))
    return tips


def bezier(ctrl, t):
    t = np.asarray(t)[:, None]
    return ((1 - t) ** 3 * ctrl[0] + 3 * (1 - t) ** 2 * t * ctrl[1] + 3 * (1 - t) * t ** 2 * ctrl[2] +
            t ** 3 * ctrl[3])


def fit_one(pts, t, tan0, tan1):
    """Least-squares cubic through the end points (Schneider). tan0 / tan1: the direction the curve leaves its
    first / last point in, or None to leave that end free."""
    p0, p3 = pts[0], pts[-1]
    b0, b1, b2, b3 = (1 - t) ** 3, 3 * (1 - t) ** 2 * t, 3 * (1 - t) * t ** 2, t ** 3
    rest = pts - ((b0 + b1)[:, None] * p0 + (b2 + b3)[:, None] * p3)      # = b1 (P1 - P0) + b2 (P2 - P3)
    cols = []
    for basis, tan in ((b1, tan0), (b2, tan1)):
        if tan is None:
            cols.append(np.c_[basis, np.zeros_like(basis)].reshape(-1))
            cols.append(np.c_[np.zeros_like(basis), basis].reshape(-1))
        else:
            cols.append((basis[:, None] * tan).reshape(-1))
    sol = np.linalg.lstsq(np.array(cols).T, rest.reshape(-1), rcond=None)[0]
    chord = float(np.hypot(*(p3 - p0)))
    arms = []
    at = 0
    for tan, toward in ((tan0, p3 - p0), (tan1, p0 - p3)):
        if tan is None:
            arm = sol[at:at + 2]
            at += 2
            if np.hypot(*arm) > 3 * chord or arm @ toward < 0 and np.hypot(*arm) > 0.5 * chord:
                arm = toward / 3
        else:
            length = sol[at]
            at += 1
            if not 1e-3 * chord <= length <= 3 * chord:
                length = chord / 3
            arm = tan * length
        arms.append(arm)
    return np.array([p0, p0 + arms[0], p3 + arms[1], p3])


def reparameterise(ctrl, pts, t):
    d1 = 3 * (ctrl[1:] - ctrl[:-1])
    d2 = 2 * (d1[1:] - d1[:-1])
    out = t.copy()
    for i, (u, p) in enumerate(zip(t, pts)):
        q = bezier(ctrl, [u])[0]
        q1 = (1 - u) ** 2 * d1[0] + 2 * (1 - u) * u * d1[1] + u ** 2 * d1[2]
        q2 = (1 - u) * d2[0] + u * d2[1]
        den = (q1 * q1).sum() + ((q - p) * q2).sum()
        if abs(den) > 1e-12:
            out[i] = min(1.0, max(0.0, u - ((q - p) * q1).sum() / den))
    return out


def unit(v):
    n = float(np.hypot(*v))
    return v / n if n > 1e-9 else np.array([1.0, 0.0])


def cross(a, b):
    return float(a[0] * b[1] - a[1] * b[0])


def chord_offsets(pts):
    """Distance of every point from the line through the first and the last."""
    chord = pts[-1] - pts[0]
    length = float(np.hypot(*chord))
    if length < 1e-9:
        return np.hypot(*(pts - pts[0]).T)
    return np.abs((pts[:, 0] - pts[0, 0]) * chord[1] - (pts[:, 1] - pts[0, 1]) * chord[0]) / length


def fit_run(pts, tan0, tan1, tol, out):
    """Appends ('L', end) / ('C', c1, c2, end) pieces for the open run pts to out. tan0 points along the run at
    its start, tan1 back along it at its end; None leaves that end's direction free."""
    if len(pts) < 2:
        return
    along = unit(pts[-1] - pts[0])
    if len(pts) < 4 or chord_offsets(pts).max() <= min(tol, LINE_TOLERANCE) and \
            all(t is None or cross(t, along) ** 2 < 0.004 for t in (tan0, tan1)):
        out.append(('L', pts[-1]))
        return
    seg = np.hypot(*np.diff(pts, axis=0).T)
    t = np.concatenate([[0], np.cumsum(seg)]) / seg.sum()
    split = len(pts) // 2
    for _ in range(6):
        ctrl = fit_one(pts, t, tan0, tan1)
        err = ((bezier(ctrl, t) - pts) ** 2).sum(1)
        split = int(np.argmax(err))
        worst = float(err[split])
        if worst <= tol * tol:
            out.append(('C', ctrl[1], ctrl[2], ctrl[3]))
            return
        if worst > 25 * tol * tol:
            break
        t = reparameterise(ctrl, pts, t)
    if len(pts) < 8:
        out.append(('C', ctrl[1], ctrl[2], ctrl[3]))
        return
    split = min(max(split, 3), len(pts) - 4)
    lo, hi = max(0, split - 5), min(len(pts) - 1, split + 5)
    mid = unit(pts[lo] - pts[hi])
    fit_run(pts[:split + 1], tan0, mid, tol, out)
    fit_run(pts[split:], -mid, tan1, tol, out)


def line_through(pts):
    """Least-squares line: (a point on it, its direction along the run, the largest distance of a point)."""
    c = pts.mean(0)
    if len(pts) < 3:
        d = unit(pts[-1] - pts[0])
    else:
        _, _, vt = np.linalg.svd(pts - c)
        d = vt[0]
        if d @ (pts[-1] - pts[0]) < 0:
            d = -d
    off = np.abs((pts[:, 0] - c[0]) * d[1] - (pts[:, 1] - c[1]) * d[0])
    return c, d, float(off.max())


def corner_tangent(pts, gap):
    """Direction a curved stretch has at a corner gap pixels before its first sample: parabolas through its first
    few pixels, their slope taken back to the corner. None when there is too little of it to tell."""
    m = min(len(pts), int(CURVE_REACH / STEP) + 1)
    if m < 8:
        return None
    s = gap + np.concatenate([[0], np.cumsum(np.hypot(*np.diff(pts[:m], axis=0).T))])
    return unit(np.array([np.polyfit(s, pts[:m, 0], 2)[1], np.polyfit(s, pts[:m, 1], 2)[1]]))


def sagitta(pts):
    """How far a stretch bows away from its chord as a whole (a parabola through its offsets): near zero for a
    straight edge however noisy, clearly more for a piece of a gentle arc."""
    chord = pts[-1] - pts[0]
    length = float(np.hypot(*chord))
    along = (pts - pts[0]) @ chord / length
    off = ((pts[:, 0] - pts[0, 0]) * chord[1] - (pts[:, 1] - pts[0, 1]) * chord[0]) / length
    return abs(float(np.polyfit(along - length / 2, off, 2)[0])) * (length / 2) ** 2


def straight_stretches(pts):
    """Index ranges (first, last) of the straight stretches of at least MIN_STRAIGHT in an open run, in order,
    not overlapping. A stretch that is as long as STRAIGHT_TOLERANCE allows only because it is part of a gentle
    arc (it bows by more than BOW_MAX) is not one, and nothing inside it is searched again."""
    need = int(MIN_STRAIGHT / STEP)
    found = []

    def search(a, b):
        if b - a < need:
            return
        best = None
        i = a
        while i + need <= b:
            j = i + need
            if chord_offsets(pts[i:j + 1]).max() <= STRAIGHT_TOLERANCE:
                step = need
                while step >= 1:
                    while j + step <= b and line_through(pts[i:j + step + 1])[2] <= STRAIGHT_TOLERANCE:
                        j += step
                    step //= 2
                if best is None or j - i > best[1] - best[0]:
                    best = (i, j)
                i = j if j - i > 4 * need else i + 2
            else:
                i += 2
        if best:
            i, j = best
            cut = max(2, (j - i) // 10)
            if sagitta(pts[i + cut:j - cut + 1]) <= BOW_MAX:
                found.append((i + (cut if i > a else 0), j - (cut if j < b else 0)))
            search(a, i)
            search(j, b)

    search(0, len(pts) - 1)
    return sorted(found)


class Part:
    """One line or curved stretch of a run: its points, end points and end directions (both along the run; None
    where a curve's direction is left to the fit)."""

    def __init__(self, pts, line):
        self.pts = pts
        self.line = line
        if line:
            c, d, _ = line_through(pts)
            self.at, self.t0, self.t1 = c, d, d
            self.start, self.end = self.onto(pts[0]), self.onto(pts[-1])
        else:
            self.start, self.end = pts[0], pts[-1]
            self.t0 = self.t1 = None

    def onto(self, q):
        """The point of this line nearest to q."""
        return self.at + self.t0 * ((q - self.at) @ self.t0)


def crossing(p, d, q, e):
    """Where the lines p + u d and q + v e meet, or None when they are nearly parallel."""
    den = cross(d, e)
    if abs(den) < 0.17:
        return None
    return p + d * (cross(q - p, e) / den)


def parts_of(core, head, tail, tip_head=False, tip_tail=False):
    """Splits a run into lines and curves. core: its samples away from the corners (lines are measured on these);
    head / tail: the samples next to the corners, which a curved first / last part also follows, except at a tip,
    where the part ends with the core and a rounded cap takes over."""
    if len(core) >= 4 and line_through(core)[2] <= LINE_TOLERANCE:
        return [Part(core, True)]
    last = len(core) - 1
    parts = []
    at = 0
    for a, b in straight_stretches(core) if len(core) >= 4 else []:
        if a - at >= (4 if parts else ABSORB):
            parts.append(Part(core[at:a + 1], False))
            at = a
        line = Part(core[a:b + 1], True)
        line.start = line.onto(core[at])        # a leftover too short for a curve of its own joins the line
        parts.append(line)
        at = b
    if last - at >= ABSORB or not parts:
        parts.append(Part(core[at:], False))
    elif last > at:
        parts[-1].end = parts[-1].onto(core[last])
    # a curved part at a corner: its direction there comes from its samples clear of the corner's rounding; when
    # it is too short for that it follows every sample up to the corner instead
    gap = len(head) * STEP
    first, final = parts[0], parts[-1]
    if not first.line and tip_head:
        first.t0 = corner_tangent(first.pts, 0)
    elif not first.line:
        first.t0 = corner_tangent(first.pts, gap)
        if first.t0 is None:
            first.pts = np.vstack([head, first.pts])
        else:
            first.pts = np.vstack([head[:1], first.pts])
    if not final.line and tip_tail:
        back = corner_tangent(final.pts[::-1], 0)
        final.t1 = None if back is None else -back
    elif not final.line:
        back = corner_tangent(final.pts[::-1], len(tail) * STEP)
        if back is None:
            final.pts = np.vstack([final.pts, tail])
        else:
            final.t1 = -back
            final.pts = np.vstack([final.pts, tail[-1:]])
    # a curve next to a line starts on the line and leaves along it; two lines meet where they cross
    for prev, nxt in zip(parts, parts[1:]):
        if prev.line and not nxt.line:
            nxt.start, nxt.t0 = prev.end, prev.t1
        elif nxt.line and not prev.line:
            prev.end, prev.t1 = nxt.start, nxt.t0
        elif prev.line and nxt.line:
            hit = crossing(prev.end, prev.t1, nxt.start, nxt.t0)
            if hit is None or np.hypot(*(hit - prev.end)) > 2:
                hit = (prev.end + nxt.start) / 2
            prev.end = nxt.start = hit
    return parts


def emit(part, start, end, tol, out):
    if part.line:
        out.append(('L', end))
    else:
        fit_run(np.array([start, *part.pts[1:-1], end]), part.t0, None if part.t1 is None else -part.t1, tol, out)


def fit_outline(poly, tol=TOLERANCE):
    """One closed outline as (start point, pieces)."""
    p = resample(poly)
    n = len(p)
    corners = find_corners(p)
    if not corners:
        # a smooth closed shape: cut it at four points and keep the direction across each cut
        cuts = [0, n // 4, n // 2, 3 * n // 4]
        pieces = []
        for a, b in zip(cuts, cuts[1:] + [n]):
            run = p[np.arange(a, b + 1) % n]
            t0 = unit(p[(a + 5) % n] - p[(a - 5) % n])
            t1 = unit(p[(b - 5) % n] - p[(b + 5) % n])
            fit_run(run, t0, t1, tol, pieces)
        return p[0], pieces
    runs = []
    for (a, tip_a), (b, tip_b) in zip(corners, corners[1:] + [(corners[0][0] + n, corners[0][1])]):
        full = p[np.arange(a, b + 1) % n]
        steps = len(full) - 1
        if steps * STEP < SHORT_RUN and not (tip_a or tip_b):
            # between two close corners: a straight edge unless the outline clearly bends
            short = Part(full, chord_offsets(full).max() <= SHORT_LINE)
            if short.line:
                short.at, short.t0 = full[0], unit(full[-1] - full[0])
                short.t1, short.start, short.end = short.t0, full[0], full[-1]
            runs.append((full, [short], 0, 0, tip_a))
            continue
        head, tail = (int((TIP_TRIM if tip else TRIM) / STEP) for tip in (tip_a, tip_b))
        if head + tail > steps - 4:
            head, tail = (int(v * max(0, steps - 4) / (head + tail)) for v in (head, tail))
        parts = parts_of(full[head:len(full) - tail], full[:head], full[len(full) - tail:], tip_a, tip_b)
        runs.append((full, parts, head, tail, tip_a))
    # the joint at each run's start: a point, or None for a rounded cap (two lines that cross too far out, a tip)
    joints = []
    for i, (full, parts, _, _, tip) in enumerate(runs):
        before, after, corner = runs[i - 1][1][-1], parts[0], full[0]
        if before.line and after.line:
            hit = crossing(before.end, before.t1, after.start, after.t0)
            joints.append(hit if hit is not None and np.hypot(*(hit - corner)) <= SHARP_MAX else None)
        elif tip:
            joints.append(None)
        elif before.line or after.line:
            joints.append((before if before.line else after).onto(corner))
        else:
            joints.append(corner)
    pieces = []
    first = joints[0] if joints[0] is not None else runs[0][1][0].start
    for i, (full, parts, _, tail, _) in enumerate(runs):
        j = (i + 1) % len(runs)
        for k, part in enumerate(parts):
            start = joints[i] if k == 0 and joints[i] is not None else part.start
            end = joints[j] if k == len(parts) - 1 and joints[j] is not None else part.end
            emit(part, start, end, tol, pieces)
        if joints[j] is None:
            nxt_full, nxt_parts, nxt_head = runs[j][:3]
            cap = np.array([parts[-1].end, *full[len(full) - tail:], *nxt_full[1:nxt_head], nxt_parts[0].start])
            leave = nxt_parts[0].t0
            if np.hypot(*(cap[-1] - cap[0])) > 1e-6:
                fit_run(cap, parts[-1].t1, None if leave is None else -leave, tol, pieces)
    return first, pieces


def merge_lines(start, pieces, tol=0.12):
    """Joins neighbouring straight pieces that lie on one line."""
    out = []
    pen = start
    anchor = start
    for piece in pieces:
        if piece[0] == 'L' and out and out[-1][0] == 'L':
            a, b, c = anchor, out[-1][1], piece[1]
            chord = c - a
            length = float(np.hypot(*chord))
            if length > 1e-9 and abs((b[0] - a[0]) * chord[1] - (b[1] - a[1]) * chord[0]) / length <= tol and \
                    (b - a) @ chord > 0 and (c - b) @ chord > 0:
                out[-1] = piece
                pen = piece[-1]
                continue
        anchor = pen
        out.append(piece)
        pen = piece[-1]
    return out


# --- the two versions ------------------------------------------------------------------------------------------

def disc_mask(shape, centre, r):
    yy, xx = np.mgrid[0:shape[0], 0:shape[1]]
    return np.hypot(xx - centre[0], yy - centre[1]) <= r


def soldier_field(field, centre, disc_r):
    """The yellowness with the ring (and everything outside the disc) removed: the soldier never touches the ring,
    so the ring is the connected yellow area that reaches outside the disc."""
    labels, _ = ndi.label(field > 0.5)
    outside = ~disc_mask(field.shape, centre, disc_r + 4)
    ring = np.unique(labels[outside & (labels > 0)])
    out = field.copy()
    gone = np.isin(labels, ring) | outside
    # also clear the ring's soft inner edge (pixels below 0.5 that touch it)
    gone = ndi.binary_dilation(gone, iterations=2) & (np.isin(labels, ring) | (labels == 0))
    out[gone] = 0
    return out


def small_field(field):
    """The soldier's mask for small sizes, FINE times finer than field: gaps narrower than SMALL_GAP closed, holes
    smaller than SMALL_HOLE filled. Away from what that changed it is field itself, so the outlines stay the same
    as the full version's."""
    soft = ndi.zoom(field, FINE, order=1)
    fine = soft > 0.5
    r = SMALL_GAP / 2 * FINE
    yy, xx = np.mgrid[-int(r) - 1:int(r) + 2, -int(r) - 1:int(r) + 2]
    disk = np.hypot(xx, yy) <= r
    pad = int(r) + 2
    closed = ndi.binary_closing(np.pad(fine, pad), structure=disk)[pad:-pad, pad:-pad]
    holes, count = ndi.label(~closed)
    sizes = ndi.sum(np.ones_like(holes), holes, index=np.arange(1, count + 1))
    for label in np.nonzero(sizes < SMALL_HOLE * FINE * FINE)[0] + 1:
        closed[holes == label] = True
    near = ndi.binary_dilation(closed & ~fine, iterations=2 * FINE)
    blend = ndi.gaussian_filter(near.astype(float), FINE)
    return soft * (1 - blend) + ndi.gaussian_filter(closed.astype(float), 0.5 * FINE) * blend


def trace(field, tol=TOLERANCE, fine=1):
    """All outlines of field as [(start, pieces)], biggest first. fine: how many times finer than the reference
    the field is (ndimage.zoom's grid: sample i of n lies at i (n / fine - 1) / (n - 1) reference pixels)."""
    shapes = []
    loops = contours(field)
    if fine != 1:
        h, w = field.shape
        ratio = np.array([(w / fine - 1) / (w - 1), (h / fine - 1) / (h - 1)])
        loops = [loop * ratio for loop in loops]
    for loop in sorted(loops, key=lambda q: -abs(area(q))):
        if abs(area(loop)) < MIN_AREA:
            continue
        start, pieces = fit_outline(loop, tol)
        shapes.append((start, merge_lines(start, pieces)))
    return shapes


def path_data(shapes, centre, scale):
    """SVG path data in badge units (reference pixel centre -> 256,256, scaled)."""
    def pt(q):
        return f'{256 + (q[0] - centre[0]) * scale:.2f},{256 + (q[1] - centre[1]) * scale:.2f}'
    out = []
    for start, pieces in shapes:
        d = ['M' + pt(start)]
        for piece in pieces:
            d.append('L' + pt(piece[1]) if piece[0] == 'L' else 'C' + ' '.join(pt(q) for q in piece[1:]))
        out.append(' '.join(d) + ' Z')
    return out


def write_module(out, source, note, versions):
    lines = ['"""The WarriorSpy badge\'s soldier as SVG path data (fill-rule evenodd) in the badge\'s 512-unit space:',
             f'centre 256,256, the black disc\'s radius {DISC_R:g}. SOLDIER is the full drawing, SOLDIER_SMALL the one',
             'for 64 px and below (no finger lines, no magazine line, no sight / flash hider holes).',
             'Written by badge_trace.py from the owner\'s reference picture; do not edit by hand.',
             *note, '"""']
    for name, paths in versions.items():
        lines += ['', f'{name} = (']
        for d in paths:
            row = ''
            for word in d.split(' '):
                if row and len(row) + len(word) + 8 > 116:
                    lines.append(f"    '{row} '")
                    row = word
                else:
                    row = f'{row} {word}' if row else word
            lines.append(f"    '{row} '")
        lines.append(')')
    Path(out).write_text('\n'.join(lines) + '\n')


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('reference')
    parser.add_argument('--out', default=str(Path(__file__).with_name('soldier_paths.py')))
    args = parser.parse_args()

    rgba = load(args.reference)
    rough = yellowness(rgba, np.array([251.0, 185.0, 4.0]))
    centre, (disc_r, ring_r, rim_r) = measure_badge(rgba, rough)
    yellow = badge_yellow(rgba, centre, disc_r)
    field = yellowness(rgba, yellow)
    centre, (disc_r, ring_r, rim_r) = measure_badge(rgba, field)
    scale = DISC_R / disc_r
    colour = '#%02x%02x%02x' % tuple(int(round(c)) for c in yellow)
    note = [f'Measured there: disc radius {disc_r:.1f} px, ring {ring_r:.1f} px ({ring_r * scale:.1f} units),',
            f'outer rim {rim_r:.1f} px ({rim_r * scale:.1f} units), yellow {colour}.']
    print(f'centre {centre[0]:.2f},{centre[1]:.2f}  disc {disc_r:.2f}  ring {ring_r:.2f}  rim {rim_r:.2f}  '
          f'yellow {colour}')

    full = soldier_field(field, centre, disc_r)
    shapes = trace(full)
    small = trace(small_field(full), fine=FINE)
    for name, s in (('full', shapes), ('small', small)):
        print(f'{name}: {len(s)} outlines, {sum(len(p) for _, p in s)} pieces')
    write_module(args.out, Path(args.reference).name, note,
                 {'SOLDIER': path_data(shapes, centre, scale), 'SOLDIER_SMALL': path_data(small, centre, scale)})


if __name__ == '__main__':
    main()
