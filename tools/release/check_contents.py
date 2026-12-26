#!/usr/bin/env python3
"""What is in the release packages: everything that belongs there, nothing else (RELEASING.md).

  tools/release/check_contents.py PACKAGE... [--forbid WORD]... [--published]
  tools/release/check_contents.py --program FILE...    a program before it is packed (the Vita's are not readable after)

PACKAGE is FSWLauncher-Linux-x86_64.AppImage, FSWLauncher-Windows-x64-Portable.zip, FSWLauncher-macOS-arm64.zip,
FSWPORT01.vpk, FSWPORT02.vpk or an FSWLauncher-*.apk of android/build.py. Every file has to be one of the package's list below
and of the kind its name says; both games (the headset has the first), the launcher and every licence of licenses/ have to be
there. No file may hold a folder of the machine that built it, a key, words of the notes, a switch that only development
builds have or a file of the games, known by its head (--forbid: nor these words, in any case). --published: nor may an
APK have the test key. Prints everything that it finds, and the sizes: as downloaded, unpacked, the big files.
"""
import argparse
import hashlib
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parents[2]
LICENSES = {p.relative_to(ROOT).as_posix() for p in (ROOT / 'licenses').rglob('*') if p.is_file()}
SOURCES = {'ffmpeg-7.1.1.tar.xz': '733984395e0dbbe5c046abda2dc49a5544e7e0e1e2366bba849222ae9e3a03b1',
           'x264-31e19f92f00c7003fa115047ce50978bc98c3a0d.tar.gz': 'd053c9d86988d6bc78237ca5205865c5ddf99c98ef4cd9927eec8f6d388f6dd9'}
MEDIA = ('avcodec', 'avformat', 'avutil', 'swresample', 'swscale')
# (a run of GitHub's own machines builds the release, and those that built LLVM/MinGW's libraries were such, too)
FORBIDDEN = {'a folder of the build machine': rb'/(?:home|Users)/(?!runner/)[\w.-]+/[\w.-]+',
             'a Windows user folder': rb'[A-Za-z]:\\{1,2}Users\\{1,2}[\w.-]+\\',
             'a private key': rb'-----BEGIN [A-Z ]*PRIVATE KEY-----\s*[A-Za-z0-9+/]{16}',
             'an access token': rb'\b(?:gh[pousr]_[A-Za-z0-9]{36}|github[_]pat_\w{20,}|AKIA[0-9A-Z]{16}|xox[abpr]-[\w-]{20,})',
             'words of the notes': rb'STAND-IN|FSW-[w]t|lead[t]ools|[Gg]hidra|savestate|_TASK-',
             # (each is compiled in only with its option)
             'a development switch': rb'WarriorSpy: development server|fsw: development switches on|FSW_DEV_CYCLE\b|FSW_TEST_\w*INSTALL\b|TH_NET_\w+|trials\.route|OPDEBUG|(?m:^PRIVATE [a-z]+)'}
# Sums of words that no package has any business with (names of the tools that helped, not to be found here either)
WORDS = {'c857d09db23e6822', '57de4cf40144bdf7', 'c70eca6b0f88f44d', '7d3194f79e645c42', '60965168ce762e94', '3ea125d0bff386e6'}
MAGIC = {'elf': b'\x7fELF', 'pe': b'MZ', 'macho': (b'\xcf\xfa\xed\xfe', b'\xca\xfe\xba\xbe'), 'png': b'\x89PNG', 'xz': b'\xfd7zXZ', 'gz': b'\x1f\x8b',
         'icns': b'icns', 'dex': b'dex\n', 'gxp': b'GXP\0', 'self': b'SCE\0', 'sfo': b'\0PSF', 'maps': b'FSWM', 'programs': b'FSWG', 'arsc': b'\x02\0\x0c\0',
         'axml': b'\x03\0\x08\0'}


def number(data, at, size=4, order='little'):
    return int.from_bytes(data[at:at + size], order)


