"""An object's matrices are written by ZeroObject's functions alone: they take away the mark by which what stands settled is passed over
(ZeroObject::FLAG_SETTLED). A write past them leaves a part of a figure or a car where it was before.

    matrix_writers.py DIRECTORY      1: there are others, a line for each
"""
import re
import sys
from pathlib import Path

# The functions themselves
ALLOWED = {'libraries/zero/ZeroObject.h', 'libraries/zero/ZeroObject.cpp'}
MATRIX = r'\b_(?:Local|World)Mtx\b'
PART = r'(?:\s*\.\s*\w+|\s*\[[^\]]*\])*'
PATH = r'&?\s*(?:[\w>.\-]|\(\))*'  # &GetParent()->
CAST = r'(?:(?:static|reinterpret)_cast<[^>]*>\s*\(|\([\w\s]*\*\))?\s*'
WRITES = [
    # = += -= *= /= of the whole or of a part
    re.compile(MATRIX + PART + r'\s*(?:[-+*/]?=)(?!=)'),
    # by a function of the matrix or of a row that changes it
    re.compile(MATRIX + PART + r'\s*\.\s*(?:Set\w*|Normalize\w*|Transpose|Invert|Identity|Rotate(?!Vector)\w*|Scale\w*|Translate\w*)\s*\('),
    # by a pointer or a reference that isn't const
    re.compile(r'(?<!const )\b[A-Za-z_]\w*\s*[&*]\s*\w+\s*(?:=|\{)\s*' + CAST + PATH + MATRIX),
    re.compile(r'(?:memcpy|memset|memmove|MatrixMultiply)\s*\(\s*' + CAST + PATH + MATRIX),
]
COMMENT = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"', re.S)


def writers(root):
    for path in sorted(root.rglob('*')):
        if path.suffix not in ('.cpp', '.h') or path.relative_to(root).as_posix() in ALLOWED:
            continue
        text = COMMENT.sub(lambda m: re.sub(r'[^\n]', ' ', m[0]), path.read_text(encoding='utf-8', errors='replace'))
        for pattern in WRITES:
            for m in pattern.finditer(text):
                line = text.count('\n', 0, m.start()) + 1
                yield f'{path.relative_to(root).as_posix()}:{line}: {" ".join(m[0].split())}'


if __name__ == '__main__':
    found = sorted(set(writers(Path(sys.argv[1]))))
    print('\n'.join(found))
    print(f'{len(found)} writes past ZeroObject')
    sys.exit(bool(found))
