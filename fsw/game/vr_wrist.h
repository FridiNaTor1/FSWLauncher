#pragma once
#include "render/display_list.h"

namespace fsw::game::wrist {
// The display on the left sleeve of a headset's player: the HUD's own D-pad guide (CHUDDPad), and round it what a hand
// needs besides, in the HUD's frames, font and pictures. Its keys are xr::tiles (platform/xr_input.h).
void draw(render::DisplayList& list);
// The same at another place, for the one who shows which key it is: `key` is lit, and pressed so far (0..1)
void draw(render::DisplayList& list, const scene::Mat4& plane, int key, float pressed);
}
