"""Writes the Vita LiveArea images (icon0.png 128 x 128, bg.png 840 x 500, startup.png 280 x 158; 8-bit indexed
PNGs as the Vita requires) into the current folder.

    livearea.py [--icon FILE] [--bg FILE] [--startup FILE]

A picture given here (any format FFmpeg reads: PNG, JPEG, ...) is scaled to cover the size, cut to it in the middle
and reduced to 256 colours with FFmpeg. Without one, the committed default is used (tools/vita/livearea/: the star
bubble, and the owner's wallpaper with the "Powered by WarriorSpy" lock-up, made by tools/brand/render.py); if that
file is missing, the port's own fallback (tools/brand/png/livearea-*-own.png: star and lock-up on a plain background).
The Vita build passes the CMake cache values FSW_VITA_ICON, FSW_VITA_BG and FSW_VITA_STARTUP here, so swapping the
art is one configure: cmake --preset vita -DFSW_VITA_BG=/path/picture.jpg ..."""
import argparse
import shutil
import struct
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SIZES = {"icon0.png": (128, 128), "bg.png": (840, 500), "startup.png": (280, 158)}
DEFAULTS = ROOT / "tools/vita/livearea"
FALLBACKS = {"icon0.png": ROOT / "tools/brand/png/icon-1024.png",
             "bg.png": ROOT / "tools/brand/png/livearea-bg-own.png",
             "startup.png": ROOT / "tools/brand/png/livearea-startup-own.png"}


def ready(path, w, h):
    """True when the file already is an 8-bit indexed PNG of the size (copied as it is, no FFmpeg needed)."""
    head = Path(path).read_bytes()[:26]
    return (head[:8] == b"\x89PNG\r\n\x1a\n" and head[12:16] == b"IHDR" and
            struct.unpack(">II", head[16:24]) == (w, h) and head[24] == 8 and head[25] == 3)


def convert(source, name, w, h):
    if ready(source, w, h):
        shutil.copyfile(source, name)
        return
    ffmpeg = shutil.which("ffmpeg")
    if not ffmpeg:
        raise SystemExit("livearea.py: FFmpeg is needed to convert " + str(source))
    graph = (f"scale={w}:{h}:force_original_aspect_ratio=increase,crop={w}:{h},split[a][b];"
             "[a]palettegen=max_colors=256:reserve_transparent=0[p];[b][p]paletteuse=dither=sierra2_4a")
    subprocess.run([ffmpeg, "-loglevel", "error", "-y", "-i", str(source), "-filter_complex", graph, "-frames:v", "1",
                    "-pix_fmt", "pal8", name], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--icon", default="", help="the bubble (128 x 128)")
    parser.add_argument("--bg", default="", help="the LiveArea background (840 x 500)")
    parser.add_argument("--startup", default="", help="the start gate (280 x 158)")
    args = parser.parse_args()
    given = {"icon0.png": args.icon, "bg.png": args.bg, "startup.png": args.startup}
    for name, (w, h) in SIZES.items():
        source = given[name] or (DEFAULTS / name if (DEFAULTS / name).exists() else FALLBACKS[name])
        convert(source, name, w, h)


main()
