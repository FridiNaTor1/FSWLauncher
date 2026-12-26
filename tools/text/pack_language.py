"""Compile project-owned UTF-8 tables to the installer's little-endian LNG resource."""
import re
import struct
import sys
from pathlib import Path

from menu_text import crc


def compile_table(paths):
    entries = {}
    escapes = {'n': '\n', 't': '\t', 'r': '\r', '\\': '\\'}
    for path in paths:
        for line in Path(path).read_text(encoding='utf-8').splitlines():
            if not line or line.startswith('#'):
                continue
            name, value = line.split('\t', 1)
            if name.endswith(('@kbm', '@touch', '@vr', '@hands')):  # runtime variants selected by menu_text
                continue
            key = int(name, 16) if name.startswith('0x') else crc(name)
            entries[key] = re.sub(r'\\(.)', lambda m: escapes[m[1]], value)
    pool = bytearray(2)
    index = bytearray()
    for key, value in sorted(entries.items()):
        index.extend(struct.pack('<II', key, len(pool)))
        pool.extend((value + '\0').encode('utf-16le'))
    return struct.pack('<III', len(entries), len(entries), len(pool)) + index + pool


if __name__ == '__main__':
    Path(sys.argv[1]).write_bytes(compile_table(sys.argv[2:]))
