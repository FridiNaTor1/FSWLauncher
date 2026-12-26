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
#include "main/menu_text.h"
#include "platform/label_routes.h"
#include "platform/pad_diagram.h"
#include "ui/our_art.h"
#include "ui/touch_ui.h"
#include "ui/ui_kbm.h"
#include "ui/ui_menu.h"

namespace ui {
namespace {
using P = fsw::input::PadPrompt;
using Family = kbm::Family;
namespace keys = fsw::game::kbm;

using fsw::prompts::PadPicture;

OurArt Art(PadPicture picture) {
    switch (picture) {
    case PadPicture::Xbox: return OurArt::PadXbox;
    case PadPicture::Nintendo: return OurArt::PadNintendo;
    case PadPicture::SteamDeck: return OurArt::PadSteamDeck;
    case PadPicture::SteamController: return OurArt::PadSteamController;
    case PadPicture::PS4: return OurArt::PadPS4;
    case PadPicture::PS5: return OurArt::PadPS5;
    case PadPicture::SteamController2026: return OurArt::PadSteamController2026;
    case PadPicture::Vita: return OurArt::ControllerVita;
    }
    return OurArt::Count;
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
    fsw::prompts::LabelRoutes routes;

    // Recompute only when the physical endpoints change. Units are the menu's 640 x 480 plane.
    void Route(const Points& anchor, const Points& next) {
        if (!routes.order.empty() && std::equal(target.begin(), target.end(), next.begin(),
                       [](Vec2 a, Vec2 b) { return a.x == b.x && a.y == b.y; })) return;
        target = next;
        std::vector<fsw::prompts::Point> from, to;
        for (Vec2 p : anchor) from.push_back({p.x, p.y});
        for (Vec2 p : target) to.push_back({p.x, p.y});
        routes = fsw::prompts::routeLabels(from, to, kScreenW);
        for (size_t i = 0; i < count; ++i) bend[i] = {routes.bend[i].x, routes.bend[i].y};
    }

    // The touch screen: its buttons as they are drawn in the missions, what each does beside it
    void RenderTouch(const FontRef& font) {
        using touch::Icon;
        static constexpr struct { Icon icon; const char* text; } rows[] = {
            {Icon::Finger, "touch.page.look"},       {Icon::Move, "touch.page.move"},   {Icon::GoBound, "touch.page.go"},
            {Icon::StopCover, "touch.page.stop"},    {Icon::Face, "touch.page.face"},   {Icon::Aim, "touch.page.aim"},
            {Icon::FireSuppress, "touch.page.fire"}, {Icon::Specials, "touch.page.specials"}, {Icon::Team, "touch.page.team"},
            {Icon::Soldier, "touch.page.soldier"},   {Icon::Zoom, "touch.page.zoom"},   {Icon::Gps, "touch.page.gps"},
            {Icon::Report, "touch.page.report"},
        };
        const uint32_t colour = 0xff000000u | (fsw::game::HUDConfig().designators.colour & 0xffffffu);
        for (size_t i = 0; i < std::size(rows); ++i) {
            const Vec2 p{i < 7 ? 66.f : 350.f, 114 + 34 * float(i % 7)};
            fsw::render::Material2D m;
            float uv[4];
            for (const auto& [icon, argb] : {std::pair{Icon::Disc, 0x78000000u}, {Icon::Rim, colour}, {rows[i].icon, colour}})
                if (touch::IconGlyph(icon, &m, uv)) {
                    // (the whole cell: a prompt's window cuts a ninth off each side)
                    const float du = (uv[2] - uv[0]) / 7, dv = (uv[3] - uv[1]) / 7;
                    uv[0] -= du, uv[1] -= dv, uv[2] += du, uv[3] += dv;
                    Rect(p, 34, 34, argb, &m, uv);
                }
            Caption(font, fsw::menutext::Find(CalcStrCRC(rows[i].text)), {p.x + 23, p.y}, 236, false);
        }
    }

    void Render() override {
        if (HiddenOrBlinkOff()) return;
        const FontRef f = FontSysGetFont(CalcStrCRC("OCRAEXT12"));
        if (!f.font) return;
        if (touch::Active()) return RenderTouch(f);
        constexpr Vec2 centre{320, 216};
        constexpr float pitch = 33;
        auto row = [&](size_t i) { return centre.y + (float(i % 6) - 2.5f) * pitch; };
        if (kbm::PromptFamily() == Family::Keyboard) {
            for (size_t i = 0; i < count; ++i)
                KeyboardRow(f, actions[i], ShellString(labels[i]), {i < 6 ? 178.f : 466.f, row(i)});
            return;
        }
        const auto& d = fsw::prompts::padDiagram(kbm::PromptFamily(), kbm::DualSensePicture());
        const float scale = std::min(236.f/d.w, 176.f/d.h);
        if (const auto* s = OurArtSurface(Art(d.picture)))
            Rect(centre, d.w * scale, d.h * scale, d.picture == PadPicture::Vita ? 0xffffffff : 0xffaba692,
                 &s->material);
        Points next, anchor;
        for (size_t i = 0; i < count; ++i) {
            const auto b = d.buttons[int(kbm::BoundPrompt(actions[i].button))];
            next[i] = {centre.x + (b.x-d.x-d.w/2)*scale, centre.y + (b.y-d.y-d.h/2)*scale};
            anchor[i] = {i < 6 ? 180.f : 460.f, row(i)};
        }
        Route(anchor, next);
        for (size_t i = 0; i < count; ++i) {
            const size_t action = routes.order[i];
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
                d.picture != PadPicture::Vita) continue;
            Rect(target[i], routes.side[i], routes.side[i], 0xffffffff, &m, uv);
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
