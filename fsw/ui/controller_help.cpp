// ControllerHelp: keep the installed page's strings. Recompute the diagram at draw time so switching devices,
// rebinding or a different split view needs no menu reload.
#include "ui/controller_help.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <vector>

#include "game/hud_widgets.h"
#include "game/kbm_bindings.h"
#include "interface/crc.h"
#include "interface/location_table.h"
#include "main/level.h"
#include "ui/our_art.h"
#include "ui/ui_kbm.h"
#include "ui/ui_menu.h"

namespace ui {
namespace {
using P = fsw::input::PadPrompt;
using Family = kbm::Family;
namespace keys = fsw::game::kbm;

// SafeHouse Sly2-Release/controlspage.cpp (MIT), prompts_devices.png (Kenney, CC0).
// The crop in SVG units, then button centres in PadPrompt order through the D-pad centre.
struct Diagram {
    OurArt art;
    float x, y, w, h;
    Vec2 buttons[15];
};
constexpr Diagram Xbox{OurArt::PadXbox, 6.875f, 14.000f, 50.25f, 35.125f, {
    {42.9f, 28.9f}, {46.9f, 24.9f}, {38.9f, 24.9f}, {42.9f, 20.9f},
    {17.0f, 16.4f}, {47.0f, 16.4f}, {17.0f, 12.0f}, {47.0f, 12.0f},
    {28.0f, 24.8f}, {35.6f, 24.8f}, {20.4f, 23.4f}, {35.9f, 31.9f},
    {20.4f, 23.4f}, {35.9f, 31.9f}, {25.5f, 32.4f},
}};
constexpr Diagram Nintendo{OurArt::PadNintendo, 7.000f, 13.875f, 50.0f, 35.125f, {
    {44.9f, 27.9f}, {48.9f, 24.9f}, {40.9f, 24.9f}, {44.9f, 21.9f},
    {17.5f, 16.1f}, {46.5f, 16.1f}, {17.5f, 11.7f}, {46.5f, 11.7f},
    {28.0f, 21.5f}, {36.0f, 21.5f}, {18.9f, 23.9f}, {37.9f, 31.9f},
    {18.9f, 23.9f}, {37.9f, 31.9f}, {24.9f, 31.9f},
}};
constexpr Diagram SteamDeck{OurArt::PadSteamDeck, 3.000f, 16.500f, 58.125f, 28.625f, {
    {55.2f, 28.3f}, {57.2f, 26.3f}, {53.2f, 26.3f}, {55.2f, 24.3f},
    {10.0f, 19.6f}, {54.0f, 19.6f}, {10.0f, 16.1f}, {54.0f, 16.1f},
    {16.1f, 22.3f}, {47.9f, 22.3f}, {15.2f, 27.6f}, {48.8f, 27.6f},
    {15.2f, 27.6f}, {48.8f, 27.6f}, {8.8f, 26.3f},
}};
constexpr Diagram SteamController{OurArt::PadSteamController, 7.000f, 15.000f, 50.125f, 35.125f, {
    {37.4f, 35.4f}, {40.4f, 32.5f}, {34.4f, 32.5f}, {37.4f, 29.4f},
    {17.5f, 16.4f}, {46.5f, 16.4f}, {17.5f, 12.4f}, {46.5f, 12.4f},
    {28.5f, 24.0f}, {35.5f, 24.0f}, {26.4f, 32.4f}, {44.9f, 24.9f},
    {26.4f, 32.4f}, {44.9f, 24.9f}, {18.9f, 24.9f},
}};
constexpr Diagram PS4{OurArt::PadPS4, 7.000f, 14.875f, 50.0f, 32.25f, {
    {46.4f, 29.4f}, {49.4f, 26.4f}, {43.4f, 26.4f}, {46.4f, 23.4f},
    {17.9f, 16.4f}, {46.1f, 16.4f}, {17.9f, 12.4f}, {46.1f, 12.4f},
    {23.4f, 19.5f}, {40.6f, 19.5f}, {24.0f, 31.9f}, {40.0f, 31.9f},
    {24.0f, 31.9f}, {40.0f, 31.9f}, {17.9f, 25.9f},
}};
constexpr Diagram PS5{OurArt::PadPS5, 6.875f, 15.000f, 50.25f, 34.125f, {
    {46.4f, 29.4f}, {49.4f, 26.4f}, {43.4f, 26.4f}, {46.4f, 23.4f},
    {17.9f, 16.5f}, {46.1f, 16.5f}, {17.9f, 12.5f}, {46.1f, 12.5f},
    {22.6f, 18.8f}, {41.4f, 18.8f}, {25.0f, 31.9f}, {39.0f, 31.9f},
    {25.0f, 31.9f}, {39.0f, 31.9f}, {17.9f, 25.9f},
}};
constexpr Diagram SteamController2026{OurArt::PadSteamController2026, 7.000f, 14.000f, 50.125f, 36.125f, {
    {47.2f, 28.0f}, {50.2f, 25.0f}, {44.2f, 25.0f}, {47.2f, 22.0f},
    {17.5f, 16.3f}, {46.5f, 16.3f}, {17.5f, 12.0f}, {46.5f, 12.0f},
    {28.6f, 19.8f}, {35.4f, 19.8f}, {25.2f, 26.0f}, {38.8f, 26.0f},
    {25.2f, 26.0f}, {38.8f, 26.0f}, {16.0f, 25.0f},
}};
// tools/ui-art/ui_art.py vita(). The touch stand-ins (ui/vita_touch.h): REPORT (L2) and GPS (R2) are the icons in
// the screen's top right and top left corners, the Facing tap (L3) the rear panel behind the screen's middle; the
// handheld has no R3 (its marker stays on the right stick).
constexpr Diagram Vita{OurArt::ControllerVita, 0, 0, 256, 160, {
    {222,82}, {234,70}, {210,70}, {222,58}, {48,34}, {208,34}, {175,57}, {81,57},
    {204,117}, {224,117}, {44,104}, {212,104}, {128,85}, {212,104}, {38,70},
}};

Diagram Device() {
    switch (kbm::PromptFamily()) {
    case Family::Xbox: return Xbox;
    case Family::Nintendo: return Nintendo;
    case Family::SteamDeck: return SteamDeck;
    case Family::SteamController: return SteamController;
    case Family::SteamController2026: return SteamController2026;
    case Family::Vita: return Vita;
    default: return kbm::DualSensePicture() ? PS5 : PS4;
    }
}

// ControllerHelp's twelve actions. On PC ACTION_BUTTON both opens the fire sector and confirms it.
struct Action {
    const char* control;
    P button;
    std::initializer_list<int> commands;
};
const Action actions[] = {
    {"LTriggerText", P::LB, {keys::kZoom, keys::kZoomIn, keys::kZoomOut}},
    {"WhiteText", P::LT, {keys::kReporting}},
    {"DText", P::DpadUp, {keys::kSelectTL, keys::kSelectAR, keys::kSelectG, keys::kSelectR}},
    {"LStickText", P::LS, {keys::kMovementCursor}},
    {"RStickText", P::RS, {keys::kMoveUp, keys::kMoveLeft, keys::kMoveDown, keys::kMoveRight}},
    {"StartText", P::Start, {}},
    {"RTriggerText", P::RB, {keys::kSoldierView}},
    {"BlackText", P::RT, {keys::kGps}},
    {"YText", P::North, {keys::kSwitchTeams}},
    {"XText", P::West, {keys::kActionButton}},
    {"BText", P::East, {keys::kCancel, keys::kTakeCover}},
    {"AText", P::South, {keys::kActionButton}},
};

void Rect(Vec2 p, float w, float h, uint32_t colour, const fsw::render::Material2D* m = nullptr,
          const float* uv = nullptr) {
    const float l = p.x-w/2, t = p.y-h/2, r = l+w, b = t+h;
    constexpr float full[] = {0,0,1,1};
    if (!uv) uv = full;
    const QuadCorner q[] = {{l,t,uv[0],uv[1]}, {l,b,uv[0],uv[3]}, {r,b,uv[2],uv[3]}, {r,t,uv[2],uv[1]}};
    DrawQuad(m, q, colour);
}

float Distance(Vec2 a, Vec2 b) { return std::hypot(a.x-b.x, a.y-b.y); }

void Leader(Vec2 a, Vec2 b) {
    const float len = Distance(a,b);
    if (len < 1) return;
    const float dx = (b.y-a.y)/len, dy = (a.x-b.x)/len;
    for (float half : {1.5f, .65f}) {
        const float x = half*dx, y = half*dy;
        const QuadCorner q[] = {{a.x+x,a.y+y,0,0}, {a.x-x,a.y-y,0,0}, {b.x-x,b.y-y,0,0}, {b.x+x,b.y+y,0,0}};
        DrawQuad(nullptr, q, half > 1 ? 0xff191812 : 0xffeedda0);
    }
}

void Caption(const FontRef& f, const char16_t* text, Vec2 p, float space, bool right) {
    if (!text || !*text) return;
    const float width = float(std::max(1, TextWidth(*f.font, text)));
    const float scale = std::min(1.f, space / width);
    DrawText(f, scale, 1, 1, right ? p.x - scale*width : p.x, p.y - 10, text,
             std::char_traits<char16_t>::length(text), 0xffffffff);
}

void KeyboardRow(const FontRef& font, const Action& action, const char16_t* text, Vec2 origin) {
    std::vector<int> bound;
    if (action.button == P::Start) bound.push_back(41); // Escape
    for (int command : action.commands)
        for (int key : keys::PlayerBindings().keys[command])
            if (key != keys::kNoKey) bound.push_back(key);
    Caption(font, text, origin, 132, true);
    const float cell = std::min(29.f, 120.f / float(std::max<size_t>(1, bound.size())));
    Vec2 p{origin.x + 6 + cell/2, origin.y};
    if (bound.empty()) Caption(font, u"-", p, cell, false);
    for (int key : bound) {
        fsw::render::Material2D m;
        float uv[4];
        const int index = fsw::game::KeyAtlasCell(key);
        // Distinguish left/right modifiers and the keypad from the number row on the help page.
        const bool named = (key >= 84 && key <= 99) || (key >= 224 && key <= 231);
        if (!named && index >= 0 && kbm::KeycapMaterial(index, &m, uv)) Rect(p, cell, cell, 0xffffffff, &m, uv);
        else {
            const auto name = LocationFromUtf8(keys::KeyName(key));
            Rect(p, cell-1, 21, 0xdf181815);
            Caption(font, name.c_str(), {p.x-cell/2+1,p.y}, cell-2, false);
        }
        p.x += cell;
    }
}

struct Help final : CUIControl {
    Help() : CUIControl(CalcStrCRC("CUIImageControl")) {}
    std::unique_ptr<CUIControl> Clone() const override { return std::make_unique<Help>(*this); }
    static constexpr size_t count = std::size(actions);
    uint32_t labels[count]{};
    using Points = std::array<Vec2, count>;
    Points target{}, bend{};
    std::array<size_t, count> order{};
    std::array<float, count> side{};