# The heads of the games' files, and what makes one more than the letters that an importer looks for
GAME = (('a BOLT archive', rb'BOLT\x07\x01\x00', lambda d, at: True),
        ('a Bink film', rb'BIK[bdfghi]', lambda d, at: number(d, at + 4) > 4096 and 0 < number(d, at + 8) < 1 << 20
         and 16 <= number(d, at + 20) <= 4096 and 16 <= number(d, at + 24) <= 4096),
        ('a PS2 film', rb'\x00\x00\x01\xba[\x40-\x7f][\s\S]{9}\x00\x00\x01', lambda d, at: True),
        ('an Xbox film', rb'xobX', lambda d, at: 0 < number(d, at + 4) < 256),
        ('an Xbox sound bank', rb'WBND', lambda d, at: 0 < number(d, at + 4) < 64 and number(d, at + 8) < 1 << 16 and number(d, at + 12)),
        ('a PS2 sound', rb'VAG[pims]\x00\x00\x00', lambda d, at: 1000 < number(d, at + 12, order='big') < 1 << 28),
        ('a sound', rb'RIFF', lambda d, at: d[at + 8:at + 16] == b'WAVEfmt ' and number(d, at + 4) > 1 << 15),
        ('an Xbox program', rb'XBEH', lambda d, at: number(d, at + 0x104) == 0x10000),
        ('a PS2 program', rb'\x7fELF\x01\x01\x01\x00{9}\x02\x00\x08\x00', lambda d, at: True))
# Ten Hammers' .pak, .cam and .tex, and what the launcher prepares: too little to tell inside of another file
GAME_HEADS = (b'FSWI\x01', b'FSWL\x01', b'FSWP\x01', b'\x0c\0\0\0\x2c\x02\0\0', b'\x0b\0\0\0', b'\x02\0\0\0')


def documents(at='', licenses='licenses', names=('README.md', 'THIRD_PARTY_NOTICES.md', 'CHANGELOG.md'), more=()):
    """name -> kind of the papers that every package has, under the folder `at`"""
    found = {at + name: 'text' for name in names}
    found.update({at + licenses + name.removeprefix('licenses'): 'text' for name in LICENSES})
    found.update({at + licenses + '/' + name: 'text' for name in more})
    return found


def sources(at, *scripts):
    found = {at + 'source/' + name: name.rsplit('.', 1)[1] for name in SOURCES}
    found.update({at + 'source/' + name: 'text' for name in scripts})
    return found


def linux():
    doc = 'usr/share/doc/fsw-launcher/'
    need = {f'usr/bin/{name}': 'elf' for name in ('fsw-launcher', 'fsw', 'fswth', 'ffmpeg')}
    need |= documents(doc, more=('GLFW.txt', 'SDL2.txt', 'FFmpeg-LGPL-2.1.txt', 'ffmpeg-x264/GPL-2.0.txt'))
    need |= sources(doc, 'linux_deps.sh', 'build_encoder.sh')
    need |= {'usr/bin/fsw-package.ini': 'text', 'AppRun': 'text', 'fsw-launcher.desktop': 'text', 'fsw-launcher.png': 'png',
             'usr/share/applications/fsw-launcher.desktop': 'text'}
    need |= {f'usr/lib/lib{name}.so.*': 'elf' for name in MEDIA} | {'usr/lib/libSDL2-2.0.so.0': 'elf'}
    return need, {r'\.DirIcon': 'png', r'usr/share/icons/hicolor/\d+x\d+/apps/fsw-launcher\.png': 'png'}


def windows():
    top = 'FSWLauncher-Windows-x64/'
    names = ('fsw-launcher.exe', 'fsw.exe', 'fswth.exe', 'ffmpeg.exe', 'SDL2.dll', 'libc++.dll', 'libunwind.dll')
    need = {top + name: 'pe' for name in names} | {f'{top}{name}-*.dll': 'pe' for name in MEDIA}
    need |= documents(top, more=('llvm.txt', 'glfw.txt', 'sdl2.txt', 'liblzma.txt', 'zlib.txt', 'ffmpeg.txt', 'ffmpeg-x264/GPL-2.0.txt'))
    need |= sources(top, 'build_encoder.sh', 'deps.sh') | {top + 'fsw-package.ini': 'text'}
    return need, {}


