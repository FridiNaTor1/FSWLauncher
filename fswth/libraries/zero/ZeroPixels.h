#pragma once
#include "fswth/fwd.h"

namespace fswth {

class ZeroColorFormat {
public:
    unsigned int mask;
    unsigned int shift;
    unsigned int scale;
};

class ZeroPixelFormat {
public:
    int bitCount;
    ZeroColorFormat red;
    ZeroColorFormat green;
    ZeroColorFormat blue;
    ZeroColorFormat alpha;
};

void GetPixelMaskAndScale(unsigned int mask, unsigned int &shift, unsigned int &scale);

}  // namespace fswth