    // As in SafeHouse, prefer straight leaders, then a single bend to clear another button.
    // Recompute only when the physical endpoints change. Units are the menu's 640 x 480 plane.
    void Route(const Points& anchor, const Points& next) {
        if (std::equal(target.begin(), target.end(), next.begin(),
                       [](Vec2 a, Vec2 b) { return a.x == b.x && a.y == b.y; })) return;
        target = next;
        for (size_t i = 0; i < count; ++i) {
            order[i] = i;
            side[i] = 24;
            // A custom stick click shares the stick's centre with its axis. Both leaders reach that stick.
            for (Vec2 other : target)
                if (const float gap = Distance(target[i], other); gap > 0) side[i] = std::min(side[i], gap);
        }

        auto hits = [&](Vec2 a, Vec2 b, size_t self) {
            const float dx = b.x - a.x, dy = b.y - a.y;
            const float length2 = dx * dx + dy * dy;
            if (!length2) return false;
            for (size_t j = 0; j < count; ++j) {
                if (target[j].x == target[self].x && target[j].y == target[self].y) continue;
                const float x = target[j].x - a.x, y = target[j].y - a.y;
                const float t = std::clamp((dx * x + dy * y) / length2, 0.f, 1.f);
                const float u = x - t * dx, v = y - t * dy;
                const float radius = side[j] * .5f + 1;
                if (u * u + v * v < radius * radius) return true;
            }
            return false;
        };
        struct Path { float length; Vec2 elbow; };
        Path paths[count][count];
        for (size_t i = 0; i < count; ++i) {
            const Vec2 a = anchor[i];
            for (size_t j = 0; j < count; ++j) {
                const Vec2 b = target[j];
                Path& path = paths[i][j];
                path = {Distance(a, b), b};
                if (!hits(a, b, j)) continue;
                path.length += kScreenW; // worse than any clear path across the picture
                for (int x = -4; x <= 4; ++x)
                    for (int y = -4; y <= 4; ++y) {
                        const Vec2 m{b.x + 12 * x, b.y + 12 * y};
                        if (m.x <= anchor.front().x || m.x >= anchor.back().x ||
                            m.y < anchor.front().y || m.y > anchor.back().y) continue;
                        const float length = Distance(a, m) + Distance(m, b);
                        if (length < path.length && !hits(a, m, j) && !hits(m, b, j)) path = {length, m};
                    }
            }
        }
        // Exchanging the labels of crossing straight leaders shortens their total length.
        bool changed;
        do {
            changed = false;
            for (size_t i = 0; i < count; ++i)
                for (size_t j = i + 1; j < count; ++j) {
                    const size_t a = order[i], b = order[j];
                    if (paths[i][b].length + paths[j][a].length + .01f < paths[i][a].length + paths[j][b].length) {
                        std::swap(order[i], order[j]);
                        changed = true;
                    }
                }
        } while (changed);
        for (size_t i = 0; i < count; ++i) bend[i] = paths[i][order[i]].elbow;
    }

