// Tests for the front end's pure pieces: the UI camera (ProjectUi / UnprojectUi), CRC constants computed during static
// initialisation, and the keyboard / mouse QoL's helpers (ui_kbm.h: the window -> UI mapping, the last used device).
#include "ui/audio_menu.h"
#include "platform/settings_ini.h"
#include "ui/profile.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <string_view>
#include <utility>
#include <vector>

#include "interface/crc.h"
#include "utility/zero_file.h"
#include "game/hud_widgets.h"
#include "render/display_list.h"
#include "platform/input_frame.h"
#include "platform/xr_menu.h"
#include "render/stereo.h"
#include "ui/ui_core.h"
#include "ui/bind_menu.h"
#include "ui/display_menu.h"
#include "game/pc_options.h"
#include "game/kbm_bindings.h"
#include "game/players.h"
#include "ui/ui_kbm.h"
#include "ui/ui_menu.h"
#include "network/ticker.h"
#include "ui/news_ticker.h"
#include "ui/touch_hints.h"
#include "ui/touch_ui.h"
#include "ui/ui_video.h"
#include "ui/our_art.h"
#include "ui/discord_menu.h"
#include "main/menu_text.h"
#include "script/script_manager.h"
#include "main/level.h"
#include "main/location.h"
#include "platform/vita_controls.h"
#include "ui/vita_touch.h"
#include "ui/online_menu.h"
#include "main/settings.h"
#include "ui/shell.h"
#include "mmi/system.h"

#include <chrono>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>

static int u_failures = 0;
static int u_checks = 0;
#define UCHECK(cond)                                                                   \
    do {                                                                               \
        ++u_checks;                                                                    \
        if (!(cond)) {                                                                 \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
            ++u_failures;                                                              \
        }                                                                              \
    } while (0)

// computed during static initialisation, like the UI's property names (ui_controls.cpp kCenterVert): the CRC table must
// be constant-initialised for this to be right
static const uint32_t kStaticCenterVert = CalcStrCRC("CenterVert");

static bool near(float a, float b, float eps) { return std::fabs(a - b) <= eps; }

static void testControlProperties() {
    CUIImageControl control(0);
    for (int v : {1, 2, -1, 0}) {
        for (auto key : {"AActive", "XActive", "YActive", "LeftActive", "RightActive", "UpActive", "DownActive"})
            UCHECK(control.SetProperty(CalcStrCRC(key), v) == 0);
        for (auto* cb : {&control.cbA, &control.cbX, &control.cbY, &control.cbLeft, &control.cbRight,
                         &control.cbUp, &control.cbDown})
            UCHECK(cb->active == (v == 1));
        for (auto key : {"Enabled", "Hidden", "Font", "ActivatedFunction", "UpdateFunction"}) {
            const auto crc = CalcStrCRC(key);
            UCHECK(control.SetProperty(crc, v) == 0);
            uint32_t out = 0;
            UCHECK(control.GetPropertyInt(crc, &out));
            UCHECK(out == (crc == CalcStrCRC("Enabled") || crc == CalcStrCRC("Hidden") ? uint32_t(v != 0) : uint32_t(v)));
        }
    }
    uint32_t data = 0;
    UCHECK(control.SetProperty(0x35e3ca78u, 1234) == 0 && control.dataRef == 1234);
    UCHECK(control.GetPropertyInt(0x35e3ca78u, &data) && data == 1234);
}

static void testListProperties() {
    // CUIListBoxControl::SetProperty 0x1b59c8, five rows with row two selected.
    const auto select = CalcStrCRC("CurrentSelectedItem");
    CUIListBoxControl list(0);
    list.first = 1;
    for (int i = 0; i < 5; ++i) {
        list.SetProperty(CalcStrCRC("AppendItem"), "row");
        list.SetProperty(CalcStrCRC("SetIcon"), 10 + i);
    }
    for (auto [value, expected] : {std::pair{0, 0}, {3, 3}, {5, 2}, {6, 2}, {-1, -1}}) {
        list.selected = 2;
        list.SetProperty(select, value);
        uint32_t result = 0;
        UCHECK(list.GetPropertyInt(select, &result) && result == uint32_t(expected));
    }
    list.selected = 2;
    for (auto [value, expected] : {std::pair{0, 2}, {1, 1}, {2, 1}, {3, 2}, {6, 2}, {-1, 1}}) {
        auto copy = list;
        copy.SetProperty(CalcStrCRC("DeleteItem"), value);
        UCHECK(copy.selected == expected && copy.first == 1 && copy.count == (value == 6 ? 5 : 4));
        const int removed = value == -1 ? 2 : value;
        for (int i = 0; i < copy.count; ++i) UCHECK(copy.icons[size_t(i)][0] == 10 + i + (i >= removed));
    }
    list.SetProperty(CalcStrCRC("DeleteItems"), 1);
    UCHECK(!list.count && !list.selected && list.first == 1);
    list.SetProperty(CalcStrCRC("AppendItem"), "fresh");
    UCHECK(list.count == 1 && list.items.front() == "fresh" && list.first == 1);
}

static void testCamera() {
    // the screen centre is the frame centre; the scale is the 1.1 / 1.07 overscan of every 3D view (within the
    // projection's own constants: 1%)
    const ui::FramePoint c = ui::ProjectUi(320, 240);
    UCHECK(near(c.x, 320, 0.01f) && near(c.y, 224, 0.01f));
    const ui::FramePoint a = ui::ProjectUi(0, 0), b = ui::ProjectUi(640, 480);
    UCHECK(near((b.x - a.x) / 640.0f, 1.1f, 0.011f));
    UCHECK(near((b.y - a.y) / 448.0f, 1.07f, 0.011f));
    const ui::Vec2 back = ui::UnprojectUi(a.x, b.y);
    UCHECK(near(back.x, 0, 0.01f) && near(back.y, 480, 0.01f));
}

static void testStaticCrc() { UCHECK(kStaticCenterVert == 0xbab77116u); }

static void testWindowToUi() {
    using ui::kbm::WindowToUi;
    // the window's centre is the screen's at any aspect; a HiDPI window (drawable twice the window) maps the same
    static const int kSizes[3][2] = {{640, 480}, {1920, 1080}, {3840, 1080}};
    for (const auto& s : kSizes) {
        const ui::Vec2 p = WindowToUi(float(s[0]) / 2, float(s[1]) / 2, s[0], s[1], s[0], s[1]);
        UCHECK(near(p.x, 320, 0.01f) && near(p.y, 240, 0.01f));
        const ui::Vec2 q = WindowToUi(float(s[0]) / 2, float(s[1]) / 2, s[0], s[1], s[0] * 2, s[1] * 2);
        UCHECK(near(q.x, 320, 0.01f) && near(q.y, 240, 0.01f));
    }
    // 4:3: the frame's left edge (output x 0) is UI x = 320 - 320 / 1.1; 16:9 adds the pillar-box
    const ui::Vec2 l = WindowToUi(0, 0, 640, 480, 640, 480);
    const ui::FramePoint f = ui::ProjectUi(l.x, l.y);
    UCHECK(near(f.x, 0, 0.01f) && near(f.y, 0, 0.01f));
    const ui::Vec2 w = WindowToUi(240, 0, 1920, 1080, 1920, 1080);
    UCHECK(near(w.x, l.x, 0.05f));
}

static void testDevice() {
    using fsw::input::InputFrame;
    ui::kbm::DeviceTracker t;
    InputFrame f;
    UCHECK(t.Update(f) == ui::kbm::Device::Pad);  // default pad input
    f.kbm.mouseX = 10;
    UCHECK(t.Update(f) == ui::kbm::Device::Keyboard);
    UCHECK(t.Update(f) == ui::kbm::Device::Keyboard);  // nothing changed: stays
    f.pad[0].buttons = fsw::input::kCross;
    UCHECK(t.Update(f) == ui::kbm::Device::Pad);
    // a key that drives pad 0 (Space = Cross) is the keyboard, not the pad
    f.pad[0].buttons = 0;
    t.Update(f);
    f.kbm.setKey(44, true), f.pad[0].buttons = fsw::input::kCross;
    UCHECK(t.Update(f) == ui::kbm::Device::Keyboard);
    f.kbm.setKey(44, false), f.pad[0].buttons = 0;
    UCHECK(t.Update(f) == ui::kbm::Device::Keyboard);
    // a stick past half travel (pad 2) is the pad; a resting stick is not
    f.pad[1].lx = 0x90;
    UCHECK(t.Update(f) == ui::kbm::Device::Keyboard);
    f.pad[1].lx = 0xf0;
    UCHECK(t.Update(f) == ui::kbm::Device::Pad);
}

static void testPadPrompts() {
    using namespace ui::kbm;
    const std::vector<uint8_t> pixels(1024 * 512 * 4, 255);
    fsw::render::Material2D material;
    float uv[4];
    SetPromptAtlas(Family::PlayStation, pixels, 1024, 512);
    SetFrame({}, 640, 480, 640, 480, Family::PlayStation);
    UCHECK(PadPromptMaterial(PadPrompt::North, &material, uv));
    UCHECK(uv[0] == 448.f / 1024 && uv[1] == 16.f / 512);
    const auto pad = material.texture;
    fsw::game::CTrainingManager lesson;
    lesson.AddTrainingIcon("pBUTTON_SWITCHIcon.tga");
    fsw::render::DisplayList list;
    lesson.RenderTrainingIcons({&list});
    UCHECK(list.vertices().size() == 6);
    SetFrame({}, 640, 480, 640, 480, Family::Keyboard);
    UCHECK(PromptFamily() == Family::Keyboard);
    UCHECK(PadPromptMaterial(PadPrompt::RB, &material, uv) && material.texture == pad);
    // split screen: each view's prompts follow its own player's button map
    SetFrame({}, 640, 480, 640, 480, Family::PlayStation);
    float north[4], swapped[4];
    UCHECK(PadPromptMaterial(PadPrompt::North, &material, north));
    auto& two = fsw::game::kbm::PlayerButtonMap(1);
    two = {};
    std::swap(two.source[0], two.source[3]);  // player 2: Triangle's command on Cross
    UCHECK(PadPromptMaterial(PadPrompt::North, &material, uv) && uv[0] == north[0] && uv[1] == north[1]);
    fsw::coop::Configure(fsw::coop::Mode::Split);
    {
        fsw::coop::PlayerScope scope(fsw::coop::Player::Two);
        UCHECK(PadPromptMaterial(PadPrompt::North, &material, swapped));
    }
    fsw::coop::Configure(fsw::coop::Mode::Solo);
    UCHECK(swapped[0] != north[0] || swapped[1] != north[1]);
    two = {};
    SetFrame({}, 640, 480, 640, 480);
}

// The port's own art (ui/our_art.h): every picture decodes; the browser / voice / lock icons, the trade icon and the
// keyboard are always ours (owner 2026-12-15 for the headset / padlock).
static void testOurArt() {
    for (int i = 0; i < int(ui::OurArt::Count); ++i) {
        const XBSurfaceRef* s = ui::OurArtSurface(ui::OurArt(i));
        UCHECK(s && s->width > 0 && s->height > 0 && s->material.texture && s->name == ui::OurArtName(ui::OurArt(i)));
    }
    UCHECK(ui::OurArtSurface(ui::OurArt::PadXbox)->width == 402);
    UCHECK(ui::OurArtSurface(ui::OurArt::PadSteamDeck)->width == 465);
    UCHECK(ui::OurArtSurface(ui::OurArt::ControllerVita)->width == 256);
    const XBSurfaceRef* grid = ui::OurArtSurface(ui::OurArt::EditGrid);
    UCHECK(grid && grid->width == 256 && grid->height == 256);
    for (auto [name, art] : {std::pair{"VoiceOn_listbox", ui::OurArt::BrowserVoice},
                             std::pair{"VoiceOff_listbox", ui::OurArt::BrowserVoiceOff},
                             std::pair{"GameInviteSent", ui::OurArt::BrowserLock},
                             std::pair{"OnlineEditGrid", ui::OurArt::EditGrid},
                             std::pair{"voice.tga", ui::OurArt::BrowserVoice},
                             std::pair{"voiceon.tga", ui::OurArt::BrowserVoice},
                             std::pair{"voiceoff.tga", ui::OurArt::BrowserVoiceOff},
                             std::pair{"TradeAvailable.tga", ui::OurArt::TradeAvailable}}) {
        CUIIcon icon;
        UCHECK(icon.Load(name) && icon.Surface() == ui::OurArtSurface(art));
    }
    UCHECK(ui::OurArtReplacement(ui::OurArt::BrowserVoice) == nullptr);  // (no port/ui/browser-voice.png)
}

// The remade menu textures (ui/our_art.h RemadeArt): by surface name with or without the extension, any case; the
// original's logical size; mip levels; the option switches the picture a loaded icon draws.
static void testRemadeArt() {
    UCHECK(ui::RemadeArt("SHELL_LISTBOX_GLOW.tga") == ui::OurArt::ListWindowFocus);
    UCHECK(ui::RemadeArt("shell_listbox") == ui::OurArt::ListWindow);
    UCHECK(ui::RemadeArt("SHELL_LISTBOX_ITEM_SELECTED.tga") == ui::OurArt::ListRowFocus);
    UCHECK(ui::RemadeArt("SHELL_LISTBOX_GLOWX") == ui::OurArt::Count);
    UCHECK(ui::RemadeArt("_HUD_DPAD_ICON_TL_BACK.tga") == ui::OurArt::HudBackTL);  // the HUD guide panels
    UCHECK(ui::RemadeArt("_HUD_DPAD_ICON_R.tga") == ui::OurArt::HudFrameR);
    UCHECK(ui::RemadeArt("_HUD_DPAD_ICON_R_INJURE.tga") == ui::OurArt::Count);
    UCHECK(ui::RemadeArt("SHELL_BACKGROUND.tga") == ui::OurArt::Count);  // art stays the install's
    // the main menu's game logo (every install's SHELL_MM_Logo, 256 x 256): the launcher's logo, 1280 texels wide
    UCHECK(ui::RemadeArt("SHELL_MM_Logo.tga") == ui::OurArt::MainMenuLogo);
    const XBSurfaceRef* logo = ui::RemadeSurface(ui::OurArt::MainMenuLogo, nullptr);
    UCHECK(logo && logo->width == 256 && logo->height == 256 && logo->material.texWidth == 1280 &&
           logo->material.lod.mipmap);
    const XBSurfaceRef* window = ui::RemadeSurface(ui::OurArt::ListWindowFocus, nullptr);
    UCHECK(window && window->width == 256 && window->height == 128 && window->material.lod.mipmap &&
           window->material.lod.gradients && window->material.texWidth >= 1024);
    XBSurfaceRef pc;
    pc.width = 512, pc.height = 256;
    const XBSurfaceRef* sized = ui::RemadeSurface(ui::OurArt::ListWindowFocus, &pc);
    UCHECK(sized && sized->width == 512 && sized->height == 256 && sized->material.texture == window->material.texture);
    CUIIcon icon;
    UCHECK(icon.Load("SHELL_LISTBOX_GLOW.tga") && icon.Surface()->material.texture == window->material.texture);
    auto& options = fsw::game::Options();
    options.originalMenuArt = true;
    // (no install here: without the original the remade picture stays)
    UCHECK(icon.Surface() && icon.Surface()->material.texture == window->material.texture);
    options.originalMenuArt = false;
    UCHECK(icon.Surface()->material.texture == window->material.texture);
}

