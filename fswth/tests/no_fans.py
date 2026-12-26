"""Triangle fans drawn as a list of triangles, the way for a driver without them (engine/platform/vk_gpu.cpp), against the
driver's own: python3 no_fans.py FSWTH FOLDER menu|town

Both runs are in Mesa's software renderer, which draws the same picture twice (in the town but for one pixel of picture 480,
90 or 31 of 255 from one run to the next, with fans in both). A list rounds a corner's values another way
than a fan, so a few pixels differ by very little; the limits are what was measured, any order of the corners gave as much.
Needs the installed game (FSW_TEST_TH_INSTALL) and a program with development switches; 77: skipped."""
import os
import shutil
import struct
import subprocess
import sys
import zlib
from pathlib import Path

MENU = """60 Start 3|120 Start 3|180 Start 3|300 Start 3|500 Start 3|600 Cross 3|710 Down 3|740 Cross 3|830 Right 3|850 Down 3
870 Cross 3|960 Down 3|975 Down 3|990 Down 3|1005 Down 3|1020 Down 3|1040 Cross 3|1130 Down 3|1150 Right 3|1170 Right 3
1190 Down 3|1210 Right 3"""
TOWN = """1900 LY:0 30|1936 Cross 3|2000 Triangle 40|2060 Square 40|2120 Square 3|2150 Circle 3|2170 LY:0 10|2200 Cross 40
2260 Circle 3"""
EVERY = list(range(60, 1501, 60))
# input, pictures, further arguments, most pixels that differ, by how much of 255 at most, pixels that may differ by more
RUNS = {
    'menu': (MENU, EVERY, [], 42, 3, 0),
    'town': (TOWN, EVERY + [2000, 2020, 2050, 2070, 2100, 2200, 2400, 2590], ['--level', 'OT_oldtownridealong'], 4, 2, 1),
}


def skip(why):
    print('skipped:', why)
    sys.exit(77)


def picture(path):
    """Width, bytes of a pixel and the bytes of an 8 bit RGB(A) PNG."""
    data = path.read_bytes()
    at, packed = 8, b''
    while at < len(data):
        size, kind = struct.unpack_from('>I4s', data, at)
        if kind == b'IHDR':
            width, height, depth, colour, _, _, interlaced = struct.unpack_from('>IIBBBBB', data, at + 8)
            assert depth == 8 and colour in (2, 6) and not interlaced, path
        elif kind == b'IDAT':
            packed += data[at + 8:at + 8 + size]
        at += size + 12
    raw, each = zlib.decompress(packed), 3 if colour == 2 else 4
    row, out, above = width * each, bytearray(), bytes(width * each)
    for y in range(height):
        kind, line = raw[y * (row + 1)], bytearray(raw[y * (row + 1) + 1:(y + 1) * (row + 1)])
        if kind == 2:
            line = bytearray((a + b) & 255 for a, b in zip(line, above))
        elif kind:
            for i in range(row):
                left, up, corner = (line[i - each], above[i], above[i - each]) if i >= each else (0, above[i], 0)
                if kind == 1:
                    guess = left
                elif kind == 3:
                    guess = (left + up) >> 1
                else:
                    a, b, c = abs(up - corner), abs(left - corner), abs(left + up - 2 * corner)
                    guess = left if a <= b and a <= c else up if b <= c else corner
                line[i] = (line[i] + guess) & 255
        out += line
        above = line
    return width, each, bytes(out)


def main():
    program, folder, name = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve(), sys.argv[3]
    game = os.environ.get('FSW_TEST_TH_INSTALL')
    if not game:
        skip('FSW_TEST_TH_INSTALL is not set')
    places = [Path(p) for p in ('/usr/share/vulkan/icd.d', '/etc/vulkan/icd.d', '/usr/lib/x86_64-linux-gnu/GL/vulkan/icd.d')]
    driver = next((str(f) for p in places for f in sorted(p.glob('lvp_icd*.json'))), None)
    if not driver:
        skip("Mesa's software renderer is not installed")
    keys, frames, more, most, furthest, loose = RUNS[name]
    shutil.rmtree(folder, ignore_errors=True)
    folder.mkdir(parents=True)
    (folder / 'keys.route').write_text('FSWROUTE 30\n' + keys.replace('|', '\n') + '\n')
    (folder / 'settings.ini').write_text('[display]\nanti_aliasing = 0\n')
    for way in ('fans', 'lists'):
        out = folder / way
        out.mkdir()
        env = dict(os.environ, VK_DRIVER_FILES=driver, VK_ICD_FILENAMES=driver, SDL_AUDIODRIVER='dummy', HOME=str(out / 'home'),
                   **{f'XDG_{x}_HOME': str(out / 'home' / x.lower()) for x in ('DATA', 'CONFIG', 'STATE', 'CACHE')})
        env.pop('FSW_DEV_NO_FANS', None)
        if way == 'lists':
            env['FSW_DEV_NO_FANS'] = '1'
        shutil.copy(folder / 'settings.ini', out / 'settings.ini')
        with open(out / 'output.txt', 'w') as output:
            subprocess.run([program, '--hidden', '--silent', '--data', game, '--user', out / 'user', '--settings', out / 'settings.ini',
                            '--step', '33', '--seed', '1', '--size', '640x360', '--input', folder / 'keys.route',
                            '--frames', str(frames[-1] + 10), '--screenshot', out / 'p', ','.join(map(str, frames)), *more],
                           env=env, stdout=output, stderr=subprocess.STDOUT, check=True)
        log = (out / 'output.txt').read_text(errors='replace')
        if 'null display' in log:
            skip('no Vulkan device')
        if ('triangle fans as lists' in log) != (way == 'lists'):
            sys.exit(f'{way}: the program did not draw that way, see {out}')
    pictures = sorted((folder / 'fans').glob('*.png'))
    if len(pictures) != len(frames):
        sys.exit(f'{len(pictures)} pictures of {len(frames)}, see {folder}')
    failed = differ = 0
    for one in pictures:
        width, each, a = picture(one)
        width2, each2, b = picture(folder / 'lists' / one.name)
        assert (width, each, len(a)) == (width2, each2, len(b)), one.name
        off = {}  # pixel: by how much
        for i in range(len(a)) if a != b else ():
            if a[i] != b[i] and i % each < 3:
                off[i // each] = max(off.get(i // each, 0), abs(a[i] - b[i]))
        far = max(off.values(), default=0)
        differ += bool(off)
        if len(off) > most or sum(by > furthest for by in off.values()) > loose:
            failed += 1
            print(f'{one.name}: {len(off)} pixels differ, by up to {far}')
        elif off:
            print(f'{one.name}: {len(off)} pixels, by up to {far}: within the limits')
    if len(set(p.read_bytes() for p in pictures)) < len(pictures) // 2:
        sys.exit('the pictures are all the same')
    print(f'{len(pictures)} pictures, {differ} not equal, {failed} beyond {most} pixels or {furthest} of 255')
    sys.exit(1 if failed else 0)


main()