    void Render() override {
        if (HiddenOrBlinkOff()) return;
        const FontRef f = FontSysGetFont(CalcStrCRC("OCRAEXT12"));
        if (!f.font) return;
        constexpr Vec2 centre{320, 216};
        constexpr float pitch = 33;
        auto row = [&](size_t i) { return centre.y + (float(i % 6) - 2.5f) * pitch; };
        if (kbm::PromptFamily() == Family::Keyboard) {
            for (size_t i = 0; i < count; ++i)
                KeyboardRow(f, actions[i], ShellString(labels[i]), {i < 6 ? 178.f : 466.f, row(i)});
            return;
        }
        const auto d = Device();
        const bool touch = d.art == OurArt::Count;
        const float scale = std::min(236.f/d.w, 176.f/d.h);
        if (touch) Rect(centre, d.w * scale, d.h * scale, 0xc0141818);
        else if (const auto* s = OurArtSurface(d.art))
            Rect(centre, d.w * scale, d.h * scale, d.art == OurArt::ControllerVita ? 0xffffffff : 0xffaba692,
                 &s->material);
        Points next, anchor;
        for (size_t i = 0; i < count; ++i) {
            const Vec2 b = d.buttons[int(kbm::BoundPrompt(actions[i].button))];
            next[i] = {centre.x + (b.x-d.x-d.w/2)*scale, centre.y + (b.y-d.y-d.h/2)*scale};
            anchor[i] = {i < 6 ? 180.f : 460.f, row(i)};
        }
        Route(anchor, next);
        for (size_t i = 0; i < count; ++i) {
            const size_t action = order[i];
            Vec2 p = anchor[i];
            Leader(p, bend[i]);
            Leader(bend[i], target[action]);
            // On a stick click, name the press at the label and keep the stick icon on the diagram.
            const P physical = kbm::BoundPrompt(actions[action].button);
            const bool click = physical == P::LSPress || physical == P::RSPress;
            fsw::render::Material2D m;
            float uv[4];
            if (click && kbm::PadPromptMaterial(actions[action].button, &m, uv))
                Rect(p, 24, 24, 0xffffffff, &m, uv);
            else Rect(p, 4, 4, 0xffeedda0);
            const float gap = click ? 14.f : 5.f;
            p.x += i < 6 ? -gap : gap;
            Caption(f, ShellString(labels[action]), p, 139 - gap, i < 6);
        }
        for (size_t i = 0; i < count; ++i) {
            fsw::render::Material2D m;
            float uv[4];
            if (!kbm::PadPromptMaterial(actions[i].button, &m, uv)) continue;
            const P physical = kbm::BoundPrompt(actions[i].button);
            if ((physical == P::LSPress || physical == P::RSPress) &&
                d.art != OurArt::ControllerVita && !touch) continue;
            Rect(target[i], side[i], side[i], 0xffffffff, &m, uv);
        }
    }
};
} // namespace

void InstallControllerHelp(CUIMenu& page) {
    auto help = std::make_unique<Help>();
    help->crc = CalcStrCRC("ControllerImage");
    help->menu = &page;
    for (size_t i = 0; i < Help::count; ++i)
        if (auto* label = dynamic_cast<CUIStaticControl*>(page.FindControl(CalcStrCRC(actions[i].control))))
            help->labels[i] = label->textCRC;
    std::erase_if(page.controls, [](const auto& entry) {
        return entry.first != CalcStrCRC("Header") && entry.first != CalcStrCRC("OkayButton");
    });
    page.controls.emplace_back(help->crc, std::move(help));
}
} // namespace ui