// The Vita prompts: L / R / Select / Start and the rear touchpad (L3) from the Vita atlas, GPS (R2) / REPORT (L2) the
// touch icons' coloured cells, the rest from the PlayStation one; R3 and switched-off stand-ins have none.
static void testVitaPrompts() {
    using namespace ui::kbm;
    using fsw::input::PadPrompt;
    const std::vector<uint8_t> ps(1024 * 512 * 4, 255), vita(512 * 256 * 4, 255);
    SetPromptAtlas(Family::PlayStation, ps, 1024, 512);
    SetPromptAtlas(Family::Vita, vita, 512, 256);
    SetFrame({}, 960, 544, 960, 544, Family::Vita);
    UCHECK(PromptFamily() == Family::Vita);
    fsw::render::Material2D m, face;
    float uv[4];
    UCHECK(PadPromptMaterial(PadPrompt::North, &face, uv) && uv[0] == 448.f / 1024);
    UCHECK(PadPromptMaterial(PadPrompt::LB, &m, uv) && m.texture != face.texture);
    UCHECK(uv[0] == 8.f / 512 && uv[1] == 8.f / 256);
    UCHECK(PadPromptMaterial(PadPrompt::Start, &m, uv) && uv[0] == 392.f / 512 && uv[1] == 8.f / 256);
    UCHECK(PadPromptMaterial(PadPrompt::LSPress, &m, uv) && uv[0] == 8.f / 512 && uv[1] == 136.f / 256);  // rear
    UCHECK(!PadPromptMaterial(PadPrompt::RSPress, &m, uv));
    const XBSurfaceRef* icons = ui::OurArtSurface(ui::OurArt::VitaTouchIcons);
    UCHECK(icons && icons->width == 384 && icons->height == 64);
    UCHECK(PadPromptMaterial(PadPrompt::RT, &m, uv) && uv[0] == 256.f / 384 && uv[2] == 320.f / 384);  // GPS
    UCHECK(m.texture == icons->material.texture);
    UCHECK(PadPromptMaterial(PadPrompt::LT, &m, uv) && uv[0] == 320.f / 384 && uv[3] == 1.f);  // REPORT
    UCHECK(std::string(fsw::vita::buttonName(fsw::input::kR2)) == "the GPS icon");
    UCHECK(std::string(fsw::vita::buttonName(fsw::input::kL2)) == "the Report icon");
    UCHECK(std::string(fsw::vita::buttonName(fsw::input::kL3)) == "the rear touchpad");
    UCHECK(std::string(fsw::vita::buttonName(fsw::input::kL1)) == "L");
    UCHECK(!fsw::vita::buttonName(fsw::input::kR3) && !fsw::vita::buttonName(fsw::input::kCross));
    const auto saved = fsw::vita::touchOptions;
    fsw::vita::touchOptions = {false, false};
    UCHECK(!PadPromptMaterial(PadPrompt::RT, &m, uv) && !PadPromptMaterial(PadPrompt::LSPress, &m, uv));
    UCHECK(!fsw::vita::buttonName(fsw::input::kR2) && !fsw::vita::buttonName(fsw::input::kL3));
    fsw::vita::touchOptions = saved;
    SetFrame({}, 640, 480, 640, 480);
}

// The text's button tokens (main/menu_text.h) name the device in use: each controller family's names, the Vita's
// touch zones, the keyboard's bound keys and mouse words, a rebound controller's button.
// The Vita's touch stand-ins (ui/vita_touch.h): the icons only in team view (GPS also in the GPS) and never hidden HUD
// or zoom; a finger must go down on an icon; the rear tap only in move mode.
static void testVitaTouch() {
    using namespace ui::vitatouch;
    using fsw::vita::Touches;
    const fsw::vita::TouchOptions on{};
    auto at = [](float x, float y, int id = 1) {
        Touches t;
        t.front.add(id, x / Controls::kScreenW, y / Controls::kScreenH);
        return t;
    };
    const Context team{Mode::Team, false, true}, gps{Mode::Gps, false, true}, move{Mode::Move, false, true};
    auto icons = Controls::Layout(team, on);
    UCHECK(icons[kGps].shown && icons[kReport].shown);
    UCHECK(icons[kGps].x == 32 && icons[kGps].y == 32 && icons[kReport].x == 928 && icons[kGps].r == 26);
    UCHECK(icons[kGps].x + icons[kGps].r <= 117 && icons[kReport].x - icons[kReport].r >= 960 - 117);  // outside 4:3
    icons = Controls::Layout(gps, on);
    UCHECK(icons[kGps].shown && icons[kGps].lit && !icons[kReport].shown);
    for (const Context& c : {Context{Mode::None, false, true}, Context{Mode::Move, false, true},
                             Context{Mode::Other, false, true}, Context{Mode::Team, true, true},
                             Context{Mode::Team, false, false}}) {
        icons = Controls::Layout(c, on);
        UCHECK(!icons[kGps].shown && !icons[kReport].shown);
    }
    UCHECK(!Controls::Layout(team, {false, true})[kGps].shown);

    Controls c;
    uint32_t ms = 0;
    auto step = [&](const Context& ctx, const Touches& t) { return c.Update(ctx, t, ms += 33, on); };
    UCHECK(step(team, at(32, 32)) == fsw::input::kR2);   // GPS held while the finger stays
    UCHECK(c.Icons()[kGps].pressed);
    UCHECK(step(gps, at(40, 40)) == fsw::input::kR2);    // (the GPS opened under it)
    UCHECK(step(gps, {}) == 0 && c.Icons()[kGps].pressed);  // the tap's highlight
    ms += Controls::kFlashMs;
    UCHECK(step(gps, {}) == 0 && !c.Icons()[kGps].pressed);
    UCHECK(step(team, at(928, 32, 2)) == fsw::input::kL2);  // REPORT
    UCHECK(step(team, {}) == 0);
    UCHECK(step(team, at(480, 272, 3)) == 0);           // free screen: nothing
    UCHECK(step(team, at(32, 32, 3)) == 0);             // a finger sliding onto an icon does not press it
    UCHECK(step(team, {}) == 0);
    UCHECK(step(Context{Mode::Team, true, true}, at(32, 32, 4)) == 0);  // zoomed: no icons
    UCHECK(step(team, {}) == 0);
    UCHECK(step(Context{Mode::None, false, true}, at(32, 32, 5)) == 0);  // cutscene / menu: no icons
    UCHECK(step(team, {}) == 0);
    UCHECK(step(move, at(32, 32, 6)) == 0);  // move mode: no icons

    // the rear tap: L3 for two polls after the finger lifts, only in move mode
    auto rear = [](float x, float y, int id = 10) {
        Touches t;
        t.rear.add(id, x, y);
        return t;
    };
    c.Reset();
    UCHECK(step(move, rear(.5f, .5f)) == 0);
    UCHECK(step(move, rear(.5f, .5f)) == 0);
    UCHECK(step(move, {}) == fsw::input::kL3);
    UCHECK(step(move, {}) == fsw::input::kL3);
    UCHECK(step(move, {}) == 0);
    UCHECK(step(team, rear(.2f, .8f, 11)) == 0);  // team view: the rear does nothing
    UCHECK(step(team, {}) == 0);
    UCHECK(step(Context{Mode::None, false, true}, rear(.2f, .8f, 12)) == 0);  // menus, cutscenes: nothing
    UCHECK(step(Context{Mode::None, false, true}, {}) == 0);
    UCHECK(step(move, rear(.9f, .1f, 13)) == 0);
    UCHECK(c.Update(move, {}, ms, {true, false}) == 0);  // switched off
}

static void testButtonTokens() {
    using namespace ui::kbm;
    namespace mt = fsw::menutext;
    auto expand = [](std::optional<Family> family, std::u16string_view text) {
        SetFrame({}, 640, 480, 640, 480, family);
        return mt::Expand(text);
    };
    const std::u16string_view text = u"{A} {X} {RT} {LB} {RSB} {START} {LS} {DPAD} {FACING}";
    UCHECK(expand(Family::PlayStation, text) ==
           u"Cross Square R2 L1 R3 Options the left stick the directional buttons R3");
    UCHECK(expand(Family::Xbox, text) == u"A X RT LB RS Menu the left stick the D-pad RS");
    UCHECK(expand(Family::Nintendo, text) == u"B Y ZR L Right stick button + the left stick the D-pad Right stick button");
    UCHECK(expand(Family::SteamDeck, text) == u"A X R2 L1 R3 Menu the left stick the D-pad R3");
    UCHECK(expand(Family::Vita, u"{RT} {LT} {LSB} {LB} {START}") ==
           u"the GPS icon the Report icon the rear touchpad L Start");
    UCHECK(expand(Family::Keyboard, u"{A} {RT} {LS} {DPAD} {INDIRECT_FIRE} {RB}") ==
           u"the left mouse button E the mouse W/A/S/D 4 C");
    UCHECK(expand(Family::PlayStation, u"{FACE}") == u"Cross" && expand(Family::Keyboard, u"{FACE}") == u"F");
    auto& bindings = fsw::game::kbm::PlayerBindings();
    const auto original = bindings;
    bindings.Bind(fsw::game::kbm::kSoldierView, 0, fsw::game::kbm::KeyFromName("G"));
    UCHECK(expand(Family::Keyboard, u"{RB} {SOLDIER_VIEW}") == u"G G");
    bindings = original;
    SetDualSense(true);
    UCHECK(DualSensePicture());
    SetPromptStyle("ps4");
    UCHECK(!DualSensePicture() && expand(Family::Xbox, u"{A}") == u"Cross");
    SetDualSense(false);
    SetPromptStyle("ps5");
    UCHECK(DualSensePicture() && expand(Family::Xbox, u"{A}") == u"Cross");
    SetPromptStyle("auto");
    UCHECK(!DualSensePicture());
    auto& map = fsw::game::kbm::PlayerButtonMap();
    const auto saved = map;
    std::swap(map.source[0], map.source[1]);  // Cross acts as Circle and back
    UCHECK(expand(Family::PlayStation, u"{A} {B}") == u"Circle Cross");
    for (auto mode : {fsw::coop::Mode::Online, fsw::coop::Mode::Continuation}) {
        fsw::coop::Configure(mode, fsw::coop::Player::Two);
        UCHECK(expand(Family::PlayStation, u"{A} {B}") == u"Circle Cross");
        UCHECK(BoundPrompt(fsw::input::PadPrompt::South) == fsw::input::PadPrompt::East);
    }
    fsw::coop::Configure(fsw::coop::Mode::Solo);
    map = saved;
    UCHECK(expand(Family::PlayStation, u"{NOPE}") == u"{NOPE}");
    SetFrame({}, 640, 480, 640, 480);
}

static void testControlClones() {
    CUITimedImageControl source(17);
    source.crc = 123;
    source.focused = source.cbA.active = source.posAnimation = source.overrideHDTV = true;
    source.cbA.fn = [] {};
    source.upControl = 199;
    source.xPos = .25f;
    source.yPos = .5f;
    source.font = 323;
    source.dataRef = 424;
    source.legendBits = 7;
    source.startX = .125f;
    source.animTime = 12;
    source.animLength = 5000;
    source.blinkTime = 2;
    source.blinkInterval = .5f;
    source.icon.colour = 0x22334455;
    auto image = source.Clone();
    auto* c = dynamic_cast<CUITimedImageControl*>(image.get());
    UCHECK(c && !c->focused && !c->cbA.active && !c->cbA.fn && !c->dataRef && !c->overrideHDTV);
    UCHECK(c && !c->animTime && !c->animLength && !c->posAnimation && !c->blinkTime && !c->blinkInterval);
    UCHECK(c && c->crc == 123 && c->classCRC == 17 && c->font == 323 && c->upControl == 199 && c->legendBits == 7);
    UCHECK(c && c->pos.x == ui::kScreenW * .25f && c->pos.y == ui::kScreenH * .5f && c->startX == .125f);
    UCHECK(c && c->icon.colour == 0xffffffffu && source.icon.colour == 0x22334455u);
    CUIListBoxControl list(0);
    list.SetProperty(CalcStrCRC("AppendItem"), "first");
    list.menuCRC = 321;
    list.cursor.name = "cursor";
    auto box = list.Clone();
    auto* l = dynamic_cast<CUIListBoxControl*>(box.get());
    UCHECK(l && l->menuCRC == 321 && !l->count && l->items.empty() && l->cursor.name.empty());
    CUISelectorControl selector(0);
    selector.pressed = selector.hasDefault = true;
    selector.SetProperty(CalcStrCRC("AddString"), 98);
    selector.SetProperty(CalcStrCRC("AppendItem"), 99);
    auto choice = selector.Clone();
    auto* s = dynamic_cast<CUISelectorControl*>(choice.get());
    UCHECK(s && !s->pressed && !s->hasDefault && !s->itemCount && s->stringCount == 1 && s->strings[0] == 98);
    CUITextEditControl edit(0);
    const int col = edit.col, row = edit.row;
    edit.col = edit.row = 0;
    auto field = edit.Clone();
    auto* e = dynamic_cast<CUITextEditControl*>(field.get());
    UCHECK(e && e->focused && e->col == col && e->row == row);
    // The room editors' capitals rule (online_menu.cpp AccountEdit): any lower case in the buffer is accepted in
    // capitals; other editors (accounts, profile names) keep what was typed.
    char buffer[17] = "pass1Word";
    std::string accepted;
    CUITextEditControl account(0);
    account.text = buffer;
    account.capacity = 17;
    account.capitals = true;
    account.cbA = {true, [&] { accepted = buffer; }};
    account.Accept();
    UCHECK(accepted == "PASS1WORD");
    char name[17] = "Rookie";
    CUITextEditControl profile(0);
    profile.text = name;
    profile.cbA = {true, [&] { accepted = name; }};
    profile.Accept();
    UCHECK(accepted == "Rookie");
}

