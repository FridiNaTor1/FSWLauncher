#pragma once
#include <span>
#include "game/finger_skin.h"
#include "game/vr_prop.h"
#include "render/display_list.h"

// The gloves and sleeves of a headset's player. Every package for a headset has them (FSW_VR_GLOVES in fsw/CMakeLists.txt), a phone's
// goes without (vr_glove_none.cpp).
namespace fsw::game::glove {
#ifndef __vita__
extern const bool available;
// The skin without what gloves and sleeves cover, and the sleeves. The mesh is shared by both eyes. Only the local observer asks for it, and the
// instructor of the lessons (`whole`), who is seen from outside.
int prepare(scene::Scene& scene, const FingerRig& rig, int node=-1, bool whole=false);
// `hands`: bind -> world, the palm's and the fifteen segments' of each hand, the ends of the two forearms, the sleeves'
void draw(render::DisplayList& list, std::span<const scene::Mat4,40> hands, const scene::Scene& scene, int node, const prop::Wearer* other=nullptr);
const scene::Vec3 (&pivots())[5][4];
// How wide, long and thick a palm is beside the glove's own; `holds`: 1 with something in it, which the glove is made to fit
scene::Vec3 size(const scene::Vec3 (&joints)[26], float holds);
// Fit the glove thickness without changing the raw tracking sample.
void fitDigits(scene::Vec3 (&targets)[26]);
#else
inline constexpr bool available=false;
#endif
}
