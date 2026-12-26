#!/usr/bin/env python3
"""The Linux release package: FSWLauncher-Linux-x86_64.AppImage (RELEASING.md).

  tools/release/package_linux.py --build build/linux --output dist --appimagetool <appimagetool> --runtime <runtime>
                                 --deps <prefix of tools/release/linux_deps.sh> [--version 0.2.0]

The AppDir:
  AppRun                        starts usr/bin/fsw-launcher
  fsw-launcher.desktop, .png    the desktop entry and icon (dist/linux)
  usr/bin/fsw-launcher          the launcher, which starts the games beside it
  usr/bin/fsw, fswth            the two games
  usr/bin/ffmpeg                separate GPL encoder for Vita preparation
  usr/bin/fsw-package.ini       kind = linux-appimage: this launcher updates itself (launcher/core/update.h)
  usr/lib/*.so*                 the libraries a distribution may lack (SDL2, FFmpeg's, ...), found through the
                                programs' RPATH $ORIGIN/../lib (DT_RPATH, so it covers their own dependencies too)
  usr/share/doc/fsw-launcher/   README, THIRD_PARTY_NOTICES.md, licenses/, the FFmpeg source (LGPL)
The system's own libraries stay the system's: glibc, libstdc++, the graphics stack (Vulkan loader, GL, X11, Wayland,
drm), audio (ALSA, PulseAudio, PipeWire), D-Bus, udev, zlib, liblzma, libcurl (loaded at run time for downloads).
The AppImage runtime and appimagetool are pinned by the caller (the release workflow) and checked here.
"""
import argparse
import os
import pathlib
import re
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
NAME = 'FSWLauncher-Linux-x86_64.AppImage'
RUNTIME_SHA256 = '2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d'  # type2-runtime 20251108 x86_64

# Libraries every desktop Linux has (or must have from its own drivers): never bundled. The rest of what the
# programs load is bundled. Patterns match the soname.
SYSTEM = [r'linux-vdso', r'ld-linux', r'libc\.', r'libm\.', r'libmvec', r'libdl\.', r'libpthread\.', r'librt\.',
          r'libresolv\.', r'libutil\.', r'libanl\.', r'libgcc_s\.', r'libstdc\+\+\.', r'libvulkan\.', r'libGL',
          r'libEGL\.', r'libOpenGL\.', r'libGLX', r'libGLdispatch', r'libgbm\.', r'libdrm', r'libX', r'libxcb',
          r'libwayland-', r'libxkbcommon', r'libdecor', r'libasound\.', r'libpulse', r'libpipewire', r'libjack',
          r'libsndio', r'libdbus-1\.', r'libudev\.', r'libsystemd\.', r'libz\.', r'liblzma\.', r'libcurl',
          r'libssl\.', r'libcrypto\.', r'libfontconfig', r'libfreetype', r'libharfbuzz', r'libexpat', r'libuuid',
          r'libblkid', r'libmount', r'libselinux', r'libgpg-error', r'libgcrypt', r'libcap\.', r'libffi',
          r'libglib-2', r'libgobject-2', r'libgio-2', r'libgmodule-2', r'libpcre']


def system(soname):
    return any(re.match(p, soname) for p in SYSTEM)


