#pragma once
// Both eyes in one pass (VK_KHR_multiview): from the left eye's picture to the right one's. Eyes that look the same way
// see a point at the same depth, so its place in the frame (x - 1728 w, y - 1824 w, w: display_list.h) only scales,
// leans with w and shifts. Everything else about the draw is worked out once, for the left eye.
#include <cmath>

namespace fsw::stereo {
// The angle (radians, a small one) between two turns, unit quaternions x y z w: twice the length of the vector part of the
// one's inverse times the other. (Their dot product is 1 less an eighth of the angle's square: no digit of a float is left
// for it, only what the runtime's own rounding did.)
template<class Q> double angleBetween(const Q& a, const Q& b) {
    const double x = double(a.w) * b.x - double(a.x) * b.w - double(a.y) * b.z + double(a.z) * b.y;
    const double y = double(a.w) * b.y + double(a.x) * b.z - double(a.y) * b.w - double(a.z) * b.x;
    const double z = double(a.w) * b.z - double(a.x) * b.y + double(a.y) * b.x - double(a.z) * b.w;
    return 2 * std::sqrt(x * x + y * y + z * z);
}
// Up to here the eyes look the same way: less than a tenth of a pixel in a headset. Each eye's turn is rounded by itself,
// which makes some 3e-7; displays that are set at an angle to each other are off by hundredths and more.
inline constexpr double kSameWay = 1e-4;

struct EyeStep {
    float scale[2] = {1, 1}, lean[2] = {}, shift[2] = {};
    float move[2] = {};   // the shift in view space (metres)
    bool stereo = false;  // false: the same picture for both eyes (2D, a menu's own scene)
};
// `left`, `right`: one camera's projections after stereo::project() for each eye; `x`, `y`: where the left eye's view
// space lies in the right one's; `frameX`, `frameY`: the frame's offset (1728, 1824)
inline EyeStep eyeStep(const double (&left)[4][4], const double (&right)[4][4], double x, double y, double frameX,
                       double frameY) {
    EyeStep s;
    const double offset[2] = {frameX, frameY}, at[2] = {x, y};
    for (int i = 0; i < 2; ++i) {
        const double scale = right[i][i] / left[i][i];
        s.scale[i] = float(scale);
        s.lean[i] = float(right[2][i] - offset[i] - scale * (left[2][i] - offset[i]));
        s.shift[i] = float(at[i] * right[i][i]);
        s.move[i] = float(at[i]);
    }
    s.stereo = true;
    return s;
}
}  // namespace fsw::stereo
