#!/usr/bin/env python3
"""Rasterises the branding art (brand.py) into every file the builds use. Needs rsvg-convert and FFmpeg; run it
after changing brand.py and commit what it writes:

    render.py [--wallpaper PICTURE]

  tools/brand/svg/            the SVG sources (from brand.py)
  tools/brand/png/            masters: icon-1024, the four WarriorSpy logos, the fallback LiveArea pictures
  dist/linux/icons/hicolor/   fsw-launcher.png 16 ... 512 (the launcher and the game window icon embed these)
  cmake/fsw.ico               Windows icon (16 ... 256) for both .exe files
  android/res/                adaptive icon (foreground + background colour) and legacy mipmaps
  tools/vita/livearea/        icon0.png (the bubble), bg.png (bg-clean.png + the lock-up); --wallpaper: startup.png
  fsw/ui/assets/warriorspy-logo.png, fsw/ui/assets/main-menu-logo.png, tools/warriorspy/static/{logo,icon}.png

Without arguments every file above is made again from brand.py (the LiveArea background from the kept clean cut
tools/vita/livearea/bg-clean.png with the lock-up on it). --wallpaper first cuts a new picture: the clean background
(840 x 500) and the start gate (280 x 158, the game's logo on the picture blurred and darkened), keeping its middle."""
import argparse
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HERE = ROOT / 'tools/brand'
sys.path.insert(0, str(HERE))
import brand  # noqa: E402

HICOLOR = (16, 24, 32, 48, 64, 128, 256, 512)
ICO = (16, 24, 32, 48, 64, 128, 256)
SMALL = 32                      # up to this size the icon comes from the thicker small master
ANDROID = {'mdpi': 1, 'hdpi': 1.5, 'xhdpi': 2, 'xxhdpi': 3, 'xxxhdpi': 4}


def rsvg(svg, out, width=None, height=None):
    out.parent.mkdir(parents=True, exist_ok=True)
    size = (['-w', str(width)] if width else []) + (['-h', str(height)] if height else [])
    subprocess.run(['rsvg-convert', *size, str(svg), '-o', str(out)], check=True)


def ffmpeg(*args):
    subprocess.run(['ffmpeg', '-loglevel', 'error', '-y', *map(str, args)], check=True)


def indexed(source, out, graph=''):
    """256-colour PNG as the Vita needs (graph: an FFmpeg filter chain before the palette)."""
    pre = graph + ',' if graph else ''
    ffmpeg('-i', source, '-filter_complex', f'[0]{pre}split[a][b];[a]palettegen=max_colors=256:reserve_transparent=0'
           '[p];[b][p]paletteuse=dither=sierra2_4a', '-frames:v', '1', '-pix_fmt', 'pal8', out)


def write_ico(pngs, out):
    """ICO with PNG-compressed entries (Windows Vista and later)."""
    data = [p.read_bytes() for p in pngs]
    head = struct.pack('<HHH', 0, 1, len(data))
    offset = 6 + 16 * len(data)
    entries = b''
    for blob in data:
        w, h = struct.unpack('>II', blob[16:24])
        entries += struct.pack('<BBBBHHII', w % 256, h % 256, 0, 0, 1, 32, len(blob), offset)
        offset += len(blob)
    out.write_bytes(head + entries + b''.join(data))


CLEAN_BG = ROOT / 'tools/vita/livearea/bg-clean.png'   # the wallpaper cut to 840 x 500, without the lock-up


def wallpaper(picture):
    """From the owner's wallpaper: the clean 840 x 500 background (kept, so the lock-up can be redrawn without the
    full-size picture) and the start gate (the picture blurred and darkened behind the game's logo,
    launcher/assets/games/fsw.png)."""
    out = ROOT / 'tools/vita/livearea'
    out.mkdir(parents=True, exist_ok=True)
    cover = lambda w, h: f'[0]scale={w}:{h}:force_original_aspect_ratio=increase,crop={w}:{h}'
    ffmpeg('-i', picture, '-vf', cover(840, 500)[3:], '-frames:v', '1', CLEAN_BG)
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        ffmpeg('-i', picture, '-i', ROOT / 'launcher/assets/games/fsw.png', '-filter_complex',
               f'{cover(280, 158)},gblur=sigma=3,eq=brightness=-0.36:saturation=0.75[c];'
               '[1]scale=268:-1:flags=lanczos[l];[c][l]overlay=(W-w)/2:(H-h)/2', '-frames:v', '1', tmp / 'startup.png')
        indexed(tmp / 'startup.png', out / 'startup.png')


def livearea_bg(svg):
    """The LiveArea background: the clean wallpaper cut with the Powered by WarriorSpy lock-up in the upper left."""
    if not CLEAN_BG.exists():
        return
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        rsvg(svg / 'warriorspy-poweredby.svg', tmp / 'lock.png', width=330)
        ffmpeg('-i', CLEAN_BG, '-i', tmp / 'lock.png', '-filter_complex', '[0][1]overlay=18:14', '-frames:v', '1',
               tmp / 'bg.png')
        indexed(tmp / 'bg.png', ROOT / 'tools/vita/livearea/bg.png')


