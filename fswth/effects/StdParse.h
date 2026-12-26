#pragma once
#include "fswth/fwd.h"

namespace fswth {

class StdParse {
public:
    static VNode *ParseNumericVNode(TBuf *tBuf);
    static VNode *ParseStringVNode(TBuf *tBuf);
    static VNode *ParseAtomicVNode(TBuf *tBuf);
};

}  // namespace fswth