def macos():
    top = 'FSWLauncher.app/Contents/'
    papers = top + 'Resources/'
    need = {f'{top}MacOS/{name}': 'macho' for name in ('fsw-launcher', 'fsw', 'fswth', 'ffmpeg')}
    need |= {f'{top}Frameworks/lib{name}*.dylib': 'macho' for name in (*MEDIA, 'SDL2', 'vulkan', 'MoltenVK')}
    need |= documents(papers, names=('README.md', 'THIRD_PARTY_NOTICES.md', 'LICENSE', 'CHANGELOG.md'),
                      more=('GLFW.txt', 'Apache-2.0.txt', 'SDL2.txt', 'FFmpeg-LGPL-2.1.txt', 'ffmpeg-x264/GPL-2.0.txt'))
    need |= sources(papers, 'macos_deps.sh', 'build_encoder.sh')
    need |= {papers + 'fsw-package.ini': 'text', papers + 'vulkan/icd.d/MoltenVK_icd.json': 'text', papers + 'FSWLauncher.icns': 'icns',
             top + 'Info.plist': 'text', top + '_CodeSignature/CodeResources': 'text'}
    # (package_macos.py follows the libraries' own needs: Homebrew decides which)
    return need, {re.escape(top) + r'Frameworks/lib[\w.+-]+\.dylib': 'macho'}


def vita(names):
    need = {'eboot.bin': 'self', 'sce_sys/param.sfo': 'sfo', 'sce_sys/icon0.png': 'png', 'THIRD_PARTY_NOTICES.md': 'text',
            'sce_sys/livearea/contents/bg.png': 'png', 'sce_sys/livearea/contents/startup.png': 'png',
            'sce_sys/livearea/contents/template.xml': 'text'}
    second = 'programs.fswp' in names  # Ten Hammers has its shaders in one file
    need |= {'programs.fswp': 'programs'} if second else {'shaders/*.gxp': 'gxp', 'maps.pack': 'maps'}
    fonts = ('OFL-SofiaSans', 'OFL-SourceSans3', 'GUST-FONT-LICENSE') if second else ('OCR-A', 'OFL-NotoSansCJK')
    need |= {f'licenses/{name}.txt': 'text' for name in ('Opus', 'OpenSSL', 'OFL-NotoSans', *fonts)}
    return need, {}


def android(names):
    abis = sorted({name.split('/')[1] for name in names if name.startswith('lib/')})
    if 'arm64-v8a' not in abis and 'x86_64' not in abis:
        raise SystemExit('The APK has no programs')
    headset = any(name.endswith('/libopenxr_loader.so') for name in names)
    libs = (*(('installer', 'fsw', 'openxr_loader') if headset else ('launcher', 'fsw', 'fswth')), 'SDL2', *MEDIA)
    need = {f'lib/{abi}/lib{name}.so': 'elf' for abi in abis for name in libs}
    need |= documents('assets/', names=('THIRD_PARTY_NOTICES.md', *(f'{name}-LICENSE.txt' for name in ('FFmpeg', 'SDL', 'OpenSSL', 'liblzma'))))
    need |= {'assets/maps.pack': 'maps', 'classes.dex': 'dex', 'resources.arsc': 'arsc', 'AndroidManifest.xml': 'axml'}
    return need, {r'META-INF/(\w+\.(SF|RSA|EC)|MANIFEST\.MF)': 'any', r'res/mipmap-[\w-]+/ic_launcher(_foreground)?\.png': 'png',
                  r'res/mipmap-[\w-]+/ic_launcher\.xml': 'axml'}


def from_zip(path):
    with zipfile.ZipFile(path) as archive:
        entries = [entry for entry in archive.infolist() if not entry.is_dir()]
        names = [entry.filename.lower() for entry in entries]  # (Windows and macOS see one file)
        twice = {name for name in names if names.count(name) > 1}
        odd = [e.filename for e in entries if e.filename.startswith('/') or '\\' in e.filename or '..' in Path(e.filename).parts
               or (e.external_attr >> 16) & 0o170000 == 0o120000]
        if twice or odd:
            raise SystemExit(f'{path.name}: twice in it: {sorted(twice)}, links or names that leave the folder: {odd}')
        return {entry.filename: archive.read(entry) for entry in entries}


def from_appimage(path):
    with tempfile.TemporaryDirectory() as tmp:
        subprocess.run([path.resolve(), '--appimage-extract'], cwd=tmp, check=True, stdout=subprocess.DEVNULL)
        root = Path(tmp) / 'squashfs-root'
        found = {}
        for file in root.rglob('*'):
            if file.is_symlink() and not file.resolve().is_relative_to(root.resolve()):
                raise SystemExit(f'{path.name}: {file.relative_to(root)} leads out of the package')
            if file.is_file():
                found[file.relative_to(root).as_posix()] = file.read_bytes()
        return found


