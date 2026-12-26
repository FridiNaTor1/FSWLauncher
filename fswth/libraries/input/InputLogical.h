#pragma once
#include "fswth/fwd.h"

namespace fswth {

struct InputLogicalDigital {
    unsigned short _RepeatCDTimer;
    unsigned char _RepeatCount;
    int _Event;
    int _Action;
    int _Param;
    bool _bLogical : 1;
    bool _bPrevLogical : 1;
    bool _bPhysical : 1;
    bool _bWaitForClear : 1;
};

struct InputLogicalAnalog {
    int _Value;
    int _Action;
    int _Param;
};

}  // namespace fswth
