#include "network/ticker.h"

#include <cmath>

namespace fsw::ticker {
std::u16string Text(std::string_view s, const std::function<bool(char16_t)>& has) {
    std::u16string out;
    const char16_t unknown = has(u'?') ? u'?' : u' ';
    for (size_t i = 0; i < s.size();) {
        const auto c = uint8_t(s[i]);
        uint32_t cp = 0;
        size_t n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
        bool valid = n != 0 && i + n <= s.size();
        if (valid) {
            cp = n == 1 ? c : c & (0xff >> (n + 1));
            for (size_t k = 1; k < n; ++k) {
                const auto d = uint8_t(s[i + k]);
                if ((d & 0xc0) != 0x80) valid = false;
                cp = cp << 6 | (d & 0x3f);
            }
            static constexpr uint32_t least[] = {0, 0, 0x80, 0x800, 0x10000};
            if (cp < least[n] || (cp >= 0xd800 && cp <= 0xdfff)) valid = false;
        }
        i += valid ? n : 1;
        if (!valid || cp > 0xffff) out += unknown;
        else if (cp < 0x20 || cp == 0x7f || (cp >= 0x80 && cp < 0xa0) || cp == 0xa0) out += u' ';
        else out += has(char16_t(cp)) ? char16_t(cp) : unknown;
    }
    return out;
}

float Position(uint32_t elapsedMs, float textWidth, float bandWidth) {
    const float cycle = bandWidth + textWidth;
    if (cycle <= 0) return bandWidth;
    return bandWidth - std::fmod(float(elapsedMs) * kSpeed / 1000.0f, cycle);
}
}
