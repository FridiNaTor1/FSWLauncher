#include "render/display_remap.h"

#include <cmath>

#include "render/frame_layout.h"

namespace fsw::render {

// DoRemap's sprite: V runs 0.5 .. 448.5 over the 512 lines; the GS samples line y at its top edge (integer y), nearest
// texel = floor(V) = floor(0.5 + y * 448 / 512).
int RemapTargetRow(int line) { return (2 * line * int(kFrameHeight) + kDisplayHeight) / (2 * kDisplayHeight); }

int RemapFirstLine(int ty) {
    int line = (ty * kDisplayHeight) / int(kFrameHeight);
    while (line > 0 && RemapTargetRow(line - 1) >= ty) --line;
    while (line < kDisplayHeight - 1 && RemapTargetRow(line) < ty) ++line;
    return line;
}

uint16_t PcGammaRamp(int i, int top) {
    if (i <= kPcGammaLow) return 0;
    if (i >= top) return 0xffff;
    // x87: t = (i - low) / (float)(top - low); the sum stored as a float (fstp dword), clamped to 1, x 65535, __ftol2
    const double t = double(i - kPcGammaLow) / double(float(top - kPcGammaLow));
    const double wave = (std::sin((t - 0.25) * double(6.2831855f)) + 1.0) * double(0.08f);
    float v = float(wave + (t + 1.0) * t * 0.5);
    if (v > 1.0f) v = 1.0f;
    return uint16_t(int(double(v) * 65535.0));
}

}  // namespace fsw::render
