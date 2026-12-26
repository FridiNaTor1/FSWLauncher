"""What a level leaves in memory: one sitting with a mission lost and tried again, left for the menu and deployed again.

usage: level_memory.py <fsw> <folder for the run>

After every level the log has a line "between levels: N KiB of the heap in use": everything of the old level is freed
by then and nothing of the next one is read. What a level leaves behind adds up, and a handheld with a fixed heap ends
in the third mission of an evening, so
- at the same point of every round the number stays the same (from the second round on: the first one fills the tables
  the program keeps for good), and
- after a mission it is hardly larger than after the menu, because the next level's files are read before its own
  tables replace the old ones.

Data: FSW_TEST_INSTALL (PS2) and FSW_TEST_PC_INSTALL, each when set; exit code 77 without either.
"""
import os
import pathlib
import re
import subprocess
import sys

ROUNDS = 3
MORE = 256   # KiB more than one round before (the workers' own buffers come and go)
LEFT = 4096  # KiB more after a mission than after the menu
FRAMES = 11000


def route():
    """Presses at 60 Hz, counted from each mission's own first tick (the Mission anchor). Chapter 2 is lost at tick 400
    and tried again; the next time it is left through the pause menu before that. The Deploy menu then offers Chapter 1."""
    out = ['FSWROUTE']
    at = 1000
    for _ in range(ROUNDS):
        out += [f'{at} Mission', f'{at + 1340} Cross']  # "try again"
        at += 1400
    for n in range(ROUNDS):
        out += [f'{at} Mission']
        if n:  # Chapter 1: the first visit's prompt and the films
            out += [f'{at + t} Cross' for t in range(300, 900, 50)]
            at += 700
        at += 300
        out += [f'{at} Start', f'{at + 40} Up', f'{at + 60} Cross', f'{at + 100} Left', f'{at + 120} Cross']  # Retreat, Yes
        out += [f'{at + 400} Cross', f'{at + 500} Cross', f'{at + 600} Cross']  # Play, Solo, Deploy
        at += 700
    return '\n'.join(out + [f'{at} Mission', f'{at + 100} Cross', ''])


def run(fsw, out, data):
    (out / 'saves').mkdir(parents=True, exist_ok=True)
    (out / 'fsw.ini').write_text('[game]\nlanguage = ENG\n[audio]\nvoice=0\n')
    (out / 'rounds.route').write_text(route())
    log = out / 'boot.log'
    # DEATHHACK: the switch the game itself loses a mission with. A lost mission repeats its orders.
    env = dict(os.environ, FSW_DEV_DEPLOY='C2', FSW_DEV_TEAMORDERS='400:set:DEATHHACK', VK_DRIVER_FILES='/dev/null',
               MALLOC_ARENA_MAX='1')  # (the count is the main arena's)
    done = subprocess.run([fsw, '--headless', '--size', '320x240', '--data', data, '--settings', out / 'fsw.ini', '--saves',
                           out / 'saves', '--replay', out / 'rounds.route', '--frames', str(FRAMES), '--log', log, '--quiet'],
                          env=env, timeout=600, stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT)
    if done.returncode:
        sys.exit(f'fsw ended with {done.returncode}, see {log}')
    text = log.read_text(errors='replace')
    # the levels in their order, each with the heap in use before it was read (none for the first)
    return re.findall(r'(?:between levels: (\d+) KiB.*\n(?:.*\n){0,3}?)?.*RunLevel: level (\S+)\.pak', text)


def check(name, runs):
    lost, left = 'Chapter1_2', 'Chapter1_1'
    levels = [level for _, level in runs]
    if levels != ['shell'] + [lost] * (ROUNDS + 1) + ['shell', left] * ROUNDS:
        sys.exit(f'{name}: not the expected levels: {levels}')
    heap = [int(kib or 0) for kib, _ in runs]
    first, retry, rest = heap[1], heap[2:2 + ROUNDS], heap[2 + ROUNDS:]
    menu, mission = rest[0::2], rest[1::2]
    print(f'{name}: {first} KiB after the first menu; lost and tried again {retry}; left for the menu {menu}; '
          f'deployed again {mission}')
    bad = [f'{what} grows from round to round: {values}' for what, values in
           (('trying again', retry), ('leaving for the menu', menu), ('deploying', mission)) if values[-1] - values[-2] > MORE]
    if retry[0] - first > LEFT:
        bad.append(f'a mission leaves {retry[0] - first} KiB more than the menu')
    if bad:
        sys.exit(f'{name}: ' + '; '.join(bad))


def main():
    fsw, folder = sys.argv[1], pathlib.Path(sys.argv[2])
    installs = [(name, os.environ[key]) for name, key in (('ps2', 'FSW_TEST_INSTALL'), ('pc', 'FSW_TEST_PC_INSTALL'))
                if os.environ.get(key)]
    if not installs:
        print('SKIPPED: FSW_TEST_INSTALL and FSW_TEST_PC_INSTALL are not set')
        sys.exit(77)
    for name, data in installs:
        check(name, run(fsw, folder / name, data))


if __name__ == '__main__':
    main()
