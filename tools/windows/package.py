#!/usr/bin/env python3
"""Package only the release executables, runtime DLLs, notices and LGPL source.

  python3 tools/windows/package.py                       build/windows-cross/FSWLauncher-Windows-x64.zip (flat)
  python3 tools/windows/package.py --release [--output DIR] [--version 0.2.0]
      the release's portable package (RELEASING.md): DIR/FSWLauncher-Windows-x64-Portable.zip with everything in one
      folder, FSWLauncher-Windows-x64/, and fsw-package.ini (kind = windows-portable) beside fsw-launcher.exe, so the
      launcher updates itself in place (launcher/core/update.h).
"""
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED
import argparse
import os

root = Path(__file__).resolve().parents[2]
build = root / "build/windows-cross"
src = root / "build/src"
runtime = [
    "fsw-launcher.exe", "fsw.exe", "SDL2.dll", "libc++.dll", "libunwind.dll",
    "avcodec-61.dll", "avformat-61.dll", "avutil-59.dll", "swresample-5.dll", "swscale-8.dll",
]
licenses = {
    "llvm.txt": Path(os.environ["FSW_MINGW_ROOT"]) / "LICENSE.TXT",
    "glfw.txt": build / "_deps/glfw-src/LICENSE.md",
    "sdl2.txt": src / "SDL-release-2.32.10/LICENSE.txt",
    "liblzma.txt": src / "xz-5.8.2/COPYING.0BSD",
    "zlib.txt": src / "zlib-1.3.1/LICENSE",
    "openssl.txt": src / "openssl-openssl-3.5.5/LICENSE.txt",
    "ffmpeg.txt": src / "ffmpeg-7.1.1/COPYING.LGPLv2.1",
}

parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
parser.add_argument("--release", action="store_true")
parser.add_argument("--output", type=Path)
parser.add_argument("--version", default="")
args = parser.parse_args()
top = "FSWLauncher-Windows-x64/" if args.release else ""
output = (args.output or build) / ("FSWLauncher-Windows-x64-Portable.zip" if args.release else "FSWLauncher-Windows-x64.zip")
output.parent.mkdir(parents=True, exist_ok=True)
building = output.with_name(output.name + ".building")
with ZipFile(building, "w", ZIP_DEFLATED) as package:
    for name in runtime:
        package.write(build / "bin" / name, top + name)
    names = ("README.md", "THIRD_PARTY_NOTICES.md") + (("CHANGELOG.md",) if args.release else ())
    for name in names:
        package.write(root / name, top + name)
    for path in sorted((root / "licenses").rglob("*")):
        if path.is_file():
            package.write(path, top + path.relative_to(root).as_posix())
    for name, path in licenses.items():
        package.write(path, top + "licenses/" + name)
    package.write(src / "ffmpeg-7.1.1.tar.xz", top + "source/ffmpeg-7.1.1.tar.xz")
    package.write(root / "tools/windows/deps.sh", top + "source/deps.sh")
    if args.release:
        package.writestr(top + "fsw-package.ini",
                         "; A release package of the FSW launcher (launcher/core/update.h): it updates itself from GitHub releases.\n"
                         f"[package]\nkind = windows-portable\nversion = {args.version}\n")
building.replace(output)
print(output)
