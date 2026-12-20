#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Write a save folder in the port's layout (fsw/ui/profile.h, notes/SAVES.md) for menu tests and size checks:
N profiles, and for the first one checkpoint saves and named replays.

  saves_fixture.py OUT [--profiles 30] [--replays 30] [--chapter 1 --points 30] [--first NAME]
                       [--checkpoint FILE] [--replay FILE]

Checkpoint and replay contents are placeholders (the menus list names without opening the streams) unless real
files are given."""
import argparse
import struct
import zlib
from pathlib import Path

# CalcCRC (engine/interface/crc.h): CRC-32/BZIP2 (polynomial 0x04c11db7, MSB first, init and final XOR ~0)
TABLE = []
for i in range(256):
    c = i << 24
    for _ in range(8):
        c = ((c << 1) ^ 0x04c11db7) if c & 0x80000000 else c << 1
    TABLE.append(c & 0xffffffff)


def calc_crc(data):
    crc = 0xffffffff
    for b in data:
        crc = ((crc << 8) & 0xffffffff) ^ TABLE[((crc >> 24) ^ b) & 255]
    return crc ^ 0xffffffff


def wrap(kind, payload, version=1):
    return b'FSWP' + struct.pack('<HHII', version, kind, len(payload), calc_crc(payload)) + payload


def profile_record(name, difficulty=0):
    body = name.encode()[:15].ljust(16, b'\0')
    body += struct.pack('<iII', difficulty, 0, 0)
    body += struct.pack('<fff7i', 1.0, 1.0, 1.0, 250, 1, 0, 0, 0, 1, 0)
    body += struct.pack('<3i', 0, 0, 1)
    return wrap(2, body)


def list_record(names):
    body = struct.pack('<I', len(names)) + b''.join(bytes([len(n)]) + n.encode() for n in names)
    return wrap(1, body + struct.pack('<iiB', 0, 5, 0))


def write(root, profiles=30, chapter=1, points=30, replays=30, first='ALPHA', checkpoint=None, replay=None):
    """The folder `root`; `checkpoint` / `replay`: bytes for every save / replay instead of the placeholders."""
    names = [first] + [f'SQUAD{i:02d}' for i in range(2, profiles + 1)]
    root = Path(root)
    (root / 'Profiles').mkdir(parents=True, exist_ok=True)
    (root / 'Profiles-Settings').write_bytes(list_record(names))
    for i, name in enumerate(names):
        d = root / 'Profiles' / name
        d.mkdir(exist_ok=True)
        (d / 'Profile-Settings').write_bytes(profile_record(name, i % 2))
    top = root / 'Profiles' / first
    ch = chapter + 1
    if points:
        kind = 'Oscar' if chapter else 'Kilo'
        (top / f'Solo-Ch{ch} Save2({kind})').write_bytes(checkpoint or f'FSW-{kind}-1 fixture'.encode())
        for s in range(points - 1):
            label = f'Point{s + 1:02d}'
            (top / f'Solo-Ch{ch} Save{s + 3}({label})').write_bytes(checkpoint or
                                                                    f'FSW-Report-1 {label}\nfixture'.encode())
    for r in range(replays):
        (top / f'Replay-Mission {r + 1:02d}').write_bytes(replay or b'fixture')
    return names


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('out', type=Path)
    ap.add_argument('--profiles', type=int, default=30)
    ap.add_argument('--replays', type=int, default=30)
    ap.add_argument('--chapter', type=int, default=1, help='chapter index of the timeline saves')
    ap.add_argument('--points', type=int, default=30, help='Oscar + reports on that chapter')
    ap.add_argument('--first', default='ALPHA')
    ap.add_argument('--checkpoint', type=Path, help='a real checkpoint file for every save (size checks)')
    ap.add_argument('--replay', type=Path, help='a real replay file for every replay (size checks)')
    args = ap.parse_args()
    names = write(args.out, args.profiles, args.chapter, args.points, args.replays, args.first,
                  args.checkpoint.read_bytes() if args.checkpoint else None,
                  args.replay.read_bytes() if args.replay else None)
    print(f'{len(names)} profiles, {args.points} saves on chapter {args.chapter + 1}, {args.replays} replays in '
          f'{args.out}')


if __name__ == '__main__':
    main()
