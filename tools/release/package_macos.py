#!/usr/bin/env python3
"""Build a relocatable, ad-hoc signed app and a single-root update zip on macOS."""
import argparse
import json
from pathlib import Path
import plistlib
import shutil
import subprocess
import tempfile
from zipfile import ZipFile, ZIP_DEFLATED

from release_manifest import PACKAGES

ROOT = Path(__file__).resolve().parents[2]
PROGRAMS = ('fsw-launcher', 'fsw', 'fswth', 'ffmpeg')


def output(*args):
    return subprocess.check_output(args, text=True).strip()


def run(*args):
    subprocess.run(args, check=True)


def dependencies(path):
    for line in output('otool', '-arch', 'arm64', '-L', path).splitlines()[1:]:
        name = line.strip().split(' (compatibility version', 1)[0]
        if not name.startswith(('/usr/lib/', '/System/Library/')):
            yield name


def bundle_code(contents, build, deps, molten, loader, xz):
    binaries = contents / 'MacOS'
    libs = contents / 'Frameworks'
    binaries.mkdir()
    libs.mkdir()
    # Follow the actual load commands, including transitive dependencies. Each
    # library is a regular file under its install name (the updater never needs links).
    search = [prefix / 'lib' for prefix in (deps, loader, xz, molten)]
    pending = [(build / 'bin' / name, binaries / name) for name in PROGRAMS]
    pending.append((molten / 'lib/libMoltenVK.dylib', libs / 'libMoltenVK.dylib'))
    while pending:
        src, dest = pending.pop()
        if dest.exists():
            continue
        shutil.copyfile(src, dest)
        dest.chmod(0o755)
        run('lipo', dest, '-verify_arch', 'arm64')
        dylib = dest.parent == libs
        edits = []
        names = list(dependencies(dest))
        if dylib:
            # The first otool entry of a dylib is its own LC_ID_DYLIB.
            names.pop(0)
            edits.extend(['-id', '@rpath/' + dest.name])
        for name in names:
            leaf = Path(name).name
            if dest.name == 'ffmpeg':
                raise SystemExit(f'Encoder depends on a non-system library: {name}')
            source = next((d / leaf for d in search if (d / leaf).is_file()), None)
            if not source:
                raise SystemExit(f'Unresolved dependency of {dest.name}: {name}')
            pending.append((source, libs / leaf))
            new = ('@loader_path/' if dylib else '@executable_path/../Frameworks/') + leaf
            if name != new:
                edits.extend(['-change', name, new])
        lines = output('otool', '-arch', 'arm64', '-l', dest).splitlines()
        for i, line in enumerate(lines):
            if line.strip() == 'cmd LC_RPATH':
                path = lines[i + 2].strip().removeprefix('path ').split(' (offset ')[0]
                edits.extend(['-delete_rpath', path])
        if edits:
            run('install_name_tool', *edits, dest)
        for name in dependencies(dest):
            if not name.startswith(('@executable_path/../Frameworks/', '@loader_path/', '@rpath/')):
                raise SystemExit(f'External library remains in {dest.name}: {name}')
    for prefix in ('libSDL2', 'libvulkan', 'libMoltenVK', 'libavcodec', 'libavformat', 'libavutil', 'libswscale', 'libswresample'):
        if not list(libs.glob(prefix + '*.dylib')):
            raise SystemExit(f'Missing library: {prefix}')
    # Sign after the last load-command edit, nested code first.
    for path in [*libs.iterdir(), *(binaries / name for name in PROGRAMS[1:])]:
        run('codesign', '--force', '--sign', '-', path)


