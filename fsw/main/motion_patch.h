#pragma once
#include "scene/anim.h"
#include <string_view>

namespace fsw {
std::string_view MotionPatch();
// Apply once after import, before resolving the soldier animation tables.
bool ApplyMotion(std::string_view bytes, scene::AnimationSet& set,
                 const std::vector<scene::Animation*>& cinema = {});
}
