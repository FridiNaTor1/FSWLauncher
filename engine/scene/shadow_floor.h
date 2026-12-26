#pragma once
// How far a stencil shadow volume has to reach. The original moves the lit side of what casts 50 units away from the
// light, whatever lies there. With a low sun most of that is under the ground, where the volume's faces only cancel each
// other out, and there they cover several times the picture. A grid over the ground with the lowest point of the meshes
// the shadows fall on says where the volume can end with the same shadow.
#include <vector>

#include "scene/scene_math.h"

namespace fsw::scene {
class ShadowFloor {
public:
    // Something the shadows fall on: nothing of it is lower than `lo` over the box's ground
    void add(const Vec3& lo, const Vec3& hi);
    void clear() { m_low.clear(); }
    // How many times `toLight` (at most `most`) the box has to move away from the light until it stays below everything
    // under the rest of its way
    float reach(const Vec3& lo, const Vec3& hi, const Vec3& toLight, float most) const;

private:
    static constexpr int kSide = 256;    // cells
    static constexpr float kCell = 4;    // metres; the levels lie around the origin
    static int cell(float x);            // -1: outside
    std::vector<float> m_low;            // per cell, huge: nothing there
};
}  // namespace fsw::scene