def resources(folder, build, deps, molten):
    drivers = folder / 'vulkan/icd.d'
    drivers.mkdir(parents=True)
    config = Path('etc/vulkan/icd.d/MoltenVK_icd.json')
    icd = molten / config
    if not icd.is_file():
        icd = Path(output('brew', '--prefix')) / config
    manifest = json.loads(icd.read_text())
    manifest['ICD']['library_path'] = '../../../Frameworks/libMoltenVK.dylib'
    (drivers / 'MoltenVK_icd.json').write_text(json.dumps(manifest, indent=2) + '\n')
    (folder / 'fsw-package.ini').write_text('[package]\nkind = macos-arm64\n')
    for name in ('README.md', 'THIRD_PARTY_NOTICES.md', 'LICENSE', 'CHANGELOG.md'):
        shutil.copyfile(ROOT / name, folder / name)
    licenses = folder / 'licenses'
    shutil.copytree(ROOT / 'licenses', licenses)
    shutil.copyfile(build / '_deps/glfw-src/LICENSE.md', licenses / 'GLFW.txt')
    shutil.copyfile(ROOT / 'licenses/OpenSSL.txt', licenses / 'Apache-2.0.txt')
    shutil.copyfile(deps / 'src/SDL-release-2.32.10/LICENSE.txt', licenses / 'SDL2.txt')
    ff = deps / 'src/ffmpeg-7.1.1'
    shutil.copyfile(ff / 'COPYING.LGPLv2.1', licenses / 'FFmpeg-LGPL-2.1.txt')
    shutil.copyfile(ff / 'COPYING.GPLv2', licenses / 'ffmpeg-x264/GPL-2.0.txt')
    source = folder / 'source'
    source.mkdir()
    for name in ('ffmpeg-7.1.1.tar.xz', 'x264-31e19f92f00c7003fa115047ce50978bc98c3a0d.tar.gz'):
        shutil.copyfile(deps / 'dl' / name, source / name)
    for name in ('macos_deps.sh', 'build_encoder.sh'):
        shutil.copy(ROOT / 'tools/release' / name, source / name)


def icon(folder, iconset):
    iconset.mkdir()
    for size in (16, 32, 128, 256, 512):
        for density in (1, 2):
            pixels = size * density
            if pixels > 512:
                continue
            original = ROOT / f'dist/linux/icons/hicolor/{pixels}x{pixels}/apps/fsw-launcher.png'
            suffix = '@2x' if density == 2 else ''
            shutil.copyfile(original, iconset / f'icon_{size}x{size}{suffix}.png')
    run('iconutil', '-c', 'icns', iconset, '-o', folder / 'FSWLauncher.icns')


def package(args):
    args.output.mkdir(exist_ok=True, parents=True)
    archive = args.output / PACKAGES['macos-arm64']
    with tempfile.TemporaryDirectory(dir=args.build) as tmp:
        app = Path(tmp) / 'FSWLauncher.app'
        contents = app / 'Contents'
        contents.mkdir(parents=True)
        info = dict(CFBundleName='FSWLauncher', CFBundleDisplayName='FSW Launcher',
                    CFBundleIdentifier='fo.fridinator.fswlauncher', CFBundleExecutable='fsw-launcher',
                    CFBundleIconFile='FSWLauncher.icns', CFBundlePackageType='APPL',
                    CFBundleVersion=args.version, CFBundleShortVersionString=args.version,
                    LSMinimumSystemVersion='15.0', NSHighResolutionCapable=True,
                    NSMicrophoneUsageDescription='Send your voice to your co-op partner when voice chat is enabled.',
                    NSLocalNetworkUsageDescription='Discover and join co-op games on your local network.')
        (contents / 'Info.plist').write_bytes(plistlib.dumps(info))
        molten, loader, xz = [Path(output('brew', '--prefix', name)) for name in ('molten-vk', 'vulkan-loader', 'xz')]
        resources(contents / 'Resources', args.build, args.deps, molten)
        icon(contents / 'Resources', Path(tmp) / 'FSWLauncher.iconset')
        bundle_code(contents, args.build, args.deps, molten, loader, xz)
        run('codesign', '--force', '--sign', '-', app)
        run('codesign', '--verify', '--deep', '--strict', '--verbose=2', app)
        with ZipFile(archive, 'w', ZIP_DEFLATED, allowZip64=False) as out:
            for path in sorted(app.rglob('*')):
                if path.is_symlink():
                    raise SystemExit(f'Unexpected link: {path}')
                if path.is_file():
                    out.write(path, path.relative_to(tmp))
    print(archive)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ('build', 'deps', 'output'):
        parser.add_argument('--' + option, type=Path, required=True)
    parser.add_argument('--version', required=True)
    package(parser.parse_args())
