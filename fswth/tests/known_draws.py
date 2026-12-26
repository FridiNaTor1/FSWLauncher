"""Draws that are known from the picture before (libraries/graphic/graphicxb/XBKnownDraws), while what they hang on changes:
the picture's settings and its size, the mission that starts again. python3 known_draws.py FSWTH FOLDER [PICTURE OPTIONS]

The first run draws all as ever and compares each draw with what is known of it (--check-draws). The other two, with known
draws and without, have to give the same pictures, byte for byte: Mesa's software renderer draws the same one twice. Only
every third step has a picture, for the sake of time, and those that are compared.
With two_lists=1 overlap=1 a second thread records most of each picture, and the next step begins meanwhile: the first run finds
who changes what that thread reads without saying so (drawn_beside.h), and the last one draws without either.
Needs the installed game (FSW_TEST_TH_INSTALL); 77: skipped."""
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

KEYS = """FSWROUTE 30
20 LY:0 40
70 Cross 3
90 Triangle 20
130 LX:255 15
170 Cross 40
250 LY:0 30
"""
# samples, anisotropy, scale, size (runtime/debug_menu.cpp); then all is freed and read again
COMMANDS = """60 picture 4 16 100
100 picture 1 1 50
140 picture 1 1 100 256 144
180 picture 2 4 100 480 270
220 restart
310 picture 1 1 100
"""
PICTURES = [50, 59, 60, 61, 62, 70, 99, 100, 101, 102, 110, 139, 140, 141, 142, 150, 179, 180, 181, 182, 190, 219, 280, 309, 311, 330]


def skip(why):
    print('skipped:', why)
    sys.exit(77)


def main():
    program, folder = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
    options = ''.join(',' + o for o in sys.argv[3:])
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
    (folder / 'commands.txt').write_text(COMMANDS)

    def run(name, known, more):
        out = folder / name
        out.mkdir()
        (out / 'settings.ini').write_text('[display]\nanti_aliasing = 0\n')
        env = dict(os.environ, VK_DRIVER_FILES=driver, VK_ICD_FILENAMES=driver, LP_NUM_THREADS='2', SDL_AUDIODRIVER='dummy', HOME=str(out / 'home'),
                   **{f'XDG_{x}_HOME': str(out / 'home' / x.lower()) for x in ('DATA', 'CONFIG', 'STATE', 'CACHE')})
        with open(out / 'output.txt', 'w') as output:
            result = subprocess.run(
                [program, '--hidden', '--silent', '--data', game, '--user', out / 'user', '--settings', out / 'settings.ini', '--step', '33',
                 '--seed', '1', '--size', '320x180', '--level', 'OT_oldtownridealong', '--input', folder / 'keys.route',
                 '--debug-commands', folder / 'commands.txt', '--picture-each', '3', '--frames', str(PICTURES[-1] + 5),
                 '--picture', f'known_draws={known}{options}' + ('' if known else ',two_lists=0,overlap=0'), '--screenshot', out / 'p', *more],
                env=env, stdout=output, stderr=subprocess.STDOUT, check=False).returncode
        log = (out / 'output.txt').read_text(errors='replace')
        if 'null display' in log:
            skip('no Vulkan device')
        count = re.search(r'known draws: (\d+) of (\d+) items', log)
        share = 100 * int(count[1]) / max(1, int(count[2])) if count else 0
        print(f'{name}: ended with {result}, {share:.1f} % known')
        if known != (share > 75):
            sys.exit(f'{name}: not so many are known as should be, see {out}')
        if result:
            sys.exit(f'{name}: see {out / "output.txt"}')
        return out

    list = Path(__file__).resolve().parents[1] / 'libraries/graphic/graphicxb/gxm/programs.txt'
    run('checked', 1, [str(PICTURES[-1]), '--check-draws', '--vita-programs', str(list)])
    every = [','.join(map(str, PICTURES))]
    known, anew = run('known', 1, every), run('anew', 0, every)
    names = [f'p-{n}.png' for n in PICTURES]
    differ = [n for n in names if (known / n).read_bytes() != (anew / n).read_bytes()]
    if len({(known / n).read_bytes() for n in names}) < len(names) // 2:
        sys.exit('the pictures are all the same')
    print(f'{len(names)} pictures, {len(differ)} differ', *differ)
    sys.exit(1 if differ else 0)


main()