static void testChangeMission() {
    auto menu = std::make_shared<CUIMenu>(CalcStrCRC("RedeployMenu"));
    auto add = [&](const char* name) {
        auto button = std::make_unique<CUIFunctionalButton>(0);
        button->crc = CalcStrCRC(name);
        auto* result = button.get();
        menu->controls.emplace_back(button->crc, std::move(button));
        return result;
    };
    auto* change = add("ChangeMissionButton");
    auto* chapter = add("ChapterButton");
    auto* icon = add("AButton");
    auto* accept = add("AcceptText");
    auto* glow = add("ChapSelectHightlightImage");
    change->function = CalcStrCRC("CHANGE_MISSION");
    auto* menus = MenuManager();
    menus->LaunchMenu(menu->Crc(), 0, 0, 1, menu);
    menu->SetFocusControl(change);
    UCHECK(menu->ProcessMessage({1, kMsgA}));
    UCHECK(menu->Focus() == chapter && icon->hidden && accept->hidden && !glow->hidden);
    UCHECK(menu->backFunction == 0xc10686bdu && menu->legendText[0] == 0xf7a661edu);
    UCHECK(menu->ProcessMessage({1, kMsgBack}));
    UCHECK(menu->Focus() == change && !icon->hidden && !accept->hidden && glow->hidden);
    UCHECK(menu->backFunction == 0x8a9921a9u && menu->legendText[0] == 0x7cb84e15u);
    CUISliderControl slider(0);
    UCHECK(slider.ProcessMessage({2, kMsgUnfocus}));
    slider.function = CalcStrCRC("GO_BACK");
    UCHECK(!slider.ProcessMessage({1, kMsgA}) && menus->GetCurrMenu() == menu.get());
    menus->ClearMenuStack();
    menus->CollectGarbage();
}

static void testTimedImage() {
    const auto id = CalcStrCRC("CUITimedImageControl");
    auto* prototype = ObtainPrototype(id);
    UCHECK(prototype);
    if (!prototype) return;
    auto image = prototype->Clone();
    auto* menus = MenuManager();
    auto target = std::make_shared<CUIMenu>(CalcStrCRC("ImageTarget"));
    auto source = std::make_shared<CUIMenu>(CalcStrCRC("ImageSource"));
    menus->LaunchMenu(target->Crc(), 0, 0, 1, target);
    auto show = [&] { menus->LaunchMenu(source->Crc(), 0, 0, 1, source); };
    show();
    image->SetProperty(CalcStrCRC("NextMenu"), int(target->Crc()));
    image->SetProperty(CalcStrCRC("Timer"), 40);
    image->Update(39);
    UCHECK(menus->GetCurrMenu() == source.get());
    image->Update(1);
    UCHECK(menus->GetCurrMenu() == target.get());
    show();
    for (int msg : {6, 27, 52}) UCHECK(!image->ProcessMessage({1, msg}));
    UCHECK(menus->GetCurrMenu() == source.get());
    for (int msg : {5, 7, 15, 1}) {
        UCHECK(image->ProcessMessage({1, msg}));
        UCHECK(menus->GetCurrMenu() == target.get());
        show();
    }
    image->SetProperty(CalcStrCRC("Interrupt"), 0);
    UCHECK(image->ProcessMessage({1, kMsgA}) && menus->GetCurrMenu() == source.get());
    auto copy = image->Clone();
    copy->Update(40);
    UCHECK(menus->GetCurrMenu() == source.get());
    copy->SetProperty(CalcStrCRC("NextMenu"), int(target->Crc()));
    UCHECK(copy->ProcessMessage({1, kMsgA}) && menus->GetCurrMenu() == target.get());
    menus->ClearMenuStack();
    menus->CollectGarbage();
}

static void testVideoRefresh() {
    CUITimedVideoControl timed(CalcStrCRC("CUITimedVideoControl"));
    timed.video = CalcStrCRC("FSW2.stream");
    timed.stopAtEnd = timed.ended = timed.interrupt = true;
    timed.elapsed = 33;
    timed.timer = 10000;
    timed.nextMenu = CalcStrCRC("Next");
    auto copy = timed.Clone();
    auto* fresh = dynamic_cast<CUITimedVideoControl*>(copy.get());
    UCHECK(fresh && !fresh->video && !fresh->player && !fresh->stopAtEnd && !fresh->ended &&
           !fresh->interrupt && !fresh->elapsed && !fresh->timer && !fresh->nextMenu);
    CUIVideoControl panel(0);
    panel.SetProperty(CalcStrCRC("Video"), int(CalcStrCRC("FSW2.stream")));
    UCHECK(panel.player && !panel.player->Done());
    panel.FreeControl();
    UCHECK(panel.ProcessMessage({8, kMsgRefresh, 0}));
    UCHECK(panel.player && !panel.player->Done());
}

static void testMultiplayer() {
    auto parent = std::make_shared<CUIMenu>(CalcStrCRC("TestParent"));
    MenuManager()->LaunchMenu(parent->Crc(), 0, 0, 1, parent);
    CUIFunctionalButton entry(0);
    entry.width = 240;
    entry.height = 36;
    entry.function = CalcStrCRC("LOAD_LIVEMENUS");
    UCHECK(entry.ProcessMessage({1, kMsgA}));
    auto* menu = MenuManager()->GetCurrMenu();
    UCHECK(menu && menu->Crc() == CalcStrCRC("MultiplayerMenu"));
    if (!menu) return;
    auto* split = dynamic_cast<CUIFunctionalButton*>(menu->FindControl(CalcStrCRC("Splitscreen")));
    UCHECK(split && !split->hidden && split->enabled && split->function);
    UCHECK(menu->Focus() == menu->FindControl(CalcStrCRC("Online")));
    menu->ProcessMessage({1, kMsgDown});
    UCHECK(menu->Focus() == split);
    menu->ProcessMessage({1, kMsgA});
    auto* setup = MenuManager()->GetCurrMenu();
    UCHECK(setup && setup->Crc() == CalcStrCRC("SplitMenu"));
    if (!setup) return;
    UCHECK(setup->FindControl(CalcStrCRC("SplitLayout")));
    UCHECK(setup->FindControl(CalcStrCRC("SplitPads")));
    setup->ProcessMessage({1, kMsgBack});
    UCHECK(MenuManager()->GetCurrMenu() == menu);
    menu->SetFocusControl(split);
    menu->ProcessMessage({1, kMsgDown});
    UCHECK(menu->Focus() == menu->FindControl(CalcStrCRC("Lan")));
    menu->ProcessMessage({1, kMsgDown});
    UCHECK(menu->Focus() == menu->FindControl(CalcStrCRC("Back")));
    menu->ProcessMessage({1, kMsgUp});
    menu->ProcessMessage({1, kMsgUp});
    menu->ProcessMessage({1, kMsgUp});
    UCHECK(menu->Focus() == menu->FindControl(CalcStrCRC("Online")));
    menu->ProcessMessage({1, kMsgUp});
    menu->ProcessMessage({1, kMsgA});
    UCHECK(MenuManager()->GetCurrMenu() == parent.get());
    entry.ProcessMessage({1, kMsgA});
    MenuManager()->GetCurrMenu()->ProcessMessage({1, kMsgBack});
    UCHECK(MenuManager()->GetCurrMenu() == parent.get());
    MenuManager()->ClearMenuStack();
}

// The Discord screen (ui/discord_menu.h): the card decodes at its size, Open Link only with a platform opener, the
// opener gets the link (on its worker thread) and a refusal is reported once; Back and the back button leave.
static void testDiscordScreen() {
    const XBSurfaceRef* card = ui::OurArtSurface(ui::OurArt::DiscordQr);
    UCHECK(card && card->width == 1144 && card->height == 1444);
    auto parent = std::make_shared<CUIMenu>(CalcStrCRC("TestOnline"));
    MenuManager()->LaunchMenu(parent->Crc(), 0, 0, 1, parent);
    CUIFunctionalButton style(0);
    style.width = 240;
    style.height = 36;
    namespace discord = ui::discord;
    discord::SetLinkOpener({}, false);
    discord::Open(style);
    auto* page = MenuManager()->GetCurrMenu();
    UCHECK(page && page->Crc() == CalcStrCRC("DiscordMenu"));
    if (!page) return;
    auto* open = page->FindControl(CalcStrCRC("DiscordOpenLink"));
    auto* back = page->FindControl(CalcStrCRC("DiscordBack"));
    UCHECK(open && open->hidden && back && !back->hidden && page->Focus() == back);
    page->ProcessMessage({1, kMsgBack});
    UCHECK(MenuManager()->GetCurrMenu() == parent.get());

    std::string asked;
    bool answer = false;
    discord::SetLinkOpener([&](const char* url) { asked = url; return answer; }, true);
    discord::Open(style);
    page = MenuManager()->GetCurrMenu();
    open = page->FindControl(CalcStrCRC("DiscordOpenLink"));
    back = page->FindControl(CalcStrCRC("DiscordBack"));
    UCHECK(open && !open->hidden && open->enabled && page->Focus() == open);
    page->ProcessMessage({1, kMsgRight});
    UCHECK(page->Focus() == back);
    page->ProcessMessage({1, kMsgLeft});
    UCHECK(page->Focus() == open);
    page->ProcessMessage({1, kMsgA});
    discord::Finish();
    UCHECK(asked == "https://discord.gg/yAqEFXQV2f");
    UCHECK(discord::TakeFailure() && !discord::TakeFailure());
    answer = true;
    asked.clear();
    page->ProcessMessage({1, kMsgA});
    discord::Finish();
    UCHECK(asked == discord::kUrl && !discord::TakeFailure());
    page->SetFocusControl(back);
    page->ProcessMessage({1, kMsgA});
    UCHECK(MenuManager()->GetCurrMenu() == parent.get());
    discord::SetLinkOpener({}, false);
    MenuManager()->ClearMenuStack();
    // the captions in every language (main/menu_text.h)
    for (int language : {kLanguageJapanese, kLanguageGerman, kLanguageFrench, kLanguageSpanish, kLanguageItalian,
                         kLanguageKorean, kLanguageRussian}) {
        fsw::menutext::Setup(language);
        for (const char16_t* caption : {u"Join our Discord!", u"Open Link"})
            UCHECK(fsw::menutext::Translate(std::u16string_view(caption)) != nullptr);
        UCHECK(fsw::menutext::Has(CalcStrCRC("port.discord.openFailed")));
    }
    fsw::menutext::Clear();
}

static void testMenuExtensions() {
    CUIMenu menu(CalcStrCRC("MainMenu"));
    auto row = [&](const char* name, float y) {
        auto b = std::make_unique<CUIFunctionalButton>(0);
        b->crc = CalcStrCRC(name);
        b->yPos = y;
        auto* ptr = b.get();
        menu.controls.emplace_back(b->crc, std::move(b));
        return ptr;
    };
    auto* first = row("PlayButton", 0.35f);
    auto* last = row("ExtraContentButton", 0.67f);
    last->upControl = row("ProfileButton", 0.59f)->crc;
    menu.AddQuitButton();
    menu.AddQuitButton();
    auto* quit = dynamic_cast<CUIFunctionalButton*>(menu.FindControl(CalcStrCRC("ExitButton")));
    UCHECK(quit && menu.controls.size() == 4);
    UCHECK(quit && quit->upControl == last->crc && quit->downControl == first->crc);
    UCHECK(quit && first->upControl == quit->crc && last->downControl == quit->crc);
    UCHECK(quit && near(quit->yPos, 0.75f, 0.001f) && quit->function == CalcStrCRC("EXIT_GAME"));
    // Reuse the five-row PC topology with its existing exit.
    auto launch = std::make_unique<CUILaunchMenuButton>(0);
    first->downControl = launch->crc = CalcStrCRC("OptionsButton");
    menu.controls.emplace_back(launch->crc, std::move(launch));
    menu.ApplyShellLayout();
    menu.AddQuitButton();
    auto* profile = dynamic_cast<CUIStaticControl*>(menu.FindControl(CalcStrCRC("ProfileText")));
    UCHECK(profile && near(profile->yPos, .83f, .001f));
    auto* profiles = dynamic_cast<CUIButton*>(menu.FindControl(CalcStrCRC("ProfileButton")));
    UCHECK(profiles && profiles->textCRC == CalcStrCRC("menu.Shell.Profile.LoadProfileMenu.Profiles"));
    auto* options = dynamic_cast<CUIFunctionalButton*>(menu.FindControl(CalcStrCRC("OptionsButton")));
    UCHECK(options && options->function == CalcStrCRC("LOAD_OPTIONSMENU") && near(options->yPos, .51f, .001f));
    auto* live = dynamic_cast<CUIFunctionalButton*>(menu.FindControl(CalcStrCRC("XBoxLiveButton")));
    UCHECK(live && live->function == CalcStrCRC("LOAD_LIVEMENUS"));
    UCHECK(live && options && first->downControl == live->crc && options->upControl == live->crc);
    // PAL ExtrasMenu before the port credits extension, including wraparound.
    CUIMenu extras(CalcStrCRC("ExtrasMenu"));
    for (auto name : {"ReplayButton", "DownloadedButton", "CheatCodeButton", "BonusButton", "CreditsButton"}) {
        auto button = std::make_unique<CUIFunctionalButton>(0);
        button->crc = CalcStrCRC(name);
        extras.controls.emplace_back(button->crc, std::move(button));
    }
    extras.ApplyShellLayout();
    UCHECK(!extras.FindControl(CalcStrCRC("DownloadedButton")));
    UCHECK(extras.defaultControl == CalcStrCRC("ReplayButton"));
    const char* rows[] = {"ReplayButton", "CheatCodeButton", "BonusButton", "CreditsButton"};
    for (int i = 0; i < 4; ++i) {
        const auto* button = extras.FindControl(CalcStrCRC(rows[i]));
        UCHECK(button && button->upControl == CalcStrCRC(rows[(i + 3) % 4]));
        UCHECK(button && button->downControl == CalcStrCRC(rows[(i + 1) % 4]));
        UCHECK(button && near(button->yPos, .35f + .08f * i, .001f));
    }
    CUIMenu panel(CalcStrCRC("AudioMenu"));
    panel.ApplyShellLayout();
    UCHECK(panel.defaultControl == CalcStrCRC("Disable sound"));
    auto* sound = panel.FindControl(CalcStrCRC("Sound type"));
    UCHECK(sound && sound->downControl == CalcStrCRC("Subtitles"));
    menu.controls.clear();
    auto* audio = row("AudioButton", 0.35f);
    row("ControlsButton", 0.43f);
    auto* replays = row("ReplaysButton", 0.51f);
    audio->upControl = replays->crc;
    ui::AddVideoEntry(menu);
    ui::AddVideoEntry(menu);
    auto* video = dynamic_cast<CUIFunctionalButton*>(menu.FindControl(CalcStrCRC("VideoButton")));
    UCHECK(video && video->function == CalcStrCRC("SETUP_VIDEO_MENU"));
    UCHECK(video && video->upControl == replays->crc && video->downControl == audio->crc);
    UCHECK(video && audio->upControl == video->crc && replays->downControl == video->crc);
    UCHECK(video && near(video->yPos, 0.59f, 0.001f) && menu.controls.size() == 4);
    CUIMenu page(CalcStrCRC("OptionsMenu"));
    UCHECK(!page.ShowsBack());
    page.backFunction = CalcStrCRC("SAVE_OPTIONS");
    UCHECK(page.ShowsBack());
    UCHECK(page.HitBack(ui::Convert(page.legend[1].x, page.legend[1].y)));
    UCHECK(!page.HitBack(ui::Convert(0, 0)));
}

