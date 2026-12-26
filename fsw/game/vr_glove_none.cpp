#include "game/vr_glove.h"

namespace fsw::game::glove {
const bool available=false;
int prepare(scene::Scene&, const FingerRig&, int, bool) { return -1; }
void draw(render::DisplayList&, std::span<const scene::Mat4,40>, const scene::Scene&, int, const prop::Wearer*) {}
const scene::Vec3 (&pivots())[5][4] {
    static const scene::Vec3 none[5][4]{};
    return none;
}
scene::Vec3 size(const scene::Vec3 (&)[26], float) { return {1,1,1}; }
void fitDigits(scene::Vec3 (&)[26]) {}
}