def kind_of(data, kind):
    if kind == 'any':
        return True
    if kind == 'text':
        try:
            return '\0' not in data.decode('utf-8')
        except UnicodeDecodeError:
            return False
    return data.startswith(MAGIC[kind])


def findings(data, forbid=(), rules=FORBIDDEN):
    """what no file may hold, but this one does: a line each, with every different hit"""
    rules = {what: re.compile(rule) for what, rule in rules.items()}
    rules |= {f'"{word}"': re.compile(rb'(?<![A-Za-z])' + re.escape(word.encode()) + rb'(?![A-Za-z])', re.I) for word in forbid}
    for what, rule in rules.items():
        hits = {m.group().decode('utf-8', 'replace') for m in rule.finditer(data)}
        if hits:
            yield f'{what}: {", ".join(sorted(hits))}'
    hits = {word.decode() for word in {w.lower() for w in re.findall(rb'[A-Za-z]{4,}', data)}
            if hashlib.sha256(word).hexdigest()[:16] in WORDS}
    if hits:
        yield f'names that do not belong there: {", ".join(sorted(hits))}'
    for what, rule, real in GAME:
        places = [m.start() for m in re.finditer(rule, data) if real(data, m.start())]
        if places:
            yield f'{what}, at ' + ', '.join(map(str, places))
    if data.startswith(GAME_HEADS):
        yield 'the head of one of the game\'s files'


def check(path, forbid=()):
    """The package's faults (empty: good), and its files"""
    files = from_appimage(path) if path.suffix == '.AppImage' else from_zip(path)
    if path.suffix == '.AppImage':
        need, may = linux()
    elif path.suffix == '.vpk':
        need, may = vita(files)
    elif path.suffix == '.apk':
        need, may = android(files)
    elif 'macOS' in path.name:
        need, may = macos()
    else:
        need, may = windows()
    faults = []
    rules = []
    for name, kind in need.items():
        rule = re.compile(re.escape(name).replace(r'\*', r'[\w.+-]*'))
        rules.append((rule, kind))
        if not any(rule.fullmatch(file) for file in files):
            faults.append(f'{name} is missing')
    rules += [(re.compile(name), kind) for name, kind in may.items()]
    for name, data in sorted(files.items()):
        kind = next((kind for rule, kind in rules if rule.fullmatch(name)), None)
        if not kind:
            faults.append(f'{name} ({len(data)} bytes) does not belong into the package')
        elif not data:
            faults.append(f'{name} is empty')
        elif not kind_of(data, kind):
            faults.append(f'{name} is not what its name says ({kind})')
        leaf = name.rsplit('/', 1)[-1]
        if leaf in SOURCES:
            if hashlib.sha256(data).hexdigest() != SOURCES[leaf]:
                faults.append(f'{name} is not the source that it should be')
            continue
        faults += [f'{name} holds {what}' for what in findings(data, forbid)]
    return faults, files


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('packages', nargs='+', type=Path)
    parser.add_argument('--program', action='store_true', help='the files are programs, not packages')
    parser.add_argument('--published', action='store_true', help='for everybody: signed with the release key')
    parser.add_argument('--forbid', action='append', default=[], help='a word that no file may hold')
    args = parser.parse_args()
    bad = 0
    for path in args.packages:
        if args.program:
            files = {path.name: path.read_bytes()}
            faults = ['holds ' + what for what in findings(files[path.name], args.forbid)]
        else:
            faults, files = check(path, args.forbid)
        if args.published:
            faults += [f'{name} is the test key' for name, data in files.items() if name.startswith('META-INF/') and b'Android Debug' in data]
        print(f'{path.name}: {path.stat().st_size:,} bytes, unpacked {sum(map(len, files.values())):,} in {len(files)} files')
        for name, data in sorted(files.items(), key=lambda file: -len(file[1]))[:12]:
            print(f'  {len(data):>12,} {name}')
        for fault in faults:
            print(f'{path.name}: {fault}', file=sys.stderr)
        bad += len(faults)
    if bad:
        raise SystemExit(f'{bad} faults')
    print('Everything in them belongs there.')


if __name__ == '__main__':
    main()