def dependencies(binary, search):
    """The non-system libraries `binary` needs (recursively), as soname -> path, resolved with ldd."""
    env = dict(os.environ, LD_LIBRARY_PATH=':'.join(str(s) for s in search))
    found = {}
    todo = [pathlib.Path(binary)]
    while todo:
        out = subprocess.run(['ldd', str(todo.pop())], capture_output=True, text=True, env=env, check=True).stdout
        for line in out.splitlines():
            m = re.match(r'\s*(\S+)\s+=>\s+(\S+)', line)
            if not m:
                continue
            soname, path = m.groups()
            if path == 'not' or 'not found' in line:
                raise SystemExit(f'package_linux: {binary} needs {soname}, which was not found')
            if system(soname) or soname in found:
                continue
            found[soname] = pathlib.Path(path).resolve()
            todo.append(found[soname])
    return found


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--build', required=True, type=pathlib.Path, help='the CMake build folder (bin/fsw-launcher, fsw, fswth)')
    ap.add_argument('--output', default=pathlib.Path('dist'), type=pathlib.Path)
    ap.add_argument('--appimagetool', required=True, type=pathlib.Path)
    ap.add_argument('--runtime', required=True, type=pathlib.Path, help='the AppImage type2 runtime (pinned)')
    ap.add_argument('--deps', required=True, type=pathlib.Path, help='tools/release/linux_deps.sh prefix (its lib/ is searched first)')
    ap.add_argument('--version', default='')
    a = ap.parse_args()
    import hashlib
    if hashlib.sha256(a.runtime.read_bytes()).hexdigest() != RUNTIME_SHA256:
        raise SystemExit('package_linux: the AppImage runtime is not the pinned type2-runtime 20251108')
    for tool in ('patchelf', 'ldd'):
        if not shutil.which(tool):
            raise SystemExit(f'package_linux: {tool} is needed')
    bins = [a.build / 'bin' / name for name in ('fsw-launcher', 'fsw', 'fswth')]
    encoder = a.build / 'bin/ffmpeg'
    if not encoder.is_file() or not encoder.stat().st_size or not os.access(encoder, os.X_OK):
        raise SystemExit(f'package_linux: missing or unusable Vita encoder {encoder}')
    for b in bins:
        if not b.is_file():
            raise SystemExit(f'package_linux: {b} is missing')
    out = a.output.resolve()
    out.mkdir(parents=True, exist_ok=True)
    appdir = out / 'FSWLauncher.AppDir'
    shutil.rmtree(appdir, ignore_errors=True)
    (appdir / 'usr/bin').mkdir(parents=True)
    (appdir / 'usr/lib').mkdir(parents=True)
    search = [a.deps / 'lib']
    libs = {}
    for b in bins:
        target = appdir / 'usr/bin' / b.name
        shutil.copy2(b, target)
        subprocess.run(['strip', '--strip-unneeded', str(target)], check=True)
        libs.update(dependencies(b, search))
    for soname, path in sorted(libs.items()):
        target = appdir / 'usr/lib' / soname
        shutil.copy2(path, target)
        target.chmod(0o755)
        subprocess.run(['strip', '--strip-unneeded', str(target)], check=True)
        subprocess.run(['patchelf', '--force-rpath', '--set-rpath', '$ORIGIN', str(target)], check=True)
        print('bundled', soname)
    for b in bins:
        subprocess.run(['patchelf', '--force-rpath', '--set-rpath', '$ORIGIN/../lib', str(appdir / 'usr/bin' / b.name)], check=True)
    version = a.version
    (appdir / 'usr/bin/fsw-package.ini').write_text(
        '; A release package of the FSW launcher (launcher/core/update.h): it updates itself from GitHub releases.\n'
        f'[package]\nkind = linux-appimage\nversion = {version}\n')
    doc = appdir / 'usr/share/doc/fsw-launcher'
    doc.mkdir(parents=True)
    for name in ('README.md', 'THIRD_PARTY_NOTICES.md', 'CHANGELOG.md'):
        shutil.copy2(ROOT / name, doc / name)
    shutil.copytree(ROOT / 'licenses', doc / 'licenses')
    shutil.copy2(a.build / '_deps/glfw-src/LICENSE.md', doc / 'licenses/GLFW.txt')  # (built in statically)
    for f in ('src/SDL-release-2.32.10/LICENSE.txt', 'src/ffmpeg-7.1.1/COPYING.LGPLv2.1'):
        p = a.deps / f
        if p.is_file():
            shutil.copy2(p, doc / 'licenses' / ('SDL2.txt' if 'SDL' in f else 'FFmpeg-LGPL-2.1.txt'))
    (doc / 'source').mkdir()
    for name in ('ffmpeg-7.1.1.tar.xz', 'x264-31e19f92f00c7003fa115047ce50978bc98c3a0d.tar.gz'):
        shutil.copy2(a.deps / 'dl' / name, doc / 'source' / name)
    for name in ('linux_deps.sh', 'build_encoder.sh'):
        shutil.copy2(ROOT / 'tools/release' / name, doc / 'source' / name)
    shutil.copy2(a.deps / 'src/ffmpeg-7.1.1/COPYING.GPLv2', doc / 'licenses/ffmpeg-x264/GPL-2.0.txt')
    shutil.copy2(encoder, appdir / 'usr/bin/ffmpeg')
    # icons, desktop entry, AppRun
    for size in (16, 24, 32, 48, 64, 128, 256, 512):
        icon = ROOT / f'dist/linux/icons/hicolor/{size}x{size}/apps/fsw-launcher.png'
        if icon.is_file():
            dest = appdir / f'usr/share/icons/hicolor/{size}x{size}/apps'
            dest.mkdir(parents=True)
            shutil.copy2(icon, dest / icon.name)
    shutil.copy2(ROOT / 'dist/linux/icons/hicolor/256x256/apps/fsw-launcher.png', appdir / 'fsw-launcher.png')
    desktop = (ROOT / 'dist/linux/fsw-launcher.desktop').read_text()
    desktop = re.sub(r'^Exec=.*$', 'Exec=fsw-launcher', desktop, flags=re.M)
    (appdir / 'fsw-launcher.desktop').write_text(desktop)
    (appdir / 'usr/share/applications').mkdir(parents=True)
    (appdir / 'usr/share/applications/fsw-launcher.desktop').write_text(desktop)
    apprun = appdir / 'AppRun'
    apprun.write_text('#!/bin/sh\nHERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)\nexec "$HERE/usr/bin/fsw-launcher" "$@"\n')
    apprun.chmod(0o755)
    building = out / (NAME + '.building')
    building.unlink(missing_ok=True)
    env = dict(os.environ, ARCH='x86_64', APPIMAGE_EXTRACT_AND_RUN='1')
    subprocess.run([str(a.appimagetool), '--no-appstream', '--runtime-file', str(a.runtime), str(appdir), str(building)],
                   check=True, env=env)
    building.replace(out / NAME)
    print(out / NAME)


if __name__ == '__main__':
    sys.exit(main())
