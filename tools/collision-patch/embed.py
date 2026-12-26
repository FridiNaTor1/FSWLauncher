"""Emit bounded C++ strings without a platform-specific binary linker."""
from pathlib import Path
import sys


def emit(out, source):
    data = source.read_bytes()
    print('        static constexpr char bytes[] =', file=out)
    for start in range(0, len(data), 256):
        print('"' + ''.join(f'\\{b:03o}' for b in data[start:start+256]) + '"', file=out)
    print('        ;\n        return {bytes, sizeof(bytes) - 1};', file=out)


if __name__ == '__main__':
    with open(sys.argv[1], 'w') as out:
        print('#include "main/collision_patch.h"', file=out)
        print('#include "main/motion_patch.h"', file=out)
        print('std::string_view fsw::MotionPatch() {', file=out)
        emit(out, Path(sys.argv[2]))
        print('}', file=out)
        print('std::span<const char> fsw::CollisionPatch([[maybe_unused]] std::string_view level) {', file=out)
        for source in map(Path, sys.argv[3:]):
            print(f'    if (level == "{source.stem}") {{', file=out)
            emit(out, source)
            print('    }', file=out)
        print('    return {};\n}', file=out)
