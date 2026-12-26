#pragma once
// What the tickers of both games share (fsw/ui/news_ticker.h, fswth/ui/menusystem/NewsTicker.h): the message as text of
// a font, and where it is.
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace fsw::ticker {
inline constexpr float kSpeed = 60.0f;  // units of the 640-wide menu per second
// The message as the font draws it: UTF-8 decoded, whitespace and control characters as spaces, a character the font
// cannot draw (`has` false; also beyond the BMP or malformed UTF-8) as '?'.
std::u16string Text(std::string_view utf8, const std::function<bool(char16_t)>& has);
// The text's left edge, relative to the band's left, `elapsedMs` after it entered at the right edge; it leaves at
// the left and enters again at the right.
float Position(uint32_t elapsedMs, float textWidth, float bandWidth);
}
