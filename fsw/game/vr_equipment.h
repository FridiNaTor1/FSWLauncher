#pragma once
#include <span>
#include <vector>
#include "game/vr_prop.h"
#include "platform/xr_equipment.h"
#include "render/display_list.h"

namespace fsw::game::equipment {
// With the rest of a mission: what the first look at them would have to wait for
void prepare();
void optics(render::DisplayList& list);
// Whose it is, if it isn't the player's
struct Owner { const scene::Scene& scene; int node; prop::Wearer wearer; };
void receiver(render::DisplayList& list,scene::Mat4 plane,const Owner* by=nullptr);
// The radio's handset: `plane` is the middle of its handle, y towards the ear's end, z towards the head. `cord`: where in the
// world its coiled cord goes from it, one straight piece to each place (none: no cord)
void handset(render::DisplayList& list,scene::Mat4 plane,std::span<const scene::Vec3> cord,const Owner* by=nullptr);
// The places of a cord that hangs from it over the shoulder to the radio on the back
std::vector<scene::Vec3> cord(const scene::Mat4& plane,scene::Vec3 shoulder,scene::Vec3 radio);
}
