"""The PS Vita's programs are compiled beforehand: what is drawn with one that its file lacks isn't in the picture at all.
python3 vita_programs.py TH_PROGRAM_LIST programs.txt programs.fswp

The list in the tree has to be the one of what the materials ask for now, and the file has to hold every program of it.
Which ones a run really asks for: fswth --vita-programs (known_draws.py does it)."""
import struct
import subprocess
import sys
from pathlib import Path


def main():
    asked = {int(n, 16) for n in subprocess.run([sys.argv[1]], stdout=subprocess.PIPE, check=True, text=True).stdout.split()}
    listed = {int(n, 16) for n in Path(sys.argv[2]).read_text().split()}
    packed = Path(sys.argv[3]).read_bytes()
    kind, count, _ = struct.unpack_from('<8sII', packed)
    if kind.rstrip(b'\0') != b'FSWGXP1':
        sys.exit('this is no file of programs')
    held = set()
    for i in range(count):
        key, start, size = struct.unpack_from('<QII', packed, 16 + 16 * i)
        if size and packed[start:start + 4] == b'GXP\0' and start + size <= len(packed):
            held.add(key)
    print(f'{len(asked)} programs asked for, {len(listed)} in the list, {len(held)} in the file')
    wrong = 0
    for what, keys in (('asked for but not in the list', asked - listed), ('in the list but not asked for', listed - asked),
                       ('in the list but not in the file', listed - held)):
        for key in sorted(keys):
            print(f'{key:016x} is {what}')
        wrong += len(keys)
    if wrong:
        sys.exit('th_program_list writes the list, tools/vita/th-shaders.py the sources and the file')


if __name__ == '__main__':
    main()