static void testVideoOptions() {
    using namespace fsw::game;
    auto parent = std::make_shared<CUIMenu>(CalcStrCRC("OptionsMenu"));
    auto* mm = MenuManager();
    mm->LaunchMenu(parent->Crc(), 0, 0, 1, parent);
    int applied = 0;
    auto& settings = ui::DisplayOptions();
    settings.apply = [&] { ++applied; };
    settings.screen = {{3120, 1440}, {{800, 600}, {3440, 1440}}};
    const auto wide = settings.screen.choices(4, true);
    UCHECK(std::count(wide.begin(), wide.end(), fsw::display::Size{3440, 1440}) == 1);
    UCHECK(std::count(wide.begin(), wide.end(), fsw::display::Size{800, 600}) == 0);
    UCHECK(settings.screen.nearest(0, 718, false) == std::make_pair(1560, 720));
    UCHECK(settings.screen.nearest(5, 2160, false) == std::make_pair(7680, 2160));
    ui::OpenDisplayMenu();
    auto send = [&](const char* name, int message) {
        auto* c = mm->FindControl(CalcStrCRC(name));
        UCHECK(c && c->ProcessMessage({1, message, 0}));
    };
    send("Quality", kMsgLeft);
    UCHECK(Options().quality() == Quality::Medium && applied == 1);
    UCHECK(!mm->FindControl(CalcStrCRC("Resolution")));
    UCHECK(!mm->FindControl(CalcStrCRC("Anti-aliasing")));
    send("DisplayButton", kMsgA);
    send("Resolution", kMsgRight);
    UCHECK(settings.internalHeight == 480 && settings.width == 0);
    send("Aspect ratio", kMsgRight);
    auto* resolution = dynamic_cast<CUIMultipleFunctionalButton*>(mm->FindControl(CalcStrCRC("Resolution")));
    UCHECK(resolution && resolution->label == u"640 x 480");
    send("Frame cap", kMsgRight);
    send("Frame cap", kMsgRight);
    UCHECK(settings.fps == 50);
    send("Window size", kMsgRight);
    UCHECK(settings.width == 640 && settings.height == 480);
    send("Aspect ratio", kMsgRight);
    UCHECK(settings.width == 853 && resolution->label == u"853 x 480");
    settings.fsr = 1;
    send("Resolution", kMsgRight);
    UCHECK(settings.internalHeight == 480 && resolution->label == u"FSR 1");
    settings.fsr = 0;
    send("DefaultButton", kMsgA);
    UCHECK(!settings.width && !settings.height && settings.screen.modes.size() == 2);
    send("BackButton", kMsgA);
    send("AdvancedButton", kMsgA);
    send("Dynamic lights", kMsgA);
    UCHECK(Options().quality() == Quality::Custom);
    send("Level fog", kMsgA);
    send("Draw distance", kMsgRight);
    UCHECK(!Options().levelFog && Options().drawDistance == DrawDistance::Pc);
    send("DefaultButton", kMsgA);
    UCHECK(Options().levelFog && Options().drawDistance == DrawDistance::Ps2 && Options().dynamicLights);
    send("Dynamic lights", kMsgA);
    send("BackButton", kMsgA);
    auto* quality = dynamic_cast<CUIMultipleFunctionalButton*>(mm->FindControl(CalcStrCRC("Quality")));
    UCHECK(quality && quality->label == u"Custom");
    send("ScalingButton", kMsgA);
    send("Anti-aliasing", kMsgA);
    UCHECK(settings.aa == 2 && !settings.ps2Picture);
    send("PS2 picture (16-bit dither)", kMsgA);
    UCHECK(settings.ps2Picture && settings.tone == 2);  // PC colours by default
    send("BackButton", kMsgA);
    send("DisplayButton", kMsgA);
    send("Colours", kMsgRight);  // PC -> Port
    UCHECK(settings.tone == 0 && settings.ps2Picture);
    send("Colours", kMsgRight);  // -> PS2
    UCHECK(settings.tone == 1);
    auto* colours = dynamic_cast<CUIMultipleFunctionalButton*>(mm->FindControl(CalcStrCRC("Colours")));
    UCHECK(colours && colours->label == u"PS2");
    send("DefaultButton", kMsgA);
    UCHECK(settings.tone == 2 && settings.ps2Picture && settings.aa);
    send("Colours", kMsgLeft);  // PC -> PS2
    send("BackButton", kMsgA);
    send("ScalingButton", kMsgA);
    send("DefaultButton", kMsgA);
    UCHECK(!settings.aa && !settings.ps2Picture && settings.tone == 1);
    const auto* scale = dynamic_cast<CUIMultipleFunctionalButton*>(mm->FindControl(CalcStrCRC("Render scale")));
    send("Dynamic resolution", kMsgA);
    UCHECK(scale && scale->label == u"Dynamic");
    send("Render scale", kMsgLeft);
    send("Dynamic resolution", kMsgA);
    UCHECK(scale && scale->label == u"100%" && settings.renderScale == 100);
    send("FSR 1 upscaling", kMsgA);
    UCHECK(settings.fsr && scale && scale->label == u"FSR 1");
    send("Render scale", kMsgLeft);
    UCHECK(settings.renderScale == 100);
    send("ApplyButton", kMsgA);
    send("DefaultButton", kMsgA);
    UCHECK(settings.tone == 2 && !settings.ps2Picture && !settings.fsr && !settings.width);
    // fsw.ini: [display] colours wins; an older file's ps2_colours = 1 keeps PS2, = 0 gets the new PC default
    const std::string pc = "pc", ps2 = "ps2", port = "port", on = "1", off = "0";
    UCHECK(ui::ToneFromSettings(&port, &on) == 0 && ui::ToneFromSettings(&ps2, nullptr) == 1);
    UCHECK(ui::ToneFromSettings(&pc, &on) == 2 && ui::ToneFromSettings(nullptr, &on) == 1);
    UCHECK(ui::ToneFromSettings(nullptr, &off) == 2 && ui::ToneFromSettings(nullptr, nullptr) == 2);
    UCHECK(std::string(ui::ToneName(0)) == port && std::string(ui::ToneName(1)) == ps2 && std::string(ui::ToneName(2)) == pc);
    UCHECK(settings.screen.modes.size() == 2 && Options() == PcOptions{});
    send("ApplyButton", kMsgA);
    UCHECK(mm->GetCurrMenu() == parent.get() && applied == 29);
    for (bool guest : {false, true}) {
        fsw::coop::Configure(fsw::coop::Mode::Online);
        const auto defaults = Gameplay(PcOptions{});
        const auto other = *DecodeGameplay(EncodeGameplay(defaults) ^ 7);
        if (guest) TakeHostGameplay(other);
        const auto agreed = Gameplay(Options());
        ui::OpenDisplayMenu();
        send("ExtrasButton", kMsgA);
        for (auto row : {"Stressed voices", "Faster AI awareness", "Body limit"}) send(row, kMsgA);
        UCHECK(Gameplay(Options()) == agreed && Gameplay(SavedOptions()) == other);
        fsw::ini::Document doc;
        WriteOptions(SavedOptions(), doc);
        UCHECK(Gameplay(ReadOptions(fsw::ini::parse(fsw::ini::serialize(doc, {})))) == other);
        send("DefaultButton", kMsgA);
        UCHECK(Gameplay(Options()) == agreed && Gameplay(SavedOptions()) == defaults);
        send("Body limit", kMsgA);
        send("BackButton", kMsgA);
        send("DefaultButton", kMsgA);
        UCHECK(Gameplay(Options()) == agreed && Gameplay(SavedOptions()) == defaults);
        send("ExtrasButton", kMsgA);
        send("Faster AI awareness", kMsgA);
        send("ApplyButton", kMsgA);
        send("ApplyButton", kMsgA);
        UCHECK(Gameplay(Options()) == agreed);
        RestoreOwnGameplay();
        UCHECK(Options().fasterAiAwareness && !HostGameplayActive());
        Options() = {};
        fsw::coop::Configure(fsw::coop::Mode::Solo);
    }
    settings = {};
    mm->ClearMenuStack();
}

