#include "fswth/libraries/menu/controls/CUIDefaultCallbacks.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

const wchar *CUIDefaultCallbacks::DefaultTextCallBack(CRC key) {
    return LocationGetString(key);
}

}  // namespace fswth
