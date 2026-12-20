#include "main/controller_reconnect.h"

#include <string>
#include <vector>

#include "game/players.h"
#include "interface/crc.h"
#include "main/level.h"
#include "main/location.h"
#include "main/settings.h"
#include "mmi/system.h"
#include "network/session.h"
#include "render/display_list.h"
#include "render/draw2d.h"
#include "render/frame_layout.h"
#include "script/script.h"
#include "ui/ui_menu.h"
#include "ui/shell.h"

namespace {
ControllerReconnectManager::LostQuery sLost = nullptr;

bool InMission() { return !CSettings::Get()->inShell; }  // CSettings +0x1019 clear
}  // namespace

ControllerReconnectManager* ControllerReconnectManager::Get() {
    static ControllerReconnectManager manager;
    return &manager;
}

void ControllerReconnectManager::SetLostQuery(LostQuery query) { sLost = query; }

void ControllerReconnectManager::Reset() { *this = ControllerReconnectManager{}; }

// 0x176ab8
bool ControllerReconnectManager::IsReallySupressed() const {
    if (InMission()) {
        if (fsw::script::CScript::IsMoviePlaying()) {
            // a movie behind another menu (the pause menu over it) does not suppress the message; the movie does
            if (MenuManager()->GetCurrentMenuCRC() != CalcStrCRC("OutroMovieMenu")) return false;
            return true;
        }
    } else {
        const auto bonus = CalcStrCRC("PlayBonusMenu");
        if (MenuManager()->IsMenuOnStack(bonus) && MenuManager()->GetCurrentMenuCRC() != bonus) return false;
    }
    return m_suppressed || (MenuManager()->GetCurrentMenuCRC() == CalcStrCRC("MessageBoxMenu") &&
                            UIMessageBoxIsSuppressing());
}

// 0x176ca0
void ControllerReconnectManager::Update(float dt) {
    if (IsReallySupressed()) return;
    m_timer += dt;
    if (m_timer < 0.2f) return;
    // the UI device's port (CUIInputManager +0x2c: 1..4, 5 = every pad -> none); split screen: player 2's too
    int lost = -1;
    if (sLost) {
        if (sLost(0)) lost = 0;
        else if (fsw::coop::Split() && sLost(1)) lost = 1;
    }
    if (lost < 0) {
        if (m_displaying) StopDisplayingMessage();
        m_timer = 0;
        m_port = -1;
        return;
    }
    if (!m_displaying) {
        StartDisplayingMessage();
        MMI::BootLog("ControllerReconnectManager: controller %d out", lost + 1);
    }
    m_port = lost;
}

// 0x177220
void ControllerReconnectManager::StartDisplayingMessage() {
    if (m_pause && InMission() && !fsw::coop::Active() && !MenuManager()->IsActive()) SetupPauseMenu(true);
    m_displaying = true;
}

// 0x176de0. The panel covers the whole output (the 4:3 frame's bands run across a wide one).
void ControllerReconnectManager::Render(fsw::render::DisplayList& list, const fsw::render::FrameLayout& layout) const {
    using namespace fsw::render;
    if (IsReallySupressed() || m_port < 0 || m_port > 3) return;
    constexpr float hw = kOrthoWidth * 0.5f, hh = kOrthoHeight * 0.5f;  // the 2D camera's +0x90 / +0x94
    const float left = kFrameWidth * 0.5f * (1.0f - layout.hExtend);
    const float right = kFrameWidth - left;
    DrawState state = Display::defaults();
    state.blend = Material2D{}.blend;
    state.wide = true;
    // ZeroVideo::EasyScreenPoly (x, y, w, h in 2D units), ZeroColor 0xAARRGGBB; the GS takes it halved
    auto poly = [&](float y, float h, uint32_t colour) {
        Vertex quad[2];
        quad[0].x = left;
        quad[0].y = OrthoToFrame(0.0f, y).y;
        quad[1].x = right;
        quad[1].y = OrthoToFrame(0.0f, y + h).y;
        for (auto& v : quad) {
            v.r = uint8_t(((colour >> 16) & 0xff) >> kZeroColourShift);
            v.g = uint8_t(((colour >> 8) & 0xff) >> kZeroColourShift);
            v.b = uint8_t((colour & 0xff) >> kZeroColourShift);
            v.a = uint8_t((colour >> 24) >> kZeroColourShift);
        }
        list.add(state, PrimType::Sprites, quad, 2);
    };
    const float band = hh * 0.37f, line = hh * 0.02f;
    poly(0.0f, 2 * hh, 0xe63c3005u);
    poly(band, 2 * hh - 2 * band, 0x28beaa64u);
    poly(band, line, 0x3cfae6beu);
    poly(2 * hh - band, line, 0x3c000000u);

    const FontRef ref = FontSysGetFont(CalcStrCRC("OCRAEXT12"));
    if (!ref.font || !ref.surface) return;
    uint32_t key;
    if (CurrentLanguage == 0) key = CalcStrCRC("menu.warnings.controller.EFIGSOutBoot");
    else {
        static const uint32_t out[4] = {CalcStrCRC("menu.warnings.Controller.out0"),
                                        CalcStrCRC("menu.warnings.Controller.out1"),
                                        CalcStrCRC("menu.warnings.Controller.out2"),
                                        CalcStrCRC("menu.warnings.Controller.out3")};
        key = out[m_port];  // (g_NoControllerBoot: menu.warnings.controller.OutBoot, never set after the boot)
    }
    const char16_t* text = LocationGetString(key);
    if (!text) return;
    // the lines (split at \n / \r), centred on the screen, each centred by the fixed advance of 'A'
    std::vector<std::string> lines(1);
    for (const char16_t* c = text; *c; ++c) {
        if (*c == u'\n' || *c == u'\r') lines.emplace_back();
        else lines.back().push_back(char(*c & 0xff));  // (Font indexes the low byte)
    }
    const Font& font = *ref.font;
    const int step = font.headerByte(5) >> 1;
    int y = int(hh);
    if (lines.size() != 1) y -= (step * int(lines.size())) / 2;
    const int advance = font.glyph('A').advance;
    std::vector<Font::Vertex> vertices;
    for (const auto& s : lines) {
        font.DrawOutline(vertices, int(hw) - (advance * int(s.size())) / 2, y, s.data(), unsigned(s.size()),
                         0xffffffffu, 0xc8000000u);
        y += step;
    }
    auto material = ref.surface->material;
    material.blend.enable = true;
    material.space = Space2D::Ortho;
    DrawTriangles2D(list, material, vertices.data(), vertices.size());
}