// Options > Controls > Controller: each split screen player's own button map
// Options > Controls' mapping tables (ui/bind_menu.h): the cells, the wait for a key, the other command's warning,
// the defaults question, the mouse and the finger.
static void testBindPages() {
    namespace kbm = fsw::game::kbm;
    using namespace fsw::input;
    using ui::kbm::Family;
    fsw::menutext::Setup(kLanguageEnglish);
    kbm::PlayerBindings().Reset();
    auto parent = std::make_shared<CUIMenu>(CalcStrCRC("ControlsMenu"));
    auto* mm = MenuManager();
    mm->LaunchMenu(parent->Crc(), 0, 0, 1, parent);
    int saved = 0;
    const auto apply = ui::DisplayOptions().apply;
    ui::DisplayOptions().apply = [&] { ++saved; };
    auto send = [&](int message, int times = 1) {
        while (times--) mm->ProcessMessage({1, message, 0});
    };
    static constexpr char box[] =
        "$Begin\nBEGIN_HEADER\nEND_HEADER\n"
        "BEGIN_CONTROL\n,TheHeader,NoData,\n,BEGIN_BUTTON,CUIStaticControl,\n,END_BUTTON,\nEND_CONTROL\n"
        "BEGIN_CONTROL\n,TheText,NoData,\n,BEGIN_BUTTON,CUIStaticControl,\n,END_BUTTON,\nEND_CONTROL\n"
        "BEGIN_CONTROL\n,TheButton1,NoData,\n,BEGIN_BUTTON,CUIFunctionalButton,\n,END_BUTTON,\nEND_CONTROL\n"
        "BEGIN_CONTROL\n,TheButton2,NoData,\n,BEGIN_BUTTON,CUIFunctionalButton,\n,END_BUTTON,\nEND_CONTROL\n$End\n";
    ZeroFile::AddMemFiles({{CalcLowerCRC("MessageBoxMenu.csv"), reinterpret_cast<const uint8_t*>(box), sizeof box}}, box);
    ui::BindView v;
    auto view = [&] {
        UCHECK(ui::BindPage(&v));
        return v;
    };
    InputFrame f;
    auto frame = [&](uint16_t pad = 0) { return ui::RebindFrame(f, pad, 640, 480, 640, 480); };
    auto press = [&](int key) {
        f.kbm.setKey(key, true);
        const bool owned = frame();
        f.kbm.setKey(key, false);
        frame();
        return owned;
    };
    auto keysOf = [](int command) { return kbm::PlayerBindings().keys[size_t(command)]; };
    const int f9 = kbm::KeyFromName("F9"), tab = kbm::KeyFromName("TAB"), space = kbm::KeyFromName("SPACE");
    UCHECK(!ui::BindPage(&v) && !frame());
    ui::OpenKeyboardMenu();
    ui::kbm::SetFrame({}, 640, 480, 640, 480, Family::Keyboard);
    frame();

    // the first row is a setting; headings are passed over, the ends wrap round
    UCHECK(view().row == 1 && v.command == -1 && v.label == u"Camera sensitivity" && v.first == 0 && v.visible == 12);
    send(kMsgLeft);
    send(kMsgDown);
    send(kMsgRight);
    send(kMsgDown);
    send(kMsgA);
    UCHECK(kbm::PlayerBindings().cameraSensitivity == 176 && kbm::PlayerBindings().cursorSensitivity == 208);
    UCHECK(kbm::PlayerBindings().mouseInvertY == 0 && view().row == 3);
    send(kMsgDown);
    UCHECK(view().row == 5 && v.command == kbm::kActionButton && v.label == u"Action" && v.column == 0);
    send(kMsgLeft);
    UCHECK(view().column == 2);
    send(kMsgRight, 2);
    UCHECK(view().column == 1);
    send(kMsgUp, 3);
    UCHECK(view().row == 1 && v.first == 0);
    send(kMsgUp);
    UCHECK(view().row == v.rows - 1 && v.command == kbm::kChat && v.first == v.rows - v.visible);
    send(kMsgDown);
    UCHECK(view().row == 1 && v.first == 0);
    // every command has one row
    std::vector<int> seen;
    for (int i = 0; i < v.rows; ++i, send(kMsgDown))
        if (view().command >= 0 && std::find(seen.begin(), seen.end(), v.command) == seen.end()) seen.push_back(v.command);
    UCHECK(int(seen.size()) == kbm::kCommandCount);
    while (view().command != kbm::kTakeCover) send(kMsgDown);
    // the groups by the shoulder buttons
    send(kMsgR1);
    UCHECK(view().command == kbm::kSwitchTeams);
    send(kMsgL1);
    UCHECK(view().command == kbm::kActionButton);
    send(kMsgDown, 3);
    UCHECK(view().command == kbm::kTakeCover);

    // a free key: no warning, saved at once; the menus get nothing meanwhile
    UCHECK(!ui::RebindWaiting());
    send(kMsgRight, 2);  // column 1 -> 0
    UCHECK(view().column == 0);
    send(kMsgA);
    UCHECK(ui::RebindWaiting() == 1 && view().status.starts_with(u"Take Cover: press a key or mouse button."));
    send(kMsgDown);
    UCHECK(view().command == kbm::kTakeCover);
    saved = 0;
    UCHECK(press(f9) && !ui::RebindWaiting() && saved == 1);
    UCHECK(keysOf(kbm::kTakeCover)[0] == f9 && !view().warning && v.status == u"Take Cover: F9");
    UCHECK(!press(space) && keysOf(kbm::kTakeCover)[0] == f9);  // nothing waits any more
    // another command's key: they change places, and the page names it
    send(kMsgA);
    press(tab);
    UCHECK(keysOf(kbm::kTakeCover)[0] == tab && keysOf(kbm::kSwitchTeams)[1] == f9);
    UCHECK(view().warning && v.status == u"Tab was bound to Switch Teams.\nSwitch Teams now has F9.");
    // a command that loses its only key
    send(kMsgRight, 2);
    send(kMsgA);
    press(kbm::KeyFromName("W"));
    UCHECK(keysOf(kbm::kSelectTL)[0] == kbm::kNoKey && view().warning && v.status == u"W was bound to Team Leader.\nTeam Leader has no key.");
    // cancel: Esc, a pad's Circle; clear: Delete, the menu's X
    for (int way = 0; way < 2; ++way) {
        send(kMsgA);
        if (way) frame(kCircle), frame();
        else press(41);
        UCHECK(!ui::RebindWaiting() && keysOf(kbm::kTakeCover)[2] == kbm::KeyFromName("W"));
    }
    send(kMsgA);
    press(76);
    UCHECK(keysOf(kbm::kTakeCover)[2] == kbm::kNoKey && keysOf(kbm::kTakeCover)[0] == tab);
    send(kMsgLeft, 2);
    send(kMsgX);
    UCHECK(keysOf(kbm::kTakeCover)[0] == kbm::kNoKey && view().status.starts_with(u"Take Cover: key cleared."));
    // mouse buttons and the wheel are keys
    send(kMsgA);
    f.kbm.mouseButtons = 1u << 5;
    f.kbm.mouseX = f.kbm.mouseY = 200;
    frame();
    f.kbm.mouseButtons = 0;
    frame();
    UCHECK(keysOf(kbm::kTakeCover)[0] == kbm::kMouseBase + 5);
    send(kMsgA);
    --f.kbm.wheel;
    frame();
    UCHECK(keysOf(kbm::kTakeCover)[0] == kbm::kWheelDown && keysOf(kbm::kZoomOut)[0] == kbm::kMouseBase + 5);
    // ten seconds without a key
    send(kMsgA);
    ui::AdvanceClock(9000);
    UCHECK(frame() && ui::RebindWaiting());
    ui::AdvanceClock(1100);
    UCHECK(frame() && !ui::RebindWaiting());
    // a key that two commands share (a hand-edited file)
    kbm::PlayerBindings().keys[kbm::kTakeCover][0] = kbm::KeyFromName("E");
    send(kMsgLeft);
    send(kMsgRight);
    UCHECK(view().warning && v.status == u"E is also bound to GPS.");
    // the defaults ask first
    send(kMsgY);
    UCHECK(mm->GetCurrentMenuCRC() == CalcStrCRC("MessageBoxMenu") && !(kbm::PlayerBindings() == kbm::Bindings::Defaults()));
    UIMB_Button2Pressed();
    UCHECK(!(kbm::PlayerBindings() == kbm::Bindings::Defaults()));
    send(kMsgY);
    UIMB_Button1Pressed();
    UCHECK(kbm::PlayerBindings() == kbm::Bindings::Defaults());

    // a page whose only button lies off it (the lost mission): a click or a tap anywhere presses it. With the button on the page it has to be hit.
    for (const bool finger : {false, true})
        for (const bool off : {false, true}) {
            static int chosen;
            chosen = 0;
            ui::kbm::SetTouchMenus(finger);
            const auto crc = mm->GetCurrentMenuCRC();
            UIMessageBox(0, CalcStrCRC("menu.warnings.WantSave"), 1, [] { ++chosen; });
            auto* button = mm->FindControl(CalcStrCRC("TheButton1"));
            dynamic_cast<CUIFunctionalButton*>(button)->function = CalcStrCRC("MSGBOX_BUTTON1");
            mm->GetCurrMenu()->SetFocusControl(button);  // (both are in the menu's own file)
            if (off) button->SetProperty(CalcStrCRC("YPos"), 2.0f);
            const auto at = ui::ProjectUi(100, 60);
            fsw::input::InputFrame touch{};
            touch.kbm.mouseX = int(at.x), touch.kbm.mouseY = int(at.y * 480 / 448);
            for (const int buttons : {0, 0, 2, 2, 0, 0}) {
                touch.kbm.mouseButtons = uint8_t(buttons);
                ui::kbm::SetFrame(touch, 640, 480, 640, 480, Family::Keyboard, false);
                ui::kbm::Update(mm->GetCurrMenu(), true);
            }
            UCHECK(chosen == (off ? 1 : 0));
            if (!chosen) UIMB_Button1Pressed();
            UCHECK(chosen == 1 && mm->GetCurrentMenuCRC() == crc);
        }
    ui::kbm::SetTouchMenus(false);

    // the mouse: hover, click a cell, the scroll bar, the wheel, a slider
    f = {};
    int wheel = 0;
    auto mouse = [&](float x, float y, bool down) {
        const auto at = ui::ProjectUi(x, y);
        f.kbm.mouseX = int(at.x), f.kbm.mouseY = int(at.y * 480 / 448);
        f.kbm.mouseButtons = down ? 2 : 0;
        f.kbm.wheel = wheel;
        const bool owned = ui::RebindFrame(f, 0, 640, 480, 640, 480);
        ui::kbm::SetFrame(f, 640, 480, 640, 480, Family::Keyboard, owned);
        ui::kbm::Update(mm->GetCurrMenu(), true);
    };
    send(kMsgDown);
    while (view().row != 1) send(kMsgDown);
    mouse(320, 460, false);
    mouse(420, 91 + 21 * 5 + 10, false);
    UCHECK(view().command == kbm::kActionButton && v.column == 1 && !ui::RebindWaiting());
    mouse(420, 91 + 21 * 5 + 10, true);
    UCHECK(ui::RebindWaiting() == 1);
    mouse(420, 91 + 21 * 5 + 10, false);
    UCHECK(ui::RebindWaiting() == 1);  // the click that started it is not the key
    mouse(420, 91 + 21 * 5 + 10, true);
    UCHECK(!ui::RebindWaiting() && keysOf(kbm::kActionButton)[1] == kbm::kMouseBase + 1);
    kbm::PlayerBindings().Reset();
    mouse(420, 91 + 21 * 5 + 10, false);
    wheel = -3;
    mouse(420, 91 + 21 * 5 + 10, false);
    UCHECK(view().first == 3);
    mouse(582, 340, false);
    mouse(582, 340, true);
    UCHECK(view().first == v.rows - v.visible);
    mouse(582, 95, true);
    UCHECK(view().first == 0);
    mouse(582, 95, false);
    mouse(300, 91 + 21 + 10, false);
    mouse(300, 91 + 21 + 10, true);
    const int low = kbm::PlayerBindings().cameraSensitivity;
    mouse(500, 91 + 21 + 10, true);
    UCHECK(low < 60 && kbm::PlayerBindings().cameraSensitivity == 254);
    mouse(500, 91 + 21 + 10, false);
    kbm::PlayerBindings().Reset();

    // a finger: taller rows, a tap chooses, a swipe scrolls, the Cancel button ends the wait
    ui::kbm::SetTouchMenus(true);
    UCHECK(view().visible == 7);
    mouse(320, 91 + 36 * 5 + 18, true);
    mouse(320, 91 + 36 * 5 + 18, false);
    UCHECK(view().command == kbm::kActionButton && ui::RebindWaiting() == 1);
    mouse(320, 200, true);
    mouse(320, 200, false);
    UCHECK(ui::RebindWaiting() == 1 && keysOf(kbm::kActionButton)[0] == kbm::kMouseBase + 1);
    float x, y, w, h;
    UCHECK(mm->GetCurrMenu()->LegendRect(1, &x, &y, &w, &h));
    mouse(x + w / 2, y + h / 2, true);
    mouse(x + w / 2, y + h / 2, false);
    UCHECK(!ui::RebindWaiting());
    mouse(320, 300, true);
    mouse(320, 300 - 40, true);
    mouse(320, 300 - 36 * 4, true);
    mouse(320, 300 - 36 * 4, false);
    UCHECK(view().first == 4 && !ui::RebindWaiting());
    ui::kbm::SetTouchMenus(false);
    send(kMsgBack);
    UCHECK(!ui::BindPage(&v) && kbm::PlayerBindings() == kbm::Bindings::Defaults());

    // the controllers: a column for each player
    mm->LaunchMenu(parent->Crc(), 0, 0, 1, parent);
    ui::OpenControllerMenu();
    ui::kbm::SetFrame({}, 640, 480, 640, 480, Family::PlayStation);
    f = {};
    frame();
    kbm::PlayerButtonMap(0) = {};
    kbm::PlayerButtonMap(1) = {};
    UCHECK(view().row == 1 && v.command == 0 && v.label == u"Action");
    send(kMsgA);
    UCHECK(ui::RebindWaiting() == 2);
    frame(kCircle);
    frame();
    UCHECK(!ui::RebindWaiting() && kbm::PlayerButtonMap(0).source[0] == kCircle && kbm::PlayerButtonMap(0).source[1] == kCross);
    UCHECK(kbm::PlayerButtonMap(1).identity() && view().warning && v.status == u"Circle was bound to Cancel.\nCancel now has Cross.");
    send(kMsgX);  // (a button cannot be cleared)
    UCHECK(kbm::PlayerButtonMap(0).source[0] == kCircle);
    send(kMsgRight);
    while (view().command != 4) send(kMsgDown);
    send(kMsgA);
    frame(kR1);
    frame();
    UCHECK(v.column == 1 && kbm::PlayerButtonMap(1).source[4] == kR1 && kbm::PlayerButtonMap(1).source[0] == kCross);
    send(kMsgA);
    press(41);
    UCHECK(!ui::RebindWaiting());
    using P = fsw::input::PadPrompt;
    UCHECK(ui::kbm::BoundPrompt(P::South) == P::East);
    UCHECK(ui::kbm::BoundPrompt(P::LB) == P::LB);
    fsw::coop::Configure(fsw::coop::Mode::Split);
    {
        fsw::coop::PlayerScope second(fsw::coop::Player::Two);
        UCHECK(ui::kbm::BoundPrompt(P::South) == P::South);
        UCHECK(ui::kbm::BoundPrompt(P::LB) == P::RB);
        UCHECK(ui::kbm::BoundPrompt(P::LS) == P::LS);
    }
    fsw::coop::Configure(fsw::coop::Mode::Solo);
    send(kMsgY);
    UCHECK(!kbm::PlayerButtonMap(1).identity());
    UIMB_Button1Pressed();  // player 2's defaults only
    UCHECK(kbm::PlayerButtonMap(1).identity() && !kbm::PlayerButtonMap(0).identity());
    kbm::PlayerButtonMap(0) = {};
    ui::DisplayOptions().apply = apply;
    mm->ClearMenuStack();
    ui::kbm::SetFrame({}, 640, 480, 640, 480);
    f = {};
    f.pad[0].buttons = kCross;  // back to the pad's prompts
    ui::kbm::SetFrame(f, 640, 480, 640, 480);
    ui::kbm::SetFrame({}, 640, 480, 640, 480);
    fsw::menutext::Clear();
}

static void testAudioOptions() {
    auto parent = std::make_shared<CUIMenu>(CalcStrCRC("OptionsMenu"));
    auto* mm = MenuManager();
    mm->LaunchMenu(parent->Crc(), 0, 0, 1, parent);
    auto audio = std::make_shared<CUIMenu>(CalcStrCRC("AudioMenu"));
    audio->ApplyShellLayout();
    mm->LaunchMenu(audio->Crc(), 0, 0, 1, audio);
    auto& a = ui::AudioOptions();
    auto send = [&](const char* name, int message) {
        auto* c = mm->FindControl(CalcStrCRC(name));
        UCHECK(c && c->ProcessMessage({1, message, 0}));
    };
    send("DefaultButton", kMsgA);
    send("Disable sound", kMsgA);
    send("Quality level", kMsgLeft);
    send("Music", kMsgLeft);
    send("Sound effects", kMsgLeft);
    send("Speech", kMsgLeft);
    send("Sound type", kMsgLeft);
    send("Subtitles", kMsgRight);
    UCHECK(a.mute && a.quality == 2 && a.soundType == 0 && a.output.load() == 14);
    UCHECK(a.music == 90 && a.speech == 90 && a.sound == 90 && a.subtitles == 1);
    SetGameOptions({});
    const auto saved = SettingsGameOptions();
    UCHECK(saved.sound == .9f && saved.subtitles && saved.soundType == 0);
    a.voice = 1;
    fsw::ini::Document doc;
    a.save(doc);
    ui::AudioSettings restart;
    restart.load(fsw::ini::parse(fsw::ini::serialize(doc, {})));
    UCHECK(restart.output.load() == 14 && restart.sound == 90 && restart.music == 90 && restart.speech == 90);
    UCHECK(restart.subtitles == 1 && restart.voice == 1 && restart.soundType == 0);
    restart.load(fsw::ini::parse("[audio]\nquality = invalid\n"));
    UCHECK(restart.sound == -1 && restart.subtitles == -1 && restart.output.load() == 3);
    send("DefaultButton", kMsgA);
    UCHECK(a.voice == 0);
    UCHECK(a.quality == 3 && !a.mute && a.soundType == 1 && a.output.load() == 3);
    UCHECK(a.music == 100 && a.speech == 100 && a.sound == 100 && a.subtitles == 0);
    // Mouse and touch on the Apply legend send X without a physical pad.
    UCHECK(audio->ProcessMessage({1, kMsgX}));
    UCHECK(mm->GetCurrMenu() == parent.get());
    auto controls = std::make_shared<CUIMenu>(CalcStrCRC("ControlsMenu"));
    controls->updateFunction = CalcStrCRC("UPDATE_OPTIONS_MENU");
    mm->LaunchMenu(controls->Crc(), 0, 0, 1, controls);
    UCHECK(controls->ProcessMessage({1, kMsgX}));
    UCHECK(mm->GetCurrMenu() == parent.get());
    a.music = a.speech = a.sound = a.subtitles = a.soundType = -1;
    mm->ClearMenuStack();
}

