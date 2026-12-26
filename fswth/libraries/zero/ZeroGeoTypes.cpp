#include "fswth/libraries/zero/ZeroGeoTypes.h"

namespace fswth {

const ZeroColor ZeroColor::WHITE = ZeroColor(0xffffffff);
const ZeroColor ZeroColor::RED = ZeroColor(0xffff0000);
const ZeroColor ZeroColor::GREEN = ZeroColor(0xff00ff00);
const ZeroColor ZeroColor::BLUE = ZeroColor(0xff0000ff);
const ZeroColor ZeroColor::YELLOW = ZeroColor(0xffffff00);
const ZeroColor ZeroColor::CYAN = ZeroColor(0xff00ffff);

int ZeroRect::Clip(ZeroRect &Source) {
    // bits: left, above, right, below of Source (the right and bottom edges are inside)
    const auto Outside = [&](int x, int y) {
        return (x < Source.x0 ? 8 : 0) | (y < Source.y0 ? 2 : 0) | (x > Source.x1 ? 4 : 0) | (y > Source.y1 ? 1 : 0);
    };
    const int first = Outside(x0, y0), last = Outside(x1, y1);
    if (first & last)
        return -1;
    if (!first && !last)
        return 0;
    if (first & 8)
        x0 = Source.x0;
    if (first & 2)
        y0 = Source.y0;
    if (last & 4)
        x1 = Source.x1;
    if (last & 1)
        y1 = Source.y1;
    return 1;
}

}  // namespace fswth
