#include "game/vr_clicks.h"
#include "game/vr_prop.h"

// A phone has no headset's player (android/build.py turns FSW_VR_GLOVES off)
namespace fsw::game::prop {
void begin() {}
void prepare() {}
std::vector<scene::Vec3> corners(Kind, int) { return {}; }
std::span<const unsigned char> gloveSkin() { return {}; }
void draw(render::DisplayList&, std::span<const scene::Mat4,2*handBones>, std::span<const scene::Mat4,2*handBones>, const scene::Scene&, int, const Wearer&) {}
float brightness(const scene::Scene&, int) { return 1; }
void draw(render::DisplayList&, Kind, std::span<const scene::Mat4>, const scene::Scene&, int, const Wearer&) {}
}
namespace fsw::game::clicks { void play(Click) {} }