// The online menus' news ticker: the message as the font draws it, and its time-based scroll position.
static void testNewsTicker() {
    const auto latin1 = [](char16_t c) { return c < 0x100; };
    UCHECK(fsw::ticker::Text("Hello", latin1) == u"Hello");
    UCHECK(fsw::ticker::Text("T\xc3\xb3rshavn \xc3\x86", latin1) == u"T\u00f3rshavn \u00c6");  // accents
    UCHECK(fsw::ticker::Text("a\tb\nc\x7f", latin1) == u"a b c ");                            // controls -> spaces
    UCHECK(fsw::ticker::Text("\xe2\x82\xac" "1", latin1) == u"?1");                              // no glyph
    UCHECK(fsw::ticker::Text("\xf0\x9f\x98\x80!", [](char16_t) { return true; }) == u"?!");  // beyond the BMP
    UCHECK(fsw::ticker::Text("\xc3x\xe2\x82", latin1) == u"?x??");                            // malformed / cut off
    UCHECK(fsw::ticker::Text("\xc0\x80", latin1) == u"??");                                    // overlong
    UCHECK(fsw::ticker::Text("\xe2\x82\xac", [](char16_t c) { return c != u'?' && c < 0x100; }) == u" ");
    // 60 UI units per second whatever the frame rate: enters at the right edge, leaves at the left, wraps.
    UCHECK(near(fsw::ticker::Position(0, 100, 640), 640, 1e-4f));
    UCHECK(near(fsw::ticker::Position(1000, 100, 640), 580, 1e-4f));
    UCHECK(near(fsw::ticker::Position(16, 100, 640) - fsw::ticker::Position(17, 100, 640), .06f, 1e-3f));
    UCHECK(near(fsw::ticker::Position(12000, 100, 640), -80, 1e-3f));
    UCHECK(near(fsw::ticker::Position(12500, 100, 640), 630, 1e-3f));  // wrapped: in from the right again
    UCHECK(near(fsw::ticker::Position(5000, 0, 0), 0, 1e-4f));
    // The red restart line: minutes rounded up, "1 minute" in the last minute, "now" when due.
    const auto line = [](int s) { return std::string(ui::RestartText(s).key) + ":" + std::to_string(ui::RestartText(s).minutes); };
    UCHECK(line(900) == "menu.port.online.Restart:15");
    UCHECK(line(841) == "menu.port.online.Restart:15");
    UCHECK(line(840) == "menu.port.online.Restart:14");
    UCHECK(line(61) == "menu.port.online.Restart:2");
    UCHECK(line(60) == "menu.port.online.RestartOne:1");
    UCHECK(line(1) == "menu.port.online.RestartOne:1");
    UCHECK(line(0) == "menu.port.online.RestartNow:0");
}

// The lessons' hints on touch (touch_hints.h): the control that does what the step waits for, by the HUD's state
static void testTouchHints() {
    using namespace ui::touch;
    using namespace fsw::script;
    using G = Hint::Gesture;
    Situation now;
    std::vector<int> locks;
    now.locked = [&](int action) { return std::find(locks.begin(), locks.end(), action) != locks.end(); };
    const auto want = [&](PlayerGoal::Kind kind, int number = 0) {
        PlayerGoal goal;
        goal.kind = kind, goal.number = number;
        return Choose(goal, now);
    };
    const auto is = [](const Hint& h, G gesture, int slot, const char* text) {
        return h.gesture == gesture && h.slot == slot && h.text && std::string_view(h.text) == text;
    };
    // the team's own view
    UCHECK(is(want(PlayerGoal::Press, kActMoveCursor), G::Tap, kFace, "touch.hint.face"));
    UCHECK(is(want(PlayerGoal::Press, kActSwitchTeam), G::Tap, kTeam, "touch.hint.team"));
    UCHECK(is(want(PlayerGoal::Press, kActSwitchTeamRepeat), G::Hold, kTeam, "touch.hint.third"));
    UCHECK(is(want(PlayerGoal::Press, kActButton10Repeat), G::Hold, kStop, "touch.hint.cover"));
    UCHECK(is(want(PlayerGoal::Press, kActTargetPress), G::Tap, kAim, "touch.hint.aim"));
    UCHECK(is(want(PlayerGoal::Press, kActMoveCursorRepeat), G::Tap, kBig, "touch.hint.move"));
    UCHECK(want(PlayerGoal::Press, kActDPadLeft).arm == fsw::input::kLeft);
    UCHECK(is(want(PlayerGoal::Look), G::Swipe, -1, "touch.hint.look"));
    UCHECK(is(want(PlayerGoal::SoldierView), G::Tap, kSoldier, "touch.hint.soldier"));
    UCHECK(want(PlayerGoal::Wait).gesture == G::None && want(PlayerGoal::None).gesture == G::None);
    // an order: MOVE, the finger to the place, GO (held: BOUND)
    UCHECK(is(want(PlayerGoal::Stand), G::Tap, kBig, "touch.hint.move"));
    now.mode = Mode::Move;
    UCHECK(is(want(PlayerGoal::Stand), G::Place, -1, "touch.hint.place"));
    now.placed = true;
    UCHECK(is(want(PlayerGoal::Stand), G::Tap, kBig, "touch.hint.go"));
    UCHECK(is(want(PlayerGoal::Press, kActMoveCursorRepeat), G::Hold, kBig, "touch.hint.bound"));
    now.underway = true;
    UCHECK(want(PlayerGoal::Stand).gesture == G::None);
    now.underway = false;
    // a target: AIM, the sight onto it, fire
    now.mode = Mode::Aim, now.target = fsw::scene::Vec3{1, 2, 3};
    UCHECK(is(want(PlayerGoal::Press, kActTargetRepeat), G::Swipe, -1, "touch.hint.sight"));
    now.aimed = true;
    UCHECK(is(want(PlayerGoal::Press, kActTargetRepeat), G::Hold, kBig, "touch.hint.suppress"));
    UCHECK(is(want(PlayerGoal::Press, kActTargetPress), G::Tap, kBig, "touch.hint.fire"));
    // a special item: SPECIALS, its arm, the aim, the throw
    now.mode = Mode::Team, now.aimed = false;
    UCHECK(is(want(PlayerGoal::Press, kActGrenade2), G::Tap, kSpecial, "touch.hint.specials"));
    now.mode = Mode::Grenade, now.item = 1;
    UCHECK(want(PlayerGoal::Press, kActGrenade2).arm == fsw::input::kRight);
    now.item = 2;
    UCHECK(want(PlayerGoal::Press, kActGrenade2).gesture == G::Swipe);
    now.aimed = true;
    UCHECK(is(want(PlayerGoal::Press, kActGrenade2), G::Tap, kBig, "touch.hint.throw"));
    // the GPS goes away with BACK, where a lesson locks that with its own button
    now.mode = Mode::Gps;
    UCHECK(is(want(PlayerGoal::Press, kActR2), G::Tap, kStop, "touch.hint.gpsoff"));
    locks = {kActButton10};
    UCHECK(is(want(PlayerGoal::Press, kActR2), G::Tap, kGps, "touch.hint.gps"));
    locks.clear();
    // zoomed in, most buttons are gone: the zoom first
    now.mode = Mode::Team, now.item = 0, now.aimed = false, now.placed = false, now.target.reset();
    now.zoomed = true;
    UCHECK(is(want(PlayerGoal::Press, kActSwitchTeam), G::Tap, kZoom, "touch.hint.zoomoff"));
    UCHECK(is(want(PlayerGoal::Press, kActButton11), G::Tap, kAim, "touch.hint.aim"));

    // what a lesson has locked looks locked: by the action the control has in the HUD's state
    auto* sm = CScriptManager::Get();
    std::array<Button, kSlots> buttons{};
    for (Button& b : buttons) b.shown = true;
    buttons[kReport].shown = false;
    Context ctx;
    ctx.screen = Screen::Hud, ctx.mode = Mode::Team;
    sm->Reset();
    UCHECK(LockedControls(ctx, buttons).slots == 0);  // no lesson: no locks
    sm->LockAll(true);
    sm->locksOn = true;
    sm->LockInput(kActMoveCursor, false), sm->LockInput(kActDPadLeft, false);
    Locks l = LockedControls(ctx, buttons);
    UCHECK(!(l.slots >> kFace & 1) && (l.slots >> kTeam & 1) && (l.slots >> kZoom & 1) && !(l.slots >> kReport & 1));
    UCHECK(l.arms == (fsw::input::kUp | fsw::input::kDown | fsw::input::kRight));
    // one free action of two keeps the button: STOP is also the held take cover, but only where the team can take it
    sm->LockInput(kActButton10Repeat, false);
    UCHECK(!(LockedControls(ctx, buttons).slots >> kStop & 1));
    ctx.mode = Mode::Gps;
    UCHECK(LockedControls(ctx, buttons).slots >> kStop & 1);
    UCHECK(!(LockedControls(ctx, buttons).slots >> kBig & 1));
    ctx.screen = Screen::None;
    UCHECK(LockedControls(ctx, buttons).slots == 0);
    sm->Reset();

    // every line has its text in every language, short enough to read at a glance
    std::map<std::string, int> found;
    fsw::menutext::ForEachTable([&](std::string_view name, std::string_view data) {
        if (!name.starts_with("port-")) return;
        fsw::menutext::ParseTable(data, [&](std::string_view key, std::u16string text) {
            if (!key.starts_with("touch.")) return;
            ++found[std::string(key)];
            UCHECK(!text.empty() && text.size() < 100);
        });
    });
    for (const char* key : {"move", "place", "edge", "drag", "go", "bound", "aim", "sight", "fire", "suppress", "face", "facingoff", "look", "zoom",
                            "zoomoff", "soldier", "soldieroff", "gps", "gpsoff", "page", "report", "team", "third", "stop", "cover",
                            "specials", "man", "frag", "smoke", "launcher", "support", "aimitem", "throw", "launch", "call", "back"})
        UCHECK(found[std::string("touch.hint.") + key] == 8);

    // the text's box: off the taken places, on the screen; or not at all
    const Area screen{0, 0, 1560, 720};
    Area box{};
    const std::vector<Area> taken = {{1100, 300, 1560, 720}, {400, 0, 1160, 180}};
    UCHECK(PlaceText(1450, 640, 60, 300, 80, screen, taken, &box));
    UCHECK(box.x0 >= 0 && box.y0 >= 0 && box.x1 <= 1560 && box.y1 <= 720);
    for (const Area& t : taken) UCHECK(!(box.x0 < t.x1 && box.x1 > t.x0 && box.y0 < t.y1 && box.y1 > t.y0));
    UCHECK(!PlaceText(780, 360, 60, 300, 80, screen, {screen}, &box));
}

