#!/usr/bin/env python3
"""Compares the WarriorSpy badge brand.py draws with the owner's reference picture, pixel for pixel on the reference's
own grid, and writes the pictures that show it. Needs rsvg-convert, numpy, scipy and Pillow (as badge_trace.py).

    badge_check.py REFERENCE.png OUT_DIR

Prints the match of the soldier (intersection over union of the yellow inside the disc, 1 = identical) and writes
  badge-side-by-side.png   the reference's badge and ours at the reference's size
  badge-overlay-diff.png   both at 50 % over each other, and the difference (red: only the reference is yellow,
                           cyan: only ours), twice the reference's size
  badge-small-sizes.png    16 / 24 / 32 / 48 / 64 px: the reference scaled down, our full drawing, our small one
  logo-contact-sheet.png   badge, stacked, horizontal and Powered by lock-ups on dark, white and olive"""
import io
import subprocess
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import badge_trace as bt  # noqa: E402
import brand  # noqa: E402

SIZES = (16, 24, 32, 48, 64)
PAGE = (38, 40, 44)


def render(svg, width=None):
    size = ['-w', str(width)] if width else []
    png = subprocess.run(['rsvg-convert', *size], input=svg.encode(), check=True, capture_output=True).stdout
    return Image.open(io.BytesIO(png)).convert('RGBA')


def on(colour, picture):
    page = Image.new('RGBA', picture.size, (*colour, 255))
    page.alpha_composite(picture)
    return page.convert('RGB')


def badge_svg(small=False):
    return brand.svg(512, 512, brand.badge(0, 0, 512, small))