def main_menu_logo():
    """The main menu's game logo (stands in for SHELL_MM_Logo, 256 x 256): launcher/assets/games/fsw.png's three parts
    restacked in the in-game logo's proportions (owner 2026-12-15: the game's own logo has a much bigger emblem and
    a vertically stretched WARRIOR; the launcher keeps fsw.png as it is). In the original's texels: FULL SPECTRUM
    243 wide, WARRIOR 232 x 50 (stretched about 1.5x), the winged star 178 x 58, centred on the logo's middle row
    (137), on a canvas five times the original's size (1280 x 1280: sharp at 4K)."""
    scale, size, mid_y, gap = 5, 256, 137, 3
    # fsw.png's bands (rows with alpha > 40): FULL SPECTRUM, WARRIOR, the winged star
    parts = [((6, 182, 1166, 75), (243, 16)), ((17, 257, 1177, 168), (232, 50)), ((412, 425, 357, 113), (178, 58))]
    total = sum(t[1] for _, t in parts) + gap * (len(parts) - 1)
    y = mid_y - total / 2
    graph, chain = [f'color=c=black@0:s={size * scale}x{size * scale},format=rgba[c0]'], []
    for i, ((left, top, w, h), (tw, th)) in enumerate(parts):
        graph.append(f'[0]crop={w}:{h}:{left}:{top},scale={tw * scale}:{th * scale}:flags=lanczos,format=rgba[p{i}]')
        x = round((size - tw) / 2 * scale)
        chain.append(f'[c{i}][p{i}]overlay={x}:{round(y * scale)}:format=auto[c{i + 1}]')
        y += th + gap
    graph += chain
    ffmpeg('-i', ROOT / 'launcher/assets/games/fsw.png', '-filter_complex', ';'.join(graph), '-map', f'[c{len(parts)}]',
           '-frames:v', '1', '-pix_fmt', 'rgba', ROOT / 'fsw/ui/assets/main-menu-logo.png')


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--wallpaper', help='picture for the Vita LiveArea background and start gate')
    args = parser.parse_args()

    svg = HERE / 'svg'
    svg.mkdir(exist_ok=True)
    for name, make in brand.SOURCES.items():
        (svg / name).write_text(make())
    png = HERE / 'png'
    rsvg(svg / 'icon.svg', png / 'icon-1024.png', width=1024)
    rsvg(svg / 'warriorspy-badge.svg', png / 'warriorspy-badge.png', width=512)
    rsvg(svg / 'warriorspy-stacked.svg', png / 'warriorspy-stacked.png', width=1024)
    rsvg(svg / 'warriorspy-horizontal.svg', png / 'warriorspy-horizontal.png', width=1600)
    rsvg(svg / 'warriorspy-poweredby.svg', png / 'warriorspy-poweredby.png', width=1600)

    def star(size, out):
        rsvg(svg / ('icon-small.svg' if size <= SMALL else 'icon.svg'), out, width=size)

    hicolor = ROOT / 'dist/linux/icons/hicolor'
    for size in HICOLOR:
        star(size, hicolor / f'{size}x{size}/apps/fsw-launcher.png')
    with tempfile.TemporaryDirectory() as tmp:
        files = []
        for size in ICO:
            files.append(Path(tmp) / f'{size}.png')
            star(size, files[-1])
        write_ico(files, ROOT / 'cmake/fsw.ico')

    res = ROOT / 'android/res'
    for bucket, scale in ANDROID.items():
        rsvg(svg / 'icon-tile.svg', res / f'mipmap-{bucket}/ic_launcher.png', width=round(48 * scale))
        rsvg(svg / 'icon-foreground.svg', res / f'mipmap-{bucket}/ic_launcher_foreground.png',
             width=round(108 * scale))

    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        rsvg(svg / 'icon-tile.svg', tmp / 'icon0.png', width=128)
        (ROOT / 'tools/vita/livearea').mkdir(parents=True, exist_ok=True)
        indexed(tmp / 'icon0.png', ROOT / 'tools/vita/livearea/icon0.png')
        for name in ('bg', 'startup'):
            rsvg(svg / f'livearea-{name}-own.svg', tmp / f'{name}.png')
            indexed(tmp / f'{name}.png', png / f'livearea-{name}-own.png')
    if args.wallpaper:
        wallpaper(args.wallpaper)
    livearea_bg(svg)

    rsvg(svg / 'warriorspy-poweredby.svg', ROOT / 'fsw/ui/assets/warriorspy-logo.png', width=1024)
    main_menu_logo()
    rsvg(svg / 'warriorspy-stacked.svg', ROOT / 'tools/warriorspy/static/logo.png', width=720)
    rsvg(svg / 'warriorspy-badge-small.svg', ROOT / 'tools/warriorspy/static/icon.png', width=64)


if __name__ == '__main__':
    main()
