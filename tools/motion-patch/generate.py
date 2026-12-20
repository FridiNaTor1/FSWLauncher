"""Generate a sparse PAL simulation patch from the decoded soldier sets."""
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

LEVELS = ['training1'] + [f'Chapter{i}_{j}' for i in range(1, 7)
                          for j in (1, 2) if (i, j) != (5, 2)] + ['Epilogue1', 'Epilogue2']


def read(tool, install, level, loose, patched=False):
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / "tracks"
        subprocess.run([tool, install, level, path] + (["--patched"] if patched else []), check=True)
        data = path.read_bytes()
    if data[0] != loose:
        raise ValueError(f"unexpected platform for {install}")
    tracks = {}
    offset = 1
    while offset < len(data):
        clip, bone, positions, rotations = struct.unpack_from('<IIHH', data, offset)
        offset += 12
        split = offset + 4 + positions * 6
        end = split + rotations * 8
        record = data[offset:split], data[split:end]
        if end > len(data) or tracks.setdefault((clip, bone), record) != record:
            raise ValueError((level, clip, bone))
        offset = end
    return tracks


def generate(tool, pal, pc, output):
    changed = {}
    for level in LEVELS:
        source = read(tool, pal, level, False)
        other = read(tool, pc, level, True)
        for key, (pos, rot) in source.items():
            p, r = other[key]
            if (pos, rot) == (p, r):
                continue
            fields = struct.pack('<HH', (len(pos)-4)//6 if pos != p else 65535,
                                 len(rot)//8 if rot != r else 65535)
            record = fields + (pos if pos != p else b'') + (rot if rot != r else b'')
            if changed.setdefault(key, record) != record:
                raise ValueError(f"inconsistent exports for {key} at {level}")
        print(level, len(source), len(changed), flush=True)
    raw = b''.join(struct.pack('<II', *key) + changed[key] for key in sorted(changed))
    Path(output).write_bytes(struct.pack('<4sI', b'FSM1', len(raw)) + zlib.compress(raw, 9))


def verify(tool, pal, pc, xbox):
    for level in LEVELS:
        source = read(tool, pal, level, False)
        for install in [pal, pc] + ([] if level.startswith("Epilogue") else [xbox]):
            result = read(tool, install, level, install != pal, True)
            errors = [key for key, value in source.items() if result.get(key) != value]
            if errors:
                raise ValueError((level, install, len(errors), errors[0]))
            print(level, install, len(source), "tracks exact", flush=True)


if __name__ == '__main__':
    if sys.argv[1] == '--verify':
        verify(*sys.argv[2:])
    else:
        generate(*sys.argv[1:])
