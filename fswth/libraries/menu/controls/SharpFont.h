#pragma once
// QoL: sharp text ([display] sharp_fonts). The game's fonts are bitmaps for 640 x 480 with four steps of grey. Here a
// font's picture is made again for the display's pixels: every character keeps its cell, its width and its place, and is
// drawn from an outline font that looks like the original. A character the outline font doesn't have, or one that is not
// alike, is the bitmap's, scaled up.
#include <cstdint>
#include <optional>
#include <vector>

#include "fswth/import/uifont.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "interface/outline_font.h"

namespace fswth::sharp_font {

struct Picture {
    int width = 0, height = 0;
    std::vector<uint32_t> pixels;  // A8R8G8B8 as CUIFont's texture: the planes 0 to 3 in red, green, blue and alpha
    int outline = 0, bitmap = 0;   // so many characters from the outline font, from the original
    float likeness = 0.0f;         // of the letters, the median: 1 is the same
};
// `scale`: display pixels for one of the font's
Picture Draw(const import::UIFont &font, const fsw::outline::Face &face, float scale);
// The font again with the outline font's letters in the size it has in the other copies; nothing: it has that size
std::optional<import::UIFont> Remake(const import::UIFont &font, CRC name);
// The font of the port's own that stands for one of the game's; null: none
const fsw::outline::Face *FindFace(CRC font);

}  // namespace fswth::sharp_font
