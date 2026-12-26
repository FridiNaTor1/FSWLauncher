"""The corrections of fswth/data/simulation as C++ (the emitter is the first game's)."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'collision-patch'))
from embed import emit  # noqa: E402

with open(sys.argv[1], 'w') as out:
    print('#include "import/corrections.h"', file=out)
    print('std::string_view fswth::import::CorrectionsFile() {', file=out)
    if len(sys.argv) > 2:
        emit(out, Path(sys.argv[2]))
    else:
        print('        return {};', file=out)
    print('}', file=out)
