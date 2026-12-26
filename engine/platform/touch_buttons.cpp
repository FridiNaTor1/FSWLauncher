#include "platform/touch_buttons.h"

#include <algorithm>
#include <cmath>

namespace fsw::touch {

// (notes/TOUCH.md (c); the top row is below the compass band when the side strip is too narrow for it)
std::array<Place, kSlots> Places(int width, int height, float hudLeft, float hudRight, View view) {
    const float W = float(width), H = float(height), u = H / 100.0f;
    const float strip = std::min(hudLeft, W - hudRight);
    const bool wide = strip >= 30.0f * u;
    const float top = wide ? 9.0f * u : 22.0f * u;
    // the left column: above the D-pad in the side strip; on a narrow screen the ammo readout sits on top of the D-pad
    // (hud_dpad.cpp TouchPlacement), so the column sits between that and the lessons' pictures in the top-left corner; the
    // right corner under the compass belongs to the objective's text, so GPS and PAUSE stand between those pictures and
    // the distance box, and FACE below the text. The GPS itself fills the middle: there they go to the edge
    const float zoomY = wide ? H - 44 * u : 54.5f * u, soldierY = wide ? H - 59 * u : 43 * u, left = wide ? 6 * u : 5.4f * u;
    const bool map = view == View::Map, plain = view != View::Buttons;
    return {{
        {W - 15 * u, H - 17 * u, 10 * u},  // kBig
        {W - 36 * u, H - 10 * u, 7 * u},   // kAim
        {W - 31 * u, H - 51 * u, 6 * u},   // kSpecial
        {W - 11 * u, H - 40 * u, 7 * u},   // kStop
        {W - 31 * u, H - 31 * u, 7 * u},   // kTeam
        {W - 11 * u, wide ? H - 58 * u : H - 53.5f * u, wide ? 6 * u : 5.5f * u},  // kFace
        {9 * u, zoomY, left},              // kZoom
        {9 * u, soldierY, left},           // kSoldier
        {wide ? W - 22 * u : map ? W - 7 * u : strip + 49 * u, map && !wide ? 21 * u : top, 5.5f * u},  // kGps
        {9 * u, wide ? top : 31.5f * u, wide ? 5.5f * u : left},                        // kReport
        {wide ? W - 8 * u : plain ? W - 7 * u : strip + 36.5f * u, map && !wide ? 8 * u : top, 5.5f * u},   // kPause
    }};
}

StickValue Read(const Stick& s) {
    float dx = (s.x - s.x0) / s.r, dy = (s.y - s.y0) / s.r;
    const float len = std::hypot(dx, dy);
    if (len > 1) dx /= len, dy /= len;
    if (len < 0.08f) dx = dy = 0;  // a resting finger
    return {dx, dy};
}

uint8_t StickByte(float v) { return uint8_t(std::clamp(int(std::lround(128.0f + v * 127.0f)), 0, 255)); }

void MenuPointer::Clear() {
    m_queue.clear();
    m_now.down = false;
}

void MenuPointer::Reset() {
    m_queue.clear();
    m_now = {false, 0, 0};
}

void MenuPointer::Down(float x, float y) { m_queue.push_back({true, x, y}); }

void MenuPointer::Up(float x, float y) { m_queue.push_back({false, x, y}); }

void MenuPointer::Move(float x, float y) {
    if (m_queue.empty()) m_now.x = x, m_now.y = y;  // while the menus already see the finger down
    else if (m_queue.back().move) m_queue.back().x = x, m_queue.back().y = y;
    else m_queue.push_back({true, x, y, true});
}

MenuPointer::State MenuPointer::Step() {
    const bool stepped = !m_queue.empty();
    if (stepped) {
        m_now = m_queue.front();
        m_queue.pop_front();
    }
    return {m_now.down || stepped, m_now.down, m_now.x, m_now.y};
}

}  // namespace fsw::touch
