#pragma once
// Kenney Input Prompts 1.5A (CC0), embedded from launcher/assets/prompts; Vita: the port's own prompts_vita.png
// (tools/ui-art/ui_art.py: L, R, Select, Start and the four touch zones, 128-pixel cells) next to the PlayStation
// atlas for the face buttons, D-pad and sticks.
#include <cstdint>
#include <vector>

#include "platform/controller_family.h"

namespace fsw::prompts {
bool atlas(input::ControllerFamily family, std::vector<uint8_t>* rgba, int* width, int* height);
// Any other embedded PNG
bool decode(const unsigned char* png, int size, std::vector<uint8_t>* rgba, int* width, int* height);
}
