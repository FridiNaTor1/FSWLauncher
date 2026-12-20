#include "ui/vita_touch.h"

#include <algorithm>

#include "game/camera.h"
#include "game/hud_cmd.h"
#include "game/hud_config.h"
#include "main/level.h"
#include "platform/input_frame.h"
#include "render/display_list.h"
#include "render/draw2d.h"
#include "render/frame_layout.h"
#include "script/script.h"
#include "ui/our_art.h"
#include "ui/ui_menu.h"
#include "zero/input.h"

namespace ui::vitatouch {

std::array<Icon, kIcons> Controls::Layout(const Context& ctx, const fsw::vita::TouchOptions& options) {
    std::array<Icon, kIcons> icons{};
    const float c = kMargin + kRadius;
    icons[kGps] = {false, false, ctx.mode == Mode::Gps, fsw::input::kR2, c, c, kRadius};
    icons[kReport] = {false, false, false, fsw::input::kL2, kScreenW - c, c, kRadius};
    if (!options.icons || !ctx.drawn || ctx.zoomed) return icons;
    // the HUD takes R2 / L2 in every team and soldier state (CHUDCmdStateBase::BaseHandleButton 0x1f69d0); the owner
    // keeps the icons to team view, and GPS to close the GPS
    icons[kGps].shown = ctx.mode == Mode::Team || ctx.mode == Mode::Gps;
    icons[kReport].shown = ctx.mode == Mode::Team;
    return icons;
}

void Controls::Reset() {
    m_tap.reset();
    m_pulse = 0;
    m_finger = {-1, -1};
    m_flash = {};
    m_seenCount = 0;
    for (auto& icon : m_icons) icon.pressed = false;
}

uint16_t Controls::Update(const Context& ctx, const fsw::vita::Touches& touches, uint32_t nowMs,
                          const fsw::vita::TouchOptions& options) {
    uint16_t bits = 0;
    // Facing: a rear tap in move mode presses L3 for a press and a release (CHUDMoveCursorState::HandleButton 0x1f8b38
    // toggles it on the button's up event)
    const bool armed = options.rearFacing && ctx.mode == Mode::Move;
    if (m_tap.update(touches.rear, nowMs, armed)) m_pulse = kPulseFrames;
    if (!armed) m_pulse = 0;
    if (m_pulse > 0) {
        bits |= fsw::input::kL3;
        --m_pulse;
    }

    const auto placed = Layout(ctx, options);
    const fsw::vita::Panel& front = touches.front;
    for (int i = 0; i < kIcons; ++i) {
        Icon& icon = m_icons[size_t(i)];
        const bool was = m_finger[size_t(i)] >= 0;
        icon = placed[size_t(i)];
        int holder = -1;
        if (icon.shown) {
            for (unsigned c = 0; c < front.count; ++c) {
                const auto& t = front.contact[c];
                const bool fresh = std::find(m_seen.begin(), m_seen.begin() + m_seenCount, t.id) ==
                                   m_seen.begin() + m_seenCount;
                if (t.id != m_finger[size_t(i)] && !fresh) continue;  // only a finger that went down here
                const float dx = t.x * kScreenW - icon.x, dy = t.y * kScreenH - icon.y;
                // a held finger keeps the icon while it stays near (twice the radius); a new one must land on it
                const float reach = icon.r * (t.id == m_finger[size_t(i)] ? 2.0f : kHitScale);
                if (dx * dx + dy * dy <= reach * reach) {
                    holder = t.id;
                    break;
                }
            }
        }
        m_finger[size_t(i)] = holder;
        if (was && holder < 0) {
            m_releasedMs[size_t(i)] = nowMs;
            m_flash[size_t(i)] = true;
        }
        if (m_flash[size_t(i)] && nowMs - m_releasedMs[size_t(i)] > kFlashMs) m_flash[size_t(i)] = false;
        if (!icon.shown) m_flash[size_t(i)] = false;
        icon.pressed = holder >= 0 || m_flash[size_t(i)];
        if (holder >= 0) bits |= icon.bit;
    }
    m_seenCount = 0;
    for (unsigned c = 0; c < front.count && c < m_seen.size(); ++c) m_seen[m_seenCount++] = front.contact[c].id;
    return bits;
}

namespace {
Controls gControls;
int gDrawnTtl = 0;  // polls left in which the icons count as drawn (the runtime may skip drawing some ticks)
}  // namespace

Controls& Get() { return gControls; }

Context Gather() {
    using namespace fsw::game;
    Context c;
    c.drawn = gDrawnTtl > 0;
    if (g_IsInShell || MenuManager()->IsActive()) return c;
    const CHUDCmd* h = CHUDCmd::Get();
    // the HUD hidden: not set up yet, the cineractive mode (SubmitHUD's gate), the cinematic borders (DrawInterfaces)
    if (!h || !h->state || !(h->flags & 1) || (h->flags & 0x1000) || fsw::script::CScript::BordersVisible()) return c;
    const CHUDCmdStateBase* s = h->state;
    c.mode = s == &CHUDInactiveState::s_Instance     ? Mode::Team
             : s == &CHUDMoveCursorState::s_Instance ? Mode::Move
             : s == &CHUDGPSState::s_Instance        ? Mode::Gps
                                                     : Mode::Other;
    c.zoomed = (CCameraManager::Get()->Main()->flags >> 3) & 1;
    return c;
}

void Frame(fsw::input::InputFrame& in, const fsw::vita::Touches& touches, uint32_t nowMs) {
    const Context ctx = Gather();
    if (gDrawnTtl > 0) --gDrawnTtl;
    auto& pad = in.pad[0];
    const uint16_t bits = gControls.Update(ctx, touches, nowMs);
    if (!bits) return;
    pad.connected = true;
    pad.buttons |= bits;
    fsw::input::SetPressuresFromButtons(pad);
}

void Draw(fsw::render::DisplayList& list, const fsw::render::FrameLayout& l, bool hidden) {
    const Context ctx = Gather();
    if (hidden || ctx.mode == Mode::None) {
        gDrawnTtl = 0;
        return;
    }
    gDrawnTtl = 8;
    const XBSurfaceRef* atlas = OurArtSurface(OurArt::VitaTouchIcons);
    if (!atlas || atlas->width <= 0) return;
    // the HUD's D-pad colour (s_RINameColor), as the Android buttons (ui.ini [RoleIndicators] RINameColor)
    const uint32_t colour = fsw::game::HUDConfig().designators.colour & 0xffffffu;
    constexpr int kCell = 64;
    enum { kGpsCell, kReportCell, kRimCell, kDiscCell };
    // screen pixels (960 x 544) -> output pixels -> frame pixels
    const float sx = float(l.outW) / Controls::kScreenW, sy = float(l.outH) / Controls::kScreenH;
    const auto fx = [&](float x) { return (x * sx - l.centreX) / l.scaleX + fsw::render::kFrameWidth * 0.5f; };
    const auto fy = [&](float y) { return (y * sy - l.centreY) / l.scaleY + fsw::render::kFrameHeight * 0.5f; };
    fsw::render::Material2D m = atlas->material;
    m.space = fsw::render::Space2D::Frame;
    m.blend.enable = true;
    m.wide = true;
    m.anchor = fsw::render::Anchor::Centre;
    auto quad = [&](int cell, const Icon& icon, uint32_t argb) {
        const float u0 = float(cell * kCell) / float(atlas->width), u1 = float((cell + 1) * kCell) / float(atlas->width);
        fsw::render::DrawQuad2D(list, m, fx(icon.x - icon.r), fy(icon.y - icon.r), fx(icon.x + icon.r),
                                fy(icon.y + icon.r), u0, 0, u1, float(kCell) / float(atlas->height), argb);
    };
    // the Android buttons' look (touch_ui.cpp Draw): a dark disc (the colour while pressed, a little of it while its
    // state is on), the rim and the icon in the colour (white while pressed)
    const Context drawn = {ctx.mode, ctx.zoomed, true};
    const auto placed = Controls::Layout(drawn, fsw::vita::touchOptions);
    for (int i = 0; i < kIcons; ++i) {
        if (!placed[size_t(i)].shown) continue;
        Icon icon = placed[size_t(i)];
        icon.pressed = gControls.Icons()[size_t(i)].shown && gControls.Icons()[size_t(i)].pressed;
        quad(kDiscCell, icon, icon.pressed ? 0x90000000u | colour : icon.lit ? 0x58000000u | colour : 0x78000000u);
        quad(kRimCell, icon, 0xff000000u | colour);
        quad(i == kGps ? kGpsCell : kReportCell, icon, icon.pressed ? 0xffffffffu : 0xff000000u | colour);
    }
}

}  // namespace ui::vitatouch
