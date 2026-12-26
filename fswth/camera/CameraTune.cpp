#include "fswth/camera/CameraTune.h"

namespace fswth {

CameraTune g_CameraTune;

void CameraTune::Clear() {
    CameraTuneClear();
}

CameraTune::CameraTune() {
    Clear();
}

}  // namespace fswth