def label(draw, xy, text, size=18, fill=(235, 235, 235)):
    draw.text(xy, text, font=ImageFont.load_default(size=size), fill=fill)


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    out = Path(sys.argv[2])
    out.mkdir(parents=True, exist_ok=True)
    reference = Image.open(sys.argv[1]).convert('RGBA')
    rgba = np.asarray(reference).astype(float)
    centre, (disc_r, ring_r, rim_r) = bt.measure_badge(rgba, bt.yellowness(rgba, np.array([251.0, 185.0, 4.0])))
    ref_yellow = bt.badge_yellow(rgba, centre, disc_r)
    field = bt.yellowness(rgba, ref_yellow)
    centre, (disc_r, ring_r, rim_r) = bt.measure_badge(rgba, field)
    ref_soldier = bt.soldier_field(field, centre, disc_r)
    scale = brand.DISC_R / disc_r                      # badge units per reference pixel
    h, w = field.shape

    # our badge on the reference's pixel grid (a pixel's centre is its index + 0.5 in SVG coordinates)
    def ours_on_grid(small):
        return render(f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}">'
                      f'<g transform="translate({centre[0] + 0.5} {centre[1] + 0.5}) scale({1 / scale}) '
                      f'translate(-256 -256)">{brand.badge(0, 0, 512, small)}</g></svg>')

    ours = ours_on_grid(False)
    ours_rgba = np.asarray(ours).astype(float)
    ours_field = bt.yellowness(ours_rgba, np.array([int(brand.YELLOW[i:i + 2], 16) for i in (1, 3, 5)], float))
    yy, xx = np.mgrid[0:h, 0:w]
    rad = np.hypot(xx - centre[0], yy - centre[1])
    ours_soldier = np.where(rad < disc_r - 1, ours_field, 0)

    a, b = ref_soldier > 0.5, ours_soldier > 0.5
    iou = (a & b).sum() / (a | b).sum()
    print(f'reference badge: centre {centre[0]:.1f},{centre[1]:.1f}, disc radius {disc_r:.1f} px, '
          f'yellow #{"".join(f"{int(round(c)):02x}" for c in ref_yellow)}')
    print(f'soldier (yellow inside the disc): IoU {iou:.4f}  reference {a.sum()} px, ours {b.sum()} px, '
          f'only reference {(a & ~b).sum()} px, only ours {(b & ~a).sum()} px')
    # the whole badge with its ring, above the wordmark that covers the reference's lower edge
    whole = (rad < rim_r) & (yy < centre[1] + disc_r - 4)
    a2, b2 = (field > 0.5) & whole, (ours_field > 0.5) & whole
    print(f'whole badge with the ring (the reference\'s circle is not exact): IoU '
          f'{(a2 & b2).sum() / (a2 | b2).sum():.4f}')
    small_field = bt.yellowness(np.asarray(ours_on_grid(True)).astype(float),
                                np.array([int(brand.YELLOW[i:i + 2], 16) for i in (1, 3, 5)], float))
    c = np.where(rad < disc_r - 1, small_field, 0) > 0.5
    print(f'small version against the reference: IoU {(a & c).sum() / (a | c).sum():.4f}')

    # the square of the reference that is our 512-unit badge
    half = 256 / scale
    box = tuple(int(round(v)) for v in (centre[0] + 0.5 - half, centre[1] + 0.5 - half,
                                        centre[0] + 0.5 + half, centre[1] + 0.5 + half))
    side = box[2] - box[0]
    ref_crop = on(PAGE, reference.crop(box))
    ours_crop = on(PAGE, ours.crop(box))

    # side by side
    sheet = Image.new('RGB', (side * 2 + 60, side + 70), PAGE)
    draw = ImageDraw.Draw(sheet)
    sheet.paste(ref_crop, (20, 50))
    sheet.paste(ours_crop, (side + 40, 50))
    label(draw, (20, 14), 'reference (owner\'s picture; its wordmark covers the lower edge)')
    label(draw, (side + 40, 14), f'ours (tools/brand/brand.py)   soldier IoU {iou:.4f}')
    sheet.save(out / 'badge-side-by-side.png')

    # 50 % overlay and difference at twice the size
    zoom = 2
    blend = Image.blend(ref_crop, ours_crop, 0.5).resize((side * zoom, side * zoom), Image.LANCZOS)
    diff = np.zeros((h, w, 3))
    ring_ref = np.where(ref_soldier > 0, 0, field) * (rad < rim_r)
    ring_ours = np.where(rad < disc_r - 1, 0, ours_field)
    diff[..., 0] = np.maximum(ref_soldier, ring_ref * 0.45)
    diff[..., 1] = diff[..., 2] = np.maximum(ours_soldier, ring_ours * 0.45)
    diff = Image.fromarray((np.clip(diff, 0, 1) * 255).astype(np.uint8)).crop(box)
    diff = diff.resize((side * zoom, side * zoom), Image.NEAREST)
    sheet = Image.new('RGB', (side * zoom * 2 + 60, side * zoom + 70), PAGE)
    draw = ImageDraw.Draw(sheet)
    sheet.paste(blend, (20, 50))
    sheet.paste(diff, (side * zoom + 40, 50))
    label(draw, (20, 14), 'reference and ours, 50 % each')
    label(draw, (side * zoom + 40, 14), f'difference: white = both yellow, red = reference only, cyan = ours only '
          f'(ring dimmed)   soldier IoU {iou:.4f}')
    sheet.save(out / 'badge-overlay-diff.png')

    # small sizes: actual size and magnified, on the page colour
    show = 168
    columns = ('reference scaled down', 'ours, full drawing', 'ours, small version')
    sheet = Image.new('RGB', (150 + len(columns) * (show + 64 + 50), 60 + len(SIZES) * (show + 24)), PAGE)
    draw = ImageDraw.Draw(sheet)
    for k, name in enumerate(columns):
        label(draw, (150 + k * (show + 64 + 50), 16), name)
    ref_square = reference.crop(box)
    for row, size in enumerate(SIZES):
        y = 56 + row * (show + 24)
        label(draw, (20, y + show // 2 - 22), f'{size} px')
        label(draw, (20, y + show // 2 + 2), 'small is used' if size <= 64 else 'full is used', size=13,
              fill=(170, 170, 170))
        shots = (on(PAGE, ref_square.resize((size, size), Image.LANCZOS)),
                 on(PAGE, render(badge_svg(False), size)), on(PAGE, render(badge_svg(True), size)))
        for k, shot in enumerate(shots):
            x = 150 + k * (show + 64 + 50)
            sheet.paste(shot, (x, y + (show - size) // 2))
            sheet.paste(shot.resize((show, show), Image.NEAREST), (x + 64 + 12, y))
    sheet.save(out / 'badge-small-sizes.png')

    # contact sheet of the lock-ups
    arts = {'badge': brand.logo_badge(), 'small': brand.logo_badge(True), 'stacked': brand.logo_stacked(),
            'horizontal': brand.logo_horizontal(), 'powered': brand.logo_powered()}
    band_h = 470
    sheet = Image.new('RGB', (2000, band_h * 3), PAGE)
    for band, (page, ink) in enumerate((((21, 21, 21), (235, 235, 235)), ((255, 255, 255), (40, 40, 40)),
                                        ((110, 122, 94), (245, 245, 245)))):
        strip = Image.new('RGBA', (2000, band_h), (*page, 255))
        draw = ImageDraw.Draw(strip)
        for text, xy in (('a) badge', (20, 14)), ('b) stacked', (330, 14)), ('c) horizontal', (830, 14)),
                         ('d) powered by', (830, 244)),
                         ('32 / 64 px (small version), lock-up at 220 px', (610, 432))):
            label(draw, xy, text, size=16 if xy[1] < 400 else 13, fill=ink)
        for name, width, xy in (('badge', 280, (20, 40)), ('small', 64, (20, 380)), ('stacked', 460, (330, 100)),
                                ('horizontal', 1110, (840, 50)), ('powered', 980, (905, 280)),
                                ('small', 32, (330, 420)), ('powered', 220, (380, 418))):
            strip.alpha_composite(render(arts[name], width), xy)
        sheet.paste(strip.convert('RGB'), (0, band * band_h))
    sheet.save(out / 'logo-contact-sheet.png')


if __name__ == '__main__':
    main()
