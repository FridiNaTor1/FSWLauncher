"""What stands behind walls isn't drawn (managers/occlusion.h): the pictures have to be the same as with all of it.
python3 hidden_things.py FSWTH FOLDER [LEVEL [PICTURE OPTIONS]]

The camera's flight between the houses at the start of a level, once with everything in the picture and once without what is
hidden. Beside an edge a wall may cover a hair more than what is drawn: single pixels may differ, nothing that anyone could see.
Needs the installed game (FSW_TEST_TH_INSTALL); 77: skipped."""
import os
import re
import shutil
import subprocess
import sys
import zlib
from pathlib import Path

KEYS = 'FSWROUTE 30\n' + ''.join(f'{n} Cross 2\n' for n in range(5, 95, 10))  # past the film
PICTURES = list(range(50, 600, 9))
WIDTH, HEIGHT = 480, 270
MOST = 6  # connected pixels


def skip(why):
    print('skipped:', why)
    sys.exit(77)


def pixels(file):
    """Rows of a PNG of 8 bits a channel, and the channels"""
    data, at, packed = file.read_bytes(), 8, b''
    while at < len(data):
        size, kind = int.from_bytes(data[at:at + 4], 'big'), data[at + 4:at + 8]
        body = data[at + 8:at + 8 + size]
        if kind == b'IHDR':
            width, height, channels = int.from_bytes(body[:4], 'big'), int.from_bytes(body[4:8], 'big'), {2: 3, 6: 4}[body[9]]
        elif kind == b'IDAT':
            packed += body
        at += 12 + size
    raw, stride, before, rows = zlib.decompress(packed), width * channels, bytearray(width * channels), []
    for y in range(height):
        kind, row = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        if kind == 2:
            row = bytearray((a + b) & 255 for a, b in zip(row, before))
        elif kind:
            for x in range(stride):
                left, up, corner = row[x - channels] if x >= channels else 0, before[x], before[x - channels] if x >= channels else 0
                if kind == 1:
                    row[x] = (row[x] + left) & 255
                elif kind == 3:
                    row[x] = (row[x] + (left + up) // 2) & 255
                else:
                    guess = left + up - corner
                    a, b, c = abs(guess - left), abs(guess - up), abs(guess - corner)
                    row[x] = (row[x] + (left if a <= b and a <= c else up if b <= c else corner)) & 255
        rows.append(row)
        before = row
    return rows, channels


def largest(one, other):
    """The largest connected spot of pixels that differ by more than 8 of 255, and where it is"""
    if one.read_bytes() == other.read_bytes():
        return 0, None
    (a, channels), (b, _) = pixels(one), pixels(other)
    left = {(x // channels, y) for y, (p, q) in enumerate(zip(a, b)) if p != q for x in range(len(p)) if abs(p[x] - q[x]) > 8}
    best, place = 0, None
    while left:
        spot = [left.pop()]
        for x, y in spot:
            near = {(x + i, y + j) for i in (-1, 0, 1) for j in (-1, 0, 1)} & left
            left -= near
            spot += near
        if len(spot) > best:
            best, place = len(spot), spot[0]
    return best, place


def main():
    program, folder = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
    level = sys.argv[3] if len(sys.argv) > 3 else 'HB_houseboats'
    options = ''.join(',' + o for o in sys.argv[4:])
    game = os.environ.get('FSW_TEST_TH_INSTALL')
    if not game:
        skip('FSW_TEST_TH_INSTALL is not set')
    places = [Path(p) for p in ('/usr/share/vulkan/icd.d', '/etc/vulkan/icd.d', '/usr/lib/x86_64-linux-gnu/GL/vulkan/icd.d')]
    driver = next((str(f) for p in places for f in sorted(p.glob('lvp_icd*.json'))), None)
    if not driver:
        skip("Mesa's software renderer is not installed")
    shutil.rmtree(folder, ignore_errors=True)
    folder.mkdir(parents=True)
    (folder / 'keys.route').write_text(KEYS)

    def run(name, hides):
        out = folder / name
        out.mkdir()
        (out / 'settings.ini').write_text('[display]\nanti_aliasing = 0\n')
        env = dict(os.environ, VK_DRIVER_FILES=driver, VK_ICD_FILENAMES=driver, LP_NUM_THREADS='2', SDL_AUDIODRIVER='dummy', HOME=str(out / 'home'),
                   **{f'XDG_{x}_HOME': str(out / 'home' / x.lower()) for x in ('DATA', 'CONFIG', 'STATE', 'CACHE')})
        with open(out / 'output.txt', 'w') as output:
            result = subprocess.run(
                [program, '--hidden', '--silent', '--data', game, '--user', out / 'user', '--settings', out / 'settings.ini', '--step', '33',
                 '--seed', '1', '--size', f'{WIDTH}x{HEIGHT}', '--level', level, '--input', folder / 'keys.route', '--picture-each', '9:3',
                 '--frames', str(PICTURES[-1] + 5), '--picture', f'one_pass=1,known_draws=1,standing=1,occlusion={hides}{options}',
                 '--screenshot', out / 'p', ','.join(map(str, PICTURES))],
                env=env, stdout=output, stderr=subprocess.STDOUT, check=False).returncode
        log = (out / 'output.txt').read_text(errors='replace')
        if 'null display' in log:
            skip('no Vulkan device')
        if result:
            sys.exit(f'{name}: ended with {result}, see {out / "output.txt"}')
        return out, re.search(r'hidden: (\d+) of (\d+) things, (\d+) of (\d+) parts', log)

    (whole, none), (part, count) = run('whole', 0), run('part', 1)
    if none or not count:
        sys.exit('nothing was hidden, or something where nothing should be')
    things, parts = int(count[1]) / max(1, int(count[2])), int(count[3]) / max(1, int(count[4]))
    names = [f'p-{n}.png' for n in PICTURES]
    if len({(whole / n).read_bytes() for n in names}) < len(names) // 2:
        sys.exit('the pictures are all the same')
    spots = {n: largest(whole / n, part / n) for n in names}
    worst = max(names, key=lambda n: spots[n][0])
    print(f'{level}: {100 * things:.0f} % of the things and {100 * parts:.0f} % of the parts are hidden; {len(names)} pictures, '
          f'{sum(s[0] > 0 for s in spots.values())} differ, the largest spot has {spots[worst][0]} pixels ({worst}, {spots[worst][1]})')
    if parts < 0.5:
        sys.exit('fewer are hidden than should be')
    sys.exit(spots[worst][0] > MOST)


main()
