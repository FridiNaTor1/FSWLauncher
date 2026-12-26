#include "fswth/ui/video/film_plate.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

#include "fswth/hud/hud_misc/HUDSubtitle.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/runtime/as_original.h"
#include "fswth/runtime/prompts.h"
#include "fswth/ui/menusystem/PageDrawing.h"
#include "fswth/ui/video/Decoder.h"
#include "fswth/ui/video/film_prompts.h"

namespace fswth::film_plate {
namespace {
using namespace page_drawing;

// The strip below the white line of the films, which are 640 x 480. The PS2's have the same picture enlarged
constexpr float STRIP_TOP = 380.5f, STRIP_BOTTOM = 429.0f, PS2_SCALE = 1.1525f;
constexpr float ICON = 36.0f, STICK = 26.0f, SLOT = 58.0f;  // for a strip of 48.5
constexpr float SUBTITLES = 440.0f, LINES = 3.0f, LOWEST = 460.0f;

uint32_t White(float alpha) {
    return static_cast<uint32_t>(std::lround(alpha * 255.0f)) << 24 | 0xffffff;
}

prompts::Picture GetPicture(const film_prompts::Prompt &prompt, bool first) {
    if (!prompts::IsKeyboard())
        return prompts::GetPicture(prompt.button);
    static constexpr std::pair<char16_t, const char *> COMMANDS[] = {{u'A', "confirm"}, {u'B', "cover_menu"}, {u'X', "fire_menu"},
            {u'Y', "switch_teams"}, {u'R', "precision_aim"}, {u'0', "team1"}, {u'1', "team2"}, {u'8', "soldier_up"},
            {u'2', "soldier_down"}, {u'4', "soldier_left"}, {u'6', "soldier_right"}, {u'l', "order_type"}};
    const char *name = prompt.direction == '*' && first ? "move_cursor" : "mouse";
    for (const auto &command : COMMANDS)
        if (command.first == prompt.button)
            name = command.second;
    return prompts::GetPicture(prompts::GetCode(name));
}

void Icon(const prompts::Picture &picture, float x, float y, float size, float alpha) {
    if (picture.texture)
        Picture(picture.texture, x, y, size, size, White(alpha));
    else
        Text(picture.label, x, y, size * 1.5f, Side::CENTRE, White(alpha), size / ICON);
}

void Arrow(float x, float y, float away, char direction, float alpha) {
    const float dx = direction == 'l' ? -1.0f : direction == 'r' ? 1.0f : 0.0f, dy = direction == 'u' ? -1.0f : direction == 'd' ? 1.0f : 0.0f;
    const float size = away * 0.42f;
    x += dx * (away + size), y += dy * (away + size);
    for (const float side : {-1.0f, 1.0f})
        Line(x, y, x - dx * size + dy * size * side, y - dy * size + dx * size * side, size * 0.4f, White(alpha));
}

void Ring(float x, float y, float radius, float alpha) {
    constexpr int PARTS = 32;
    const auto at = [&](int i) { return static_cast<float>(i) * 2.0f * std::numbers::pi_v<float> / PARTS; };
    for (int i = 0; i < PARTS; i++)
        Line(x + std::cos(at(i)) * radius, y + std::sin(at(i)) * radius, x + std::cos(at(i + 1)) * radius, y + std::sin(at(i + 1)) * radius,
                radius * 0.09f, White(alpha));
}
}  // namespace

void Draw(CDecoder &film) {
    const int drill = film_prompts::FindDrill(static_cast<const char *>(film.GetFilename()));
    const ZeroSurface *const pScreen = ZeroVideo::GetVideo()->GetBackbuffer();
    if (!drill || AsOriginal() || !pScreen) {
        g_BottomMovieSubtitleManager.SetRectangle(50, 590, static_cast<int>(SUBTITLES), static_cast<int>(SUBTITLES), true);
        return;
    }
    // From the film's picture to the pages' 640 x 480
    const CRect &rect = film.GetRenderRect();
    const float across = 640.0f / static_cast<float>(pScreen->widthInPixels), down = 480.0f / static_cast<float>(pScreen->heightInPixels);
    const float wide = static_cast<XBVideo *>(ZeroVideo::GetVideo())->GetWide(), own = film._bPs2 ? PS2_SCALE : 1.0f;
    const auto getY = [&](float y) {
        return (static_cast<float>(rect.top) + (240.0f + (y - 240.0f) * own) / 480.0f * static_cast<float>(rect.bottom - rect.top)) * down;
    };
    // One that is as wide as the 4:3 in the middle covers all of a wider display, any other keeps its shape
    const auto getX = [&](int x) { return (static_cast<float>(x) * across - 320.0f) * (rect.left < 0 ? 1.0f : wide) + 320.0f; };
    const float top = getY(STRIP_TOP), bottom = getY(STRIP_BOTTOM), scale = (bottom - top) / (STRIP_BOTTOM - STRIP_TOP);

    // The subtitles go below the strip, or over it where there is no room
    const CUIFont *const pFont = CUIFont::GetFont(CRC("CONSOLE"));
    const float lines = LINES * static_cast<float>(pFont ? pFont->_header._nHeight : 16) * CUIFont::s_FontScale * down + 4.0f;
    const float below = std::max(bottom + lines, SUBTITLES), place = below <= LOWEST ? below : top - 8.0f;
    g_BottomMovieSubtitleManager.SetRectangle(50, 590, static_cast<int>(place), static_cast<int>(place), true);

    const float seconds = static_cast<float>(film.GetCurrTime()) * 0.001f, plate = film_prompts::GetAlpha(drill, seconds, film._bPs2);
    if (plate <= 0.0f)
        return;
    Fill(getX(rect.left), top, getX(rect.right) - getX(rect.left), bottom - top, static_cast<uint32_t>(std::lround(plate * 255.0f)) << 24 | 0x101010);
    const float y = (top + bottom) * 0.5f, slot = SLOT * scale;
    const auto prompts = film_prompts::Get(drill, seconds, film._bPs2);
    if (const char *const key = film_prompts::GetKey(drill, seconds, film._bPs2); key && prompts::IsKeyboard()) {
        if (!prompts.empty())
            Icon(prompts::GetPicture(prompts::GetCode(key)), 320.0f, y, ICON * scale, prompts.front().alpha);
        return;
    }
    for (const film_prompts::Prompt &prompt : prompts) {
        const float x = 320.0f + (static_cast<float>(prompt.place) - static_cast<float>(prompt.places - 1) * 0.5f) * slot;
        const bool moves = prompt.direction != 0;
        const float size = (moves ? STICK : prompt.held ? ICON * 0.86f : ICON) * scale;
        Icon(GetPicture(prompt, prompt.place == 0), x, y, size, prompt.alpha);
        for (const char direction : {'u', 'd', 'l', 'r'})
            if (moves && (prompt.direction == '*' || prompt.direction == direction))
                Arrow(x, y, size * 0.55f, direction, prompt.alpha);
        if (prompt.held)
            Ring(x, y, size * 0.62f, prompt.alpha);
    }
}

}  // namespace fswth::film_plate