// The Android touch controls (touch_ui.h): fingers -> the pad bits, sticks, the MOVE command and the menus' mouse
static void testTouchControls() {
    using namespace ui::touch;
    namespace in = fsw::input;
    using fsw::touch::Phase;
    Context hud;
    hud.screen = Screen::Hud;
    hud.outW = 1560, hud.outH = 720, hud.hudLeft = 300, hud.hudRight = 1260;
    hud.dpad = true, hud.dpadX = 134, hud.dpadY = 597, hud.dpadR = 110;
    Controls c;
    const float dt = 1.0f / 60;
    using Events = std::vector<fsw::touch::Event>;
    auto at = [&](int slot) { return std::pair{c.Buttons()[size_t(slot)].x, c.Buttons()[size_t(slot)].y}; };
    auto tap = [&](const Context& ctx, int slot, int64_t id) {
        const auto [x, y] = at(slot);
        return c.Update(ctx, Events{{Phase::Down, id, x, y}, {Phase::Up, id, x, y}}, dt);
    };
    c.Update(hud, {}, dt);
    // a narrow side strip (4:3 to 16:9): PAUSE and GPS between the lessons' picture and the distance box, which both
    // keep to the 4:3 HUD's edge
    for (const float strip : {0.0f, 80.0f, 160.0f}) {
        Context narrow = hud;
        narrow.outW = 960 + 2 * int(strip), narrow.hudLeft = strip, narrow.hudRight = 960 + strip;
        Controls n;
        n.Update(narrow, {}, dt);
        const auto &pause = n.Buttons()[kPause], &gps = n.Buttons()[kGps];
        UCHECK(pause.x - pause.r > strip + 190 && gps.x - gps.r > pause.x + pause.r && gps.x + gps.r < strip + 415);
    }
    // team view: MOVE, AIM, SPECIALS, STOP / COVER, TEAM, FACE, SOLDIER, ZOOM, GPS, REPORT, PAUSE
    for (int s = 0; s < kSlots; ++s) UCHECK(c.Buttons()[size_t(s)].shown);
    UCHECK(c.Buttons()[kBig].icon == Icon::Move && c.Buttons()[kSpecial].icon == Icon::Specials);
    // MOVE: the PC's MOVEMENT_CURSOR command on release, no pad button
    Output o = tap(hud, kBig, 1);
    UCHECK(o.moveCommand && o.buttons == 0);
    UCHECK(!c.Update(hud, {}, dt).moveCommand);
    UCHECK(tap(hud, kFace, 20).buttons == in::kR3);
    c.Update(hud, {}, dt);
    // a tap within one VBlank still reaches the game for that VBlank (AIM: Square), and only then
    o = tap(hud, kAim, 2);
    UCHECK((o.buttons & in::kSquare) && !(c.Update(hud, {}, dt).buttons & in::kSquare));
    // a held button holds its pad button (GO / BOUND in move mode: Cross; held = the game's repeat = bound)
    Context move = hud;
    move.mode = Mode::Move;
    c.Update(move, {}, dt);
    UCHECK(c.Buttons()[kBig].icon == Icon::GoBound);
    auto [bx, by] = at(kBig);
    UCHECK(c.Update(move, Events{{Phase::Down, 3, bx, by}}, dt).buttons & in::kCross);
    for (int i = 0; i < 40; ++i) UCHECK(c.Update(move, {}, dt).buttons & in::kCross);
    UCHECK(c.Held(kBig) > Controls::kRepeatDelay);
    UCHECK(!(c.Update(move, Events{{Phase::Up, 3, bx, by}}, dt).buttons & in::kCross));
    // move mode: the first free finger places the movement cursor
    o = c.Update(move, Events{{Phase::Down, 4, 700, 400}, {Phase::Move, 4, 720, 380}}, dt);
    UCHECK(o.pointer && o.px == 720 && o.py == 380 && o.rx < 0);
    // GO takes the place seen when it was pressed: the finger on it moves nothing until the button is let go
    o = c.Update(move, Events{{Phase::Down, 9, bx, by}, {Phase::Move, 4, 724, 380}}, dt);
    UCHECK((o.buttons & in::kCross) && !o.pointer);
    UCHECK(!c.Update(move, Events{{Phase::Up, 9, bx, by}}, dt).pointer);
    o = c.Update(move, {}, dt);
    UCHECK(o.pointer && o.px == 724);
    c.Update(move, Events{{Phase::Up, 4, 720, 380}}, dt);
    // team view: a free finger is the right stick (the camera); the D-pad's arms are its directions
    c.Update(hud, {}, dt);
    o = c.Update(hud, Events{{Phase::Down, 5, 700, 400}, {Phase::Move, 5, 700 + 720 * 0.09f, 400}}, dt);
    UCHECK(o.rx == 255 && o.ry == 128 && !o.pointer);
    c.Update(hud, Events{{Phase::Up, 5, 700, 400}}, dt);
    o = c.Update(hud, Events{{Phase::Down, 6, 134 + 80, 597}}, dt);
    UCHECK(o.buttons == in::kRight);
    c.Update(hud, Events{{Phase::Up, 6, 214, 597}}, dt);
    UCHECK(c.Update(hud, Events{{Phase::Down, 7, 134, 597 - 80}, {Phase::Up, 7, 134, 597 - 80}}, dt).buttons == in::kUp);
    // ZOOM toggles L1 and strips the screen to what the zoom is for; the zoom's button turns it off again
    UCHECK(tap(hud, kZoom, 8).buttons & in::kL1);
    Context zoomed = hud;
    zoomed.zoomed = true;
    o = c.Update(zoomed, {}, dt);
    UCHECK(o.buttons & in::kL1);
    UCHECK(!c.Buttons()[kBig].shown && !c.Buttons()[kStop].shown && !c.Buttons()[kTeam].shown &&
           !c.Buttons()[kGps].shown && !c.Buttons()[kSoldier].shown && !c.Buttons()[kFace].shown);
    UCHECK(c.Buttons()[kAim].shown && c.Buttons()[kSpecial].shown && c.Buttons()[kZoom].shown &&
           c.Buttons()[kZoom].lit && c.Buttons()[kPause].shown);
    Context zoomAim = zoomed;
    zoomAim.mode = Mode::Aim;
    c.Update(zoomAim, {}, dt);
    UCHECK(c.Buttons()[kBig].shown && c.Buttons()[kBig].icon == Icon::FireSuppress && c.Buttons()[kStop].shown &&
           !c.Buttons()[kTeam].shown);
    UCHECK(!(tap(zoomed, kZoom, 9).buttons & in::kL1));
    UCHECK(!(c.Update(hud, {}, dt).buttons & in::kL1));
    // a toggle the game does not take lets go
    tap(hud, kZoom, 10);
    for (int i = 0; i < 45; ++i) c.Update(hud, {}, dt);
    UCHECK(!(c.Update(hud, {}, dt).buttons & in::kL1));
    // SPECIALS: Square held until the game's special-item state opens, then let go
    o = tap(hud, kSpecial, 11);
    UCHECK(o.buttons & in::kSquare);
    for (int i = 0; i < 30; ++i) UCHECK(c.Update(hud, {}, dt).buttons & in::kSquare);
    Context specials = hud;
    specials.mode = Mode::Grenade;
    specials.specialItem = 1;
    o = c.Update(specials, {}, dt);
    UCHECK(!(o.buttons & in::kSquare));
    // there the D-pad picks the item, the one action button throws or fires, BACK cancels
    UCHECK(c.Buttons()[kBig].shown && c.Buttons()[kBig].icon == Icon::Throw && c.Buttons()[kBig].bit == in::kCross);
    UCHECK(c.Buttons()[kStop].icon == Icon::Back && !c.Buttons()[kAim].shown && !c.Buttons()[kSpecial].shown);
    UCHECK(c.Update(specials, Events{{Phase::Down, 12, 134 + 80, 597}, {Phase::Up, 12, 214, 597}}, dt).buttons ==
           in::kRight);
    // the support's place: the finger is the pointer, as for the movement cursor; the frags are aimed with the stick
    o = c.Update(specials, Events{{Phase::Down, 15, 700, 300}, {Phase::Move, 15, 760, 300}}, dt);
    UCHECK(!o.pointer && o.lx > 128);
    c.Update(specials, Events{{Phase::Up, 15, 760, 300}}, dt);
    specials.specialItem = 3;
    o = c.Update(specials, Events{{Phase::Down, 15, 700, 300}}, dt);
    UCHECK(o.pointer && o.px == 700 && o.py == 300 && o.lx < 0);
    UCHECK(c.Update(specials, Events{{Phase::Down, 16, 900, 300}, {Phase::Move, 16, 950, 300}}, dt).rx > 128);
    c.Update(specials, Events{{Phase::Up, 15, 700, 300}, {Phase::Up, 16, 950, 300}}, dt);
    specials.specialItem = 4;
    c.Update(specials, {}, dt);
    UCHECK(c.Buttons()[kBig].icon == Icon::Fire);
    // refused (no grenades, a moving team): let go after a second
    c.Update(hud, {}, dt);
    tap(hud, kSpecial, 13);
    for (int i = 0; i < 70; ++i) c.Update(hud, {}, dt);
    UCHECK(!(c.Update(hud, {}, dt).buttons & in::kSquare));
    // a button held while the state changes lets go (another button may sit there now)
    const auto [ax, ay] = at(kAim);
    UCHECK(c.Update(hud, Events{{Phase::Down, 14, ax, ay}}, dt).buttons & in::kSquare);
    Context aim = hud;
    aim.mode = Mode::Aim;
    UCHECK(!(c.Update(aim, {}, dt).buttons & in::kSquare));
    c.Update(aim, Events{{Phase::Up, 14, ax, ay}}, dt);
    // a cutscene: PAUSE only
    Context cut;
    cut.screen = Screen::Cutscene;
    cut.outW = 1560, cut.outH = 720;
    c.Update(cut, {}, dt);
    for (int s = 0; s < kSlots; ++s) UCHECK(c.Buttons()[size_t(s)].shown == (s == kPause));
    UCHECK(tap(cut, kPause, 15).buttons == in::kStart);
    // a movie: no buttons, a tap skips (Cross for three VBlanks)
    Context video = cut;
    video.screen = Screen::Video;
    o = c.Update(video, Events{{Phase::Down, 16, 10, 10}, {Phase::Up, 16, 10, 10}}, dt);
    for (int s = 0; s < kSlots; ++s) UCHECK(!c.Buttons()[size_t(s)].shown);
    UCHECK(o.buttons == in::kCross && c.Update(video, {}, dt).buttons == in::kCross &&
           c.Update(video, {}, dt).buttons == in::kCross && c.Update(video, {}, dt).buttons == 0);
    // the menus: the finger is the mouse (down while it touches, the release reported at its last place)
    Context menu = cut;
    menu.screen = Screen::Menu;
    o = c.Update(menu, Events{{Phase::Down, 17, 400, 300}}, dt);
    UCHECK(o.mouse && o.mouseDown && o.mx == 400 && o.my == 300 && o.buttons == 0);
    o = c.Update(menu, Events{{Phase::Up, 17, 410, 300}}, dt);
    UCHECK(o.mouse && !o.mouseDown && o.mx == 410);
    // a tap within one VBlank (Android's quick taps): down for that VBlank, up at the next
    o = c.Update(menu, Events{{Phase::Down, 19, 500, 200}, {Phase::Up, 19, 500, 200}}, dt);
    UCHECK(o.mouse && o.mouseDown && o.mx == 500);
    o = c.Update(menu, {}, dt);
    UCHECK(o.mouse && !o.mouseDown && o.mx == 500 && o.my == 200);
    UCHECK(!c.Update(menu, {}, dt).mouse);
    // two thumbs typing: the next finger lands before the last one lifts. Each is its own tap (the first is released
    // where it is when the second lands; its own lift is ignored), one edge per VBlank
    auto mouseAt = [&](const Events& ev, bool down, float x) {
        const Output m = c.Update(menu, ev, dt);
        return m.mouse && m.mouseDown == down && m.mx == x;
    };
    UCHECK(mouseAt(Events{{Phase::Down, 20, 100, 100}}, true, 100));
    UCHECK(mouseAt(Events{{Phase::Down, 21, 300, 100}}, false, 100));
    UCHECK(mouseAt(Events{{Phase::Up, 20, 100, 100}}, true, 300));
    UCHECK(mouseAt(Events{{Phase::Up, 21, 300, 100}}, false, 300));
    UCHECK(!c.Update(menu, {}, dt).mouse);
    // one finger lifts and the next lands in the same VBlank: release, then the new press a VBlank later
    UCHECK(mouseAt(Events{{Phase::Down, 22, 100, 100}}, true, 100));
    UCHECK(mouseAt(Events{{Phase::Up, 22, 100, 100}, {Phase::Down, 23, 200, 100}}, false, 100));
    UCHECK(mouseAt({}, true, 200));
    UCHECK(mouseAt(Events{{Phase::Move, 23, 205, 100}}, true, 205));  // a move of the held finger: at once
    UCHECK(mouseAt(Events{{Phase::Up, 23, 205, 100}}, false, 205));
    // two quick taps inside one VBlank: both, in order
    UCHECK(mouseAt(Events{{Phase::Down, 24, 50, 50}, {Phase::Up, 24, 50, 50}, {Phase::Down, 25, 60, 50},
                          {Phase::Up, 25, 60, 50}}, true, 50));
    UCHECK(mouseAt({}, false, 50) && mouseAt({}, true, 60) && mouseAt({}, false, 60));
    UCHECK(!c.Update(menu, {}, dt).mouse);
    // loading / no HUD: nothing
    Context none;
    none.outW = 1560, none.outH = 720;
    o = c.Update(none, Events{{Phase::Down, 18, 10, 10}}, dt);
    UCHECK(o.buttons == 0 && !o.mouse && o.rx < 0 && o.lx < 0);
}

// QoL (owner 2026-12-17): with the keyboard / mouse in use the legend is buttons, as on touch: the mouse over one
// highlights it, the left button pressed there shows it pressed, its release there sends the entry's message (a
// release elsewhere nothing); the entry's key held shows it pressed; a controller brings the glyph legend back.
static void testKbmLegendButtons() {
    using namespace ui::kbm;
    struct Probe : CUIButton {
        using CUIButton::CUIButton;
        std::vector<int> got;
        std::unique_ptr<CUIControl> Clone() const override { return std::make_unique<Probe>(*this); }
        bool ProcessMessage(const CUIMessage& m) override {
            if (m.cls == 1) got.push_back(m.msg);
            return CUIButton::ProcessMessage(m);
        }
    };
    auto* mm = MenuManager();
    auto parent = std::make_shared<CUIMenu>(CalcStrCRC("KbmLegendParent"));
    mm->LaunchMenu(parent->Crc(), 0, 0, 1, parent);
    auto page = std::make_shared<CUIMenu>(CalcStrCRC("KbmLegendPage"));
    page->backMenu = parent->Crc();
    page->legendOn = 1 << 2;  // X
    page->legendText[2] = CalcStrID("menu.Globals.Clear");
    auto probe = std::make_unique<Probe>(CalcStrCRC("Probe"));
    Probe* focus = probe.get();
    probe->SetPos(0.2f, 0.2f);
    probe->width = 200, probe->height = 30;
    const ui::Vec2 onControl{probe->GetPos().x + 100, probe->GetPos().y + 15};
    page->controls.emplace_back(focus->crc, std::move(probe));
    mm->LaunchMenu(page->Crc(), 0, 0, 1, page);
    UCHECK(mm->GetCurrMenu() == page.get());
    page->SetFocusControl(focus);
    // window pixels of a menu-plane point (640 x 480 window and output: WindowToUi is a scale and an offset)
    const ui::Vec2 o = WindowToUi(0, 0, 640, 480, 640, 480), ux = WindowToUi(100, 0, 640, 480, 640, 480),
                   uy = WindowToUi(0, 100, 640, 480, 640, 480);
    fsw::input::InputFrame f;
    auto frame = [&](ui::Vec2 at, bool left, Family family = Family::Keyboard) {
        f.kbm.mouseX = int(std::lround((at.x - o.x) * 100 / (ux.x - o.x)));
        f.kbm.mouseY = int(std::lround((at.y - o.y) * 100 / (uy.y - o.y)));
        f.kbm.mouseButtons = left ? 1u << 1 : 0u;
        SetFrame(f, 640, 480, 640, 480, family);
        Update(mm->GetCurrMenu(), true);
    };
    auto centre = [&](int i) {
        float x = 0, y = 0, w = 0, h = 0;
        UCHECK(page->LegendRect(i, &x, &y, &w, &h));
        return ui::Vec2{x + w / 2, y + h / 2};
    };
    // a controller: the glyph legend
    SetFrame(f, 640, 480, 640, 480, Family::Xbox);
    UCHECK(!ButtonLegend());
    float gx, gy, gw, gh;
    UCHECK(page->LegendRect(2, &gx, &gy, &gw, &gh));
    // the keyboard / mouse: buttons (the touch layout), the keycap of the entry's key (Q: Square)
    frame({0, 0}, false);
    UCHECK(LegendMouseKeycap(0) == 5 && LegendMouseKeycap(1) == 49 && LegendMouseKeycap(2) == -1);
    UCHECK(ButtonLegend() && LegendKeycap(2) == 29 && LegendKeycap(1) == 1);
    float bx, by, bw, bh;
    UCHECK(page->LegendRect(2, &bx, &by, &bw, &bh) && (bw != gw || bh != gh || bx != gx || by != gy));
    UCHECK(page->LegendRect(1, &bx, &by, &bw, &bh));  // Back (backMenu)
    UCHECK(!page->LegendRect(3, &bx, &by, &bw, &bh));
    UCHECK(LegendButtonLook(page.get(), 2) == LegendLook::Plain);
    // over X: highlighted, nothing sent, the focus stays
    frame(centre(2), false);
    UCHECK(LegendButtonLook(page.get(), 2) == LegendLook::Hovered && LegendButtonLook(page.get(), 1) == LegendLook::Plain);
    UCHECK(focus->got.empty() && page->Focus() == focus);
    // pressed: the pressed look, still nothing; released there: X and its release
    frame(centre(2), true);
    UCHECK(LegendButtonLook(page.get(), 2) == LegendLook::Pressed && focus->got.empty());
    frame(centre(2), false);
    UCHECK((focus->got == std::vector<int>{kMsgX, kMsgXUp}));
    focus->got.clear();
    // pressed on X, released off it (on the control): nothing; pressed on the control, released on X: no X
    frame(centre(2), true);
    frame(onControl, true);
    UCHECK(LegendButtonLook(page.get(), 2) == LegendLook::Plain);
    frame(onControl, false);
    UCHECK(focus->got.empty());
    frame(onControl, true);
    frame(centre(2), false);
    UCHECK(std::find(focus->got.begin(), focus->got.end(), kMsgX) == focus->got.end());
    focus->got.clear();
    // the entry's key held (Q): pressed
    frame({0, 0}, false);
    f.kbm.setKey(20, true);
    frame({0, 0}, false);
    UCHECK(LegendButtonLook(page.get(), 2) == LegendLook::Pressed);
    f.kbm.setKey(20, false);
    frame({0, 0}, false);
    // a pad press switches back to the glyphs at once
    SetFrame(f, 640, 480, 640, 480, Family::Xbox);
    UCHECK(!ButtonLegend());
    // the Back button: back to the parent
    frame(centre(1), false);
    frame(centre(1), true);
    UCHECK(mm->GetCurrMenu() == page.get());
    frame(centre(1), false);
    UCHECK(mm->GetCurrMenu() == parent.get());
    // leave the pad as the device used last (the device tracker follows the frames without a family)
    fsw::input::InputFrame pad;
    SetFrame({}, 640, 480, 640, 480);
    pad.pad[0].buttons = fsw::input::kCross;
    SetFrame(pad, 640, 480, 640, 480);
    SetFrame({}, 640, 480, 640, 480);
    UCHECK(!ButtonLegend());
}

