#pragma once
// Drawing for the port's own pages, in the menus' 640 x 480, which keep their shape in the middle of a wider display.
#include <string>

#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"

namespace fswth::page_drawing {

enum class Side { LEFT, CENTRE, RIGHT };

inline constexpr uint32_t WHITE = 0xffffffff, QUIET = 0x8cffffff, DIM = 0x50ffffff, HEADING = 0xffd8c890, WARNING = 0xffffa23c,
                          SHADE = 0x98000000, CELL = 0x60000000;

void Fill(float x, float y, float width, float height, uint32_t color);
void Frame(float x, float y, float width, float height, uint32_t color);
void Line(float x0, float y0, float x1, float y1, float thickness, uint32_t color);
// Around a middle
void Picture(ZeroTexGroup *pTexture, float x, float y, float width, float height, uint32_t color = WHITE);
// `y`: the middle of the line; wider than `room` it is drawn narrower
void Text(const std::u16string &text, float x, float y, float room, Side side, uint32_t color, float scale = 1.0f);
CUIFont *GetFont();
float GetWide();  // the display's width, in 640s
float GetTextWidth(const std::u16string &text, float scale = 1.0f);

// A text of the tables, "%1" and "%2" replaced
std::u16string Get(const char *key, const std::u16string &first = {}, const std::u16string &second = {});

}  // namespace fswth::page_drawing
