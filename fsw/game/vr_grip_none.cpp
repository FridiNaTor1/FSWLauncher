#include "game/vr_grip.h"

// (vr_prop_none.cpp)
namespace fsw::game::grip {
const Hold& hold(Thing, int) { static const Hold none; return none; }
void begin() {}
bool learned(uint32_t) { return true; }  // (nothing to learn it for)
void learn(uint32_t,std::vector<Vec3>,float,std::vector<Vec3>) {}
const Rifle* rifle(uint32_t) { return nullptr; }
void update(const xr::Sample&) {}
}