// In a headset a hand or a controller is the finger on the menus' screen (xr_menu.h).
static void testHeadsetPointer() {
    using namespace ui::kbm;
    struct Probe : CUIButton {
        using CUIButton::CUIButton;
        int pressed = 0;
        std::unique_ptr<CUIControl> Clone() const override { return std::make_unique<Probe>(*this); }
        bool ProcessMessage(const CUIMessage& m) override {
            pressed += m.cls == 1 && m.msg == kMsgA;
            return CUIButton::ProcessMessage(m);
        }
    };
    auto* mm = MenuManager();
    auto& ray = fsw::xr::menuRay;
    ray = {};
    ray.visible = true;
    fsw::stereo::enabled = true;
    SetTouchMenus(true);
    const ui::Vec2 o = WindowToUi(0, 0, 640, 480, 640, 480), one = WindowToUi(100, 100, 640, 480, 640, 480);
    const auto window = [&](ui::Vec2 at) { return ui::Vec2{(at.x - o.x) * 100 / (one.x - o.x), (at.y - o.y) * 100 / (one.y - o.y)}; };
    const auto takes = [&](ui::Vec2 at, bool hand, bool on) { return TakesFinger(window(at).x, window(at).y, 640, 480, 640, 480, hand, on); };
    fsw::input::InputFrame f;
    const auto frame = [&](ui::Vec2 at, bool down) {
        f.kbm.mouseX = int(std::lround(window(at).x)), f.kbm.mouseY = int(std::lround(window(at).y));
        f.kbm.mouseButtons = down ? 1u << 1 : 0u;
        ray.down = down;
        SetFrame(f, 640, 480, 640, 480, Family::Xbox);
        Update(mm->GetCurrMenu(), true);
    };
    auto parent = std::make_shared<CUIMenu>(CalcStrCRC("HeadsetParent"));
    mm->LaunchMenu(parent->Crc(), 0, 0, 1, parent);
    // The title page knows Start alone, and films end with any button. So a pinch or a trigger is a finger there wherever it points, and it
    // counts even if it is drawn along.
    for (const float along : {0.f, 150.f}) {
        auto title = std::make_shared<CUIMenu>(CalcStrCRC("HeadsetTitle"));
        title->backMenu = parent->Crc();
        title->startFunction = CalcStrCRC("GO_BACK");
        mm->LaunchMenu(title->Crc(), 0, 0, 1, title);
        mm->ProcessMessage({1, kMsgA, 0}), mm->ProcessMessage({1, kMsgAUp, 0});
        UCHECK(mm->GetCurrMenu() == title.get());
        for (const bool hand : {false, true}) UCHECK(takes({300, 200}, hand, true) && takes({300, 200}, hand, false));
        frame({300, 200}, false);
        frame({300, 200}, true);
        frame({300 + along, 200}, true);
        UCHECK(mm->GetCurrMenu() == title.get());
        frame({300 + along, 200}, false);
        UCHECK(mm->GetCurrMenu() == parent.get());
    }
    // A page with something to choose: a hand has to point at the screen, a trigger at something. Beside that it is the button for what
    // the sticks chose.
    auto page = std::make_shared<CUIMenu>(CalcStrCRC("HeadsetPage"));
    page->backMenu = parent->Crc();
    Probe* button[2];
    for (int i : {0, 1}) {
        auto probe = std::make_unique<Probe>(CalcStrCRC("Button"));
        probe->crc = CalcStrCRC(i ? "Second" : "First");
        button[i] = probe.get();
        probe->SetPos(0.2f, i ? 0.4f : 0.2f);
        probe->width = 200, probe->height = 30;
        page->controls.emplace_back(probe->crc, std::move(probe));
    }
    const auto on = [&](int i) { return ui::Vec2{button[i]->GetPos().x + 100, button[i]->GetPos().y + 15}; };
    mm->LaunchMenu(page->Crc(), 0, 0, 1, page);
    page->SetFocusControl(button[0]);
    const ui::Vec2 beside{on(1).x + 200, on(1).y};
    UCHECK(takes(on(1), true, true) && takes(on(1), false, true) && !takes(on(1), true, false) && !takes(on(1), false, false));
    UCHECK(takes(beside, true, true) && !takes(beside, false, true));
    float x, y, w, h;
    UCHECK(page->LegendRect(1, &x, &y, &w, &h) && takes({x + w / 2, y + h / 2}, false, true));
    // What it points at is chosen, a press there presses it, a swipe doesn't. A hand that is lost has pressed nothing.
    frame(on(1), false);
    UCHECK(page->Focus() == button[1] && !button[1]->pressed);
    frame(on(1), true), frame(on(1), false);
    UCHECK(button[1]->pressed == 1 && !button[0]->pressed);
    frame(on(0), true), frame({on(0).x + 80, on(0).y}, true), frame({on(0).x + 80, on(0).y}, false);
    frame(on(0), true), ray.cancel = true, ray.visible = false, frame(on(0), false), ray.cancel = false, ray.visible = true, frame(on(0), false);
    UCHECK(!button[0]->pressed && button[1]->pressed == 1);
    // The name that is offered stays while the pointer only crosses the letters: OK takes it, a letter begins another.
    for (const bool letter : {false, true}) {
        char name[32] = "default";
        auto edit = std::make_shared<CUIMenu>(CalcStrCRC(letter ? "HeadsetLetter" : "HeadsetName"));
        edit->backMenu = parent->Crc();
        auto own = std::make_unique<CUITextEditControl>(CalcStrCRC("Name"));
        auto* grid = own.get();
        grid->text = name;
        grid->SetPos(0.2f, 0.1f);
        grid->width = 380, grid->height = 300;
        const int okCol = grid->col, okRow = grid->row;
        edit->controls.emplace_back(grid->crc, std::move(own));
        mm->LaunchMenu(edit->Crc(), 0, 0, 1, edit);
        edit->SetFocusControl(grid);
        const auto key = [&](int col, int row) { return grid->CellPoint(col, row, &w, &h); };
        frame(key(0, 0), false);
        frame(key(1, 2), false);
        UCHECK(grid->col == 1 && grid->row == 2 && std::string(name) == "default");
        const auto at = letter ? key(1, 2) : key(okCol, okRow);
        frame(at, false);
        frame(at, true);
        UCHECK(std::string(name) == (letter ? "" : "default"));
        frame(at, false);
        UCHECK(std::string(name) == (letter ? "N" : "default"));
        if (!letter) continue;
        frame(key(2, 2), true), frame(key(2, 2), false);
        UCHECK(std::string(name) == "NO");
    }
    fsw::stereo::enabled = false;
    ray = {};
    SetTouchMenus(false);
    mm->ClearMenuStack();
    SetFrame({}, 640, 480, 640, 480);
}

// Escape in the mission is Start (game/kbm_input.cpp MapToPad): the pause menu that press opens within
// CUIInputManager::Update must not take the same press as its Back; the next press is Back.
static void testKbmEscapeOpensPause() {
    using namespace ui::kbm;
    struct Probe : CUIButton {
        using CUIButton::CUIButton;
        std::vector<int> got;
        std::unique_ptr<CUIControl> Clone() const override { return std::make_unique<Probe>(*this); }
        bool ProcessMessage(const CUIMessage& m) override {
            if (m.cls == 1) got.push_back(m.msg);
            return CUIButton::ProcessMessage(m);
        }
    };
    auto* mm = MenuManager();
    auto game = std::make_shared<CUIMenu>(CalcStrCRC("KbmEscGame"));
    mm->LaunchMenu(game->Crc(), 0, 0, 1, game);
    auto pause = std::make_shared<CUIMenu>(CalcStrCRC("KbmEscPause"));
    pause->backMenu = game->Crc();
    auto probe = std::make_unique<Probe>(CalcStrCRC("ResumeProbe"));
    Probe* focus = probe.get();
    pause->controls.emplace_back(focus->crc, std::move(probe));
    fsw::input::InputFrame f;
    auto frame = [&](bool esc, const CUIMenu* before) {
        f.kbm.setKey(41, esc);
        SetFrame(f, 640, 480, 640, 480, Family::Keyboard);
        Update(before, true);
    };
    frame(false, game.get());
    // the press: Start opened the pause menu earlier in this update (before = the menu under it)
    const CUIMenu* before = mm->GetCurrMenu();
    mm->LaunchMenu(pause->Crc(), 0, 0, 1, pause);
    pause->SetFocusControl(focus);
    frame(true, before);
    UCHECK(mm->GetCurrMenu() == pause.get() && focus->got.empty());
    frame(true, pause.get());  // held: no new press
    UCHECK(mm->GetCurrMenu() == pause.get() && focus->got.empty());
    frame(false, pause.get());
    // the next press: Back
    frame(true, pause.get());
    UCHECK(mm->GetCurrMenu() == game.get());
    frame(false, game.get());
    mm->ClearMenuStack();
    // leave the pad as the device used last (as testKbmLegendButtons)
    fsw::input::InputFrame pad;
    SetFrame({}, 640, 480, 640, 480);
    pad.pad[0].buttons = fsw::input::kCross;
    SetFrame(pad, 640, 480, 640, 480);
    SetFrame({}, 640, 480, 640, 480);
    UCHECK(!ButtonLegend());
}

// The cross-save account prompt (the profile menu's L1 / R1, ui::PromptAccount): the shell's callback re-reads the
// profile list (LoadProfiles -> ReadProfileInfo), whose "Loading" boxes run menu frames (MMI_ProcessMenu) while the
// password editor's OK is still running, after Back() released that editor's menu. Those frames must keep the menu:
// the callback's captures (the cross-save request it starts next) are used afterwards. Release 0.1.0 closed here.
// Globals, not captures: a freed callback must not be read to find out that it was freed.
static std::weak_ptr<int> gPromptToken;
static int gPromptCalls = 0;
static bool gPromptAlive = false;

static void testPromptAccountNestedFrames() {
    namespace fs = std::filesystem;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path root = fs::temp_directory_path() / ("fsw-ui-prompt-" + std::to_string(stamp));
    std::error_code ec;
    fs::create_directories(root, ec);
    UCHECK(!ec);
    const fs::path previous = CProfileManager::SaveRoot();
    CProfileManager::SetSaveRoot(root);
    {
        CProfileManager writer;  // one profile: ReadProfileInfo shows its "Loading" / "Loaded" boxes
        UCHECK(writer.AddProfile("ALPHA", 0, 0) && writer.WriteProfileInfo(false));
    }
    ShellHandler::Init(true, false);  // (an earlier test may have stopped the platform)
    const bool wasShell = CSettings::Get()->inShell;
    CSettings::Get()->inShell = true;  // the profile menu is the shell's
    MMI::SetVSyncHook([] { return true; });
    auto* menus = MenuManager();
    auto base = std::make_shared<CUIMenu>(CalcStrCRC("PromptAccountBase"));
    menus->LaunchMenu(base->Crc(), 0, 0, 1, base);
    auto token = std::make_shared<int>(1);
    gPromptToken = token;
    gPromptCalls = 0;
    gPromptAlive = false;
    ui::PromptAccount([token](std::string nick, std::string password) {
        ++gPromptCalls;
            CProfileManager::Get()->ReadProfileInfo(false);
        gPromptAlive = !gPromptToken.expired();
        if (gPromptAlive && (nick != "TESTER" || password != "TESTPASS" || *token != 1)) gPromptAlive = false;
    });
    token.reset();
    auto enter = [&](const char* text) {
        CUIMenu* m = menus->GetCurrMenu();
        auto* grid = m ? dynamic_cast<CUITextEditControl*>(m->Focus()) : nullptr;
        UCHECK(grid && grid->text && grid->capacity > int(std::strlen(text)));
        if (!grid || !grid->text) return;
        std::strncpy(grid->text, text, size_t(grid->capacity - 1));
        grid->col = 2, grid->row = 6;  // the grid's OK
        m->ProcessMessage({1, kMsgA});
    };
    enter("TESTER");
    enter("TESTPASS");
    UCHECK(gPromptCalls == 1);
    UCHECK(gPromptAlive);
    UCHECK(menus->GetCurrentMenuCRC() == base->Crc());  // back on the menu that asked
    menus->ClearMenuStack();
    menus->CollectGarbage();
    UCHECK(gPromptToken.expired());
    MMI::SetVSyncHook(nullptr);
    CSettings::Get()->inShell = wasShell;
    CProfileManager::SetSaveRoot(previous);
    fs::remove_all(root, ec);
}

int UiTests(int* checks) {
    testPromptAccountNestedFrames();
    testTouchControls();
    testTouchHints();
    testKbmLegendButtons();
    testHeadsetPointer();
    testKbmEscapeOpensPause();
    testNewsTicker();
    testAudioOptions();
    testVideoOptions();
    testBindPages();
    testMenuExtensions();
    testMultiplayer();
    testDiscordScreen();
    testControlClones();
    testChangeMission();
    testTimedImage();
    testVideoRefresh();
    testControlProperties();
    testListProperties();
    testCamera();
    // PAL 0x1b6418..0x1b64cc with a coloured menu tint.
    constexpr unsigned ms[] = {0, 20, 40, 60, 80, 100, 160, 200, 240, 320, 500, 700, 1000};
    constexpr unsigned alpha[] = {25, 34, 43, 48, 50, 49, 28, 9, 0, 20, 23, 42, 29};
    for (size_t i = 0; i < std::size(ms); ++i)
        UCHECK(CUIListBoxControl::ArrowTint(0x60332211u, ms[i]) == ((alpha[i] << 24) | 0x332211u));
    UCHECK(near(ui::PadWideText(2, 3, 10, ui::kJustifyRight, false), 2 - ui::ConvertPixelWidth(10), 1e-5f));
    UCHECK(near(ui::PadText(2, 3, 10, ui::kJustifyRight, false), 5 - ui::ConvertPixelWidth(10), 1e-5f));
    // PAL PadText truncates the scaled advance for both text encodings.
    struct Credit { int width; float scale; int pixels; };
    for (auto c : {Credit{49, 1.1f, 53}, {51, 1.1f, 56}, {103, 1.1f, 113},
                   {73, 1.375f, 100}, {55, 5.5f, 302}, {61, 11.f, 671}}) {
        const float x = 4 - ui::ConvertPixelWidth(float(c.pixels)) * .5f;
        UCHECK(near(ui::PadText(2, 4, c.width, ui::kJustifyCenter, false, c.scale), x, 1e-5f));
        UCHECK(near(ui::PadWideText(2, 4, c.width, ui::kJustifyCenter, false, c.scale), x, 1e-5f));
    }
    testStaticCrc();
    testWindowToUi();
    testDevice();
    testPadPrompts();
    testVitaPrompts();
    testVitaTouch();
    testOurArt();
    testRemadeArt();
    testButtonTokens();
    *checks += u_checks;
    return u_failures;
}
