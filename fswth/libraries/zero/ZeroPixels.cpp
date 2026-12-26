#include "fswth/libraries/zero/ZeroPixels.h"

namespace fswth {

void GetPixelMaskAndScale(unsigned int mask, unsigned int &shift, unsigned int &scale) {
    for (shift = 0; !(mask & 1) && shift < 32; shift++)
        mask >>= 1;
    scale = 0;
    for (unsigned int bit = 0x80; !(mask & bit) && scale < 8; bit >>= 1)
        scale++;
}

}  // namespace fswth
