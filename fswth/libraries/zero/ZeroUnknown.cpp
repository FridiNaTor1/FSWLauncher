#include "fswth/libraries/zero/ZeroUnknown.h"

#include "fswth/runtime/unported.h"

namespace fswth {

const ZeroRttiInfo ZeroUnknown::rtti("ZeroUnknown");

ZeroUnknown::ZeroUnknown(CLoadData *) : ref(1) {
    UNPORTED("ZeroUnknown::ZeroUnknown");  // inlined
}

}  // namespace fswth
