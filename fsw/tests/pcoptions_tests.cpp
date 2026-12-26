// Tests for the PC options (game/pc_options.h) and the keyboard / mouse bindings (game/kbm_bindings.h,
// game/kbm_input.h): the defaults against the Steam KeyMap.txt layout, the PC's built-in table, rebind / conflict /
// reset, the fsw.ini round trips, the pad mapping and FUN_10304620's pointer step and edge scroll.
// `--keymap <KeyMap.txt>` also parses a real KeyMap.txt (the PC version's file, read-only) and compares.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <string>

#include "game/camera.h"
#include "game/hud_cmd.h"
#include "game/kbm_bindings.h"
#include "game/kbm_input.h"
#include "game/late_camera.h"
#include "game/pc_art.h"
#include "game/pc_options.h"
#include "platform/settings_ini.h"
#include "../../engine/tests/unread_file.h"
#include "render/frame_layout.h"
#include "script/script_manager.h"
#include "ui/display_menu.h"
#include "ui/settings_file.h"
#include "ui/ui_kbm.h"
#include "ui/profile.h"

namespace kbm = fsw::game::kbm;
using fsw::game::PcOptions;

static int g_failures = 0, g_checks = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        ++g_checks;                                                              \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                                        \
        }                                                                        \
    } while (0)

static bool near(float a, float b, float eps) { return std::fabs(a - b) <= eps; }

// The Steam release's KeyMap.txt command lines (the layout the Readme's control list gives too)
static const struct { const char* command; const char* keys[3]; } kKeyMap[] = {
    {"ACTION_BUTTON", {"LMOUSE", "RCTRL"}}, {"CANCEL", {"`", "X", "MOUSE3"}}, {"MOVEMENT_CURSOR", {"RMOUSE", "NUM0"}},
    {"SWITCH_TEAMS", {"MMOUSE", "TAB"}}, {"SELECT_TL", {"W"}}, {"SELECT_AR", {"A"}}, {"SELECT_G", {"S"}},
    {"SELECT_R", {"D"}}, {"TAKE_COVER", {"SPACE", "MOUSE4"}}, {"GPS", {"E"}}, {"REPORTING", {"F1", "Q"}},
    {"FACING", {"F"}}, {"FRAG_GRENADE", {"1"}}, {"M4203_GRENADE", {"2"}}, {"SMOKE_GRENADE", {"3"}},
    {"INDIRECT_FIRE", {"4"}}, {"ZOOM", {"LSHIFT"}}, {"ZOOM_IN", {"WHEELUP"}}, {"ZOOM_OUT", {"WHEELDOWN"}},
    {"CHAT", {"T", "/", "\\"}}, {"MOVE_UP", {"UP"}}, {"MOVE_DOWN", {"DOWN"}}, {"MOVE_LEFT", {"LEFT"}},
    {"MOVE_RIGHT", {"RIGHT"}},
};

static void testDefaults() {
    const kbm::Bindings& d = kbm::Bindings::Defaults();
    CHECK(sizeof kKeyMap / sizeof kKeyMap[0] == size_t(kbm::kSoldierView));
    for (const auto& e : kKeyMap) {
        const int c = kbm::CommandFromName(e.command);
        CHECK(c >= 0);
        if (c < 0) continue;
        for (int s = 0; s < kbm::kSlots; ++s) {
            const int want = e.keys[s] ? kbm::KeyFromName(e.keys[s]) : kbm::kNoKey;
            CHECK(!e.keys[s] || want != kbm::kNoKey);
            CHECK(d.keys[size_t(c)][size_t(s)] == want);
        }
    }
    CHECK(d.Conflicts().empty());
    // the HUD command ids of the PC's table (0x106de610)
    CHECK(kbm::Info(kbm::kActionButton).hudCommand == 9 && kbm::Info(kbm::kCancel).hudCommand == 10);
    CHECK(kbm::Info(kbm::kMovementCursor).hudCommand == 29 && kbm::Info(kbm::kSelectG).hudCommand == 2);
    CHECK(kbm::Info(kbm::kFacing).hudCommand == 8 && kbm::Info(kbm::kMoveRight).hudCommand == 27);
    // a few scancodes (SDL): W 26, Space 44, the grave 53, left shift 225; the mouse codes
    CHECK(d.keys[kbm::kSelectTL][0] == 26 && d.keys[kbm::kTakeCover][0] == 44 && d.keys[kbm::kCancel][0] == 53);
    CHECK(d.keys[kbm::kZoom][0] == 225 && d.keys[kbm::kActionButton][0] == kbm::kMouseBase + 1);
    CHECK(d.keys[kbm::kMovementCursor][0] == kbm::kMouseBase + 3 && d.keys[kbm::kZoomIn][0] == kbm::kWheelUp);
    // the PC's built-in table (0x106deb38): the KeyMap layout but CHAT on ENTER, no MOUSE3 / MOUSE4, CANCEL ` X
    const kbm::Bindings pc = kbm::Bindings::PcBuiltIn();
    CHECK(pc.Has(kbm::kChat, kbm::KeyFromName("ENTER")) && !pc.Has(kbm::kChat, kbm::KeyFromName("T")));
    CHECK(pc.Has(kbm::kCancel, kbm::KeyFromName("X")) && !pc.Has(kbm::kCancel, kbm::KeyFromName("MOUSE3")));
    CHECK(pc.keys[kbm::kSelectTL] == d.keys[kbm::kSelectTL] && pc.keys[kbm::kFacing] == d.keys[kbm::kFacing]);
    // names round trip
    for (int k = 0; k < kbm::kKeyCount; ++k) CHECK(kbm::KeyFromName(kbm::KeyName(k)) == k);
    CHECK(kbm::KeyName(kbm::kNoKey) == "none" && kbm::KeyFromName("lmouse") == kbm::kMouseBase + 1);
}

static void testRebind() {
    kbm::Bindings b = kbm::Bindings::Defaults();
    const int space = kbm::KeyFromName("SPACE"), w = kbm::KeyFromName("W"), g = kbm::KeyFromName("G");
    // a free key: just bound
    CHECK(b.Bind(kbm::kFacing, 1, g) == -1 && b.Has(kbm::kFacing, g));
    // a key of another command: a swap (the other command gets this slot's old key in the key's slot)
    CHECK(b.Bind(kbm::kSelectTL, 0, space) == kbm::kTakeCover);
    CHECK(b.keys[kbm::kSelectTL][0] == space && b.keys[kbm::kTakeCover][0] == w);
    CHECK(b.Conflicts().empty());
    // into an empty slot: the other command loses it
    b = kbm::Bindings::Defaults();
    CHECK(b.Bind(kbm::kGps, 1, space) == kbm::kTakeCover);
    CHECK(!b.Has(kbm::kTakeCover, space) && b.keys[kbm::kTakeCover][0] == kbm::kNoKey);
    CHECK(b.Has(kbm::kTakeCover, kbm::KeyFromName("MOUSE4")) && b.Conflicts().empty());
    // within one command: the key moves between slots
    b = kbm::Bindings::Defaults();
    b.Bind(kbm::kActionButton, 2, kbm::KeyFromName("RCTRL"));
    CHECK(b.keys[kbm::kActionButton][2] == kbm::KeyFromName("RCTRL") && b.keys[kbm::kActionButton][1] == kbm::kNoKey);
    // clear and reset
    b.Clear(kbm::kActionButton, 0);
    CHECK(b.keys[kbm::kActionButton][0] == kbm::kNoKey);
    CHECK(kbm::PromptKey(kbm::kSelectTL) == w);
    b.Reset();
    CHECK(b == kbm::Bindings::Defaults());
    // arrow keys can be rebound (the PC refuses it)
    CHECK(b.Bind(kbm::kMoveUp, 0, w) == kbm::kSelectTL && b.keys[kbm::kMoveUp][0] == w);
    // a hand-made conflict is reported
    kbm::Bindings c;
    c.keys[0][0] = 5, c.keys[1][0] = 5;
    CHECK(c.Conflicts().size() == 1 && c.Conflicts()[0] == 5);
}

// The port's own keys (F9 the debug menu, F12, Alt+Enter): a key the player bound only does its command.
static void testPortKeys() {
    using kbm::PortKey;
    constexpr int f1 = 58, f9 = 66, f12 = 69, enter = 40, alt = 226, rightAlt = 230;
    auto& b = kbm::PlayerBindings(0);
    b.Reset();
    CHECK(b.CommandOf(f1) == kbm::kReporting && kbm::PortKeyFor(f1, 0, false) == PortKey::None);
    CHECK(kbm::PortKeyFor(f9, 0, false) == PortKey::DebugMenu);
    CHECK(kbm::PortKeyFor(f12, 0, false) == PortKey::Screenshot);
    CHECK(kbm::PortKeyFor(enter, 0, false) == PortKey::None);
    CHECK(kbm::PortKeyFor(enter, alt, false) == PortKey::Fullscreen);
    CHECK(kbm::PortKeyFor(enter, rightAlt, false) == PortKey::Fullscreen);
    // the mapping page waits: the key is the player's choice
    for (int key : {f9, f12, enter}) CHECK(kbm::PortKeyFor(key, alt, true) == PortKey::None);
    b.Bind(kbm::kGps, 1, f9);
    CHECK(kbm::PortKeyFor(f9, 0, false) == PortKey::None && kbm::PortKeyFor(f12, 0, false) == PortKey::Screenshot);
    b.Clear(kbm::kGps, 1);
    CHECK(kbm::PortKeyFor(f9, 0, false) == PortKey::DebugMenu);
    b.Bind(kbm::kGps, 1, f12);
    CHECK(kbm::PortKeyFor(f12, 0, false) == PortKey::None);
    b.Bind(kbm::kGps, 1, alt);
    CHECK(kbm::PortKeyFor(enter, alt, false) == PortKey::None && kbm::PortKeyFor(enter, rightAlt, false) == PortKey::Fullscreen);
    b.Bind(kbm::kChat, 0, enter);
    CHECK(kbm::PortKeyFor(enter, rightAlt, false) == PortKey::None);
    CHECK(kbm::FreeKey(kbm::KeyFromName("V")) && !kbm::FreeKey(enter));  // V: the co-op voice key
    b.Reset();
}

// fsw.ini as the menus write it (ui/settings_file.h): each section, with everything else kept.
static void testSettingsFile() {
    const auto file = std::filesystem::temp_directory_path() / ("fsw-settings-" + std::to_string(std::random_device{}()) + ".ini");
    std::ofstream(file) << "; mine\n[display]\ncatch_up = 0\nvsync = 1\n[developer]\ninfinite_downs = 1\n[extra]\nkept = a b\n";
    kbm::PlayerBindings(0).Reset();
    kbm::PlayerBindings(0).Bind(kbm::kGps, 2, 66);
    kbm::PlayerButtonMap(1).bind(4, fsw::input::kR1);
    const auto options = fsw::game::Options();
    fsw::game::Options().levelFog = false;
    CHECK(!ui::SaveSettings({}, "windowed"));
    CHECK(ui::SaveSettings(file, "borderless"));
    std::string text;
    CHECK(fsw::ini::readFile(file, text));
    const auto doc = fsw::ini::parse(text);
    auto is = [&](const char* section, const char* key, const char* value) {
        const auto* found = doc.find(section, key);
        return found && *found == value;
    };
    CHECK(is("display", "catch_up", "0") && is("developer", "infinite_downs", "1") && is("extra", "kept", "a b"));
    CHECK(is("display", "window_mode", "borderless") && is("display", "colours", "pc") && is("display", "brightness", "100"));
    CHECK(is("graphics", "level_fog", "0") && is("graphics", "draw_distance", "ps2") && is("extras", "pc_art", "auto"));
    CHECK(is("controls", "GPS", "E none F9") && is("controls", "CANCEL", "` X MOUSE3") && is("controls", "mouse_invert_y", "-1"));
    CHECK(is("pad", "l1", "l1") && is("pad2", "l1", "r1") && is("pad2", "r1", "l1") && is("audio", "quality", "3"));
    CHECK(kbm::ReadBindings(doc) == kbm::PlayerBindings(0) && kbm::ReadButtonMap(doc, 1) == kbm::PlayerButtonMap(1));
    CHECK(ui::SaveSettings(file, "borderless"));  // written again: the same file
    std::string again;
    CHECK(fsw::ini::readFile(file, again) && again == text);
    std::ofstream(file) << "[extra]\nkept = a b\n[display]\nvsync = 0\ninternal_hei";  // damaged: whole again, with what it still said
    CHECK(ui::SaveSettings(file, "borderless") && fsw::ini::readFile(file, again));
    CHECK(again.find("kept = a b\n") != std::string::npos && again.find("internal_height = ") != std::string::npos && again.find("internal_hei\n") == std::string::npos);
    std::filesystem::remove(file);
    kbm::PlayerBindings(0).Reset();
    kbm::PlayerButtonMap(1) = {};
    fsw::game::Options() = options;
}

#ifndef _WIN32
// The same file when it was there at the start and couldn't be read: it stays as it is, and once it can be read again only
// what the player has changed goes in.
static void testUnreadSettingsFile(fsw::tests::Unread how) {
    namespace fs = std::filesystem;
    const fs::path top = fs::temp_directory_path() / ("fsw-unread-" + std::to_string(std::random_device{}())), file = top / "cfg" / "fsw.ini";
    fs::create_directories(file.parent_path());
    const auto options = fsw::game::Options();
    const auto save = [&] { return ui::SaveSettings(file, "borderless"); };
    const std::string before = "[display]\nvsync = 0\n\n[graphics]\nlevel_fog = 0\n\n[controls]\nCANCEL = X\nGPS = G\n\n[extra]\nkept = a b\n";
    std::ofstream(file) << before;
    kbm::PlayerBindings(0).Reset();
    fsw::game::Options() = {};
    std::string text;
    {
        const fsw::tests::UnreadFile unread(file, how);
        ui::SettingsUnread("borderless");
        CHECK(!save());
        fsw::game::Options().bloom = false;
        kbm::PlayerBindings(0).Bind(kbm::kGps, 2, 66);
        CHECK(!save() && unread.IsUntouched());
    }
    CHECK(fsw::ini::readFile(file, text) && text == before);
    CHECK(save() && fsw::ini::readFile(file, text));
    CHECK(text == "; Full Spectrum Warrior settings.\n\n[display]\nvsync = 0\n\n[graphics]\nlevel_fog = 0\nbloom = 0\n\n[controls]\nCANCEL = X\n"
                  "GPS = E none F9\n\n[extra]\nkept = a b\n");
    CHECK(!ui::SaveSettings(top, "borderless"));  // (a folder)
    fs::remove(file);  // gone in the meantime: all of it again
    CHECK(save() && fsw::ini::readFile(file, text) && text.find("level_fog = 1") != std::string::npos && text.find("[audio]") != std::string::npos);
    fs::remove_all(top);
    kbm::PlayerBindings(0).Reset();
    fsw::game::Options() = options;
}
#endif

static void testIni() {
    kbm::Bindings b = kbm::Bindings::Defaults();
    CHECK(b.cameraSensitivity == 192 && b.cursorSensitivity == 192 && b.mouseInvertY == -1);
    const auto limits = kbm::ReadBindings(fsw::ini::parse(
        "[controls]\ncamera_sensitivity = 999\ncursor_sensitivity = -3\nmouse_invert_y = bad\n"));
    CHECK(limits.cameraSensitivity == 254 && limits.cursorSensitivity == 0 && limits.mouseInvertY == -1);
    b.cameraSensitivity = 128;
    b.cursorSensitivity = 256;
    b.mouseInvertY = 1;
    b.Clear(kbm::kActionButton, 0);
    b.Clear(kbm::kCancel, 0);
    b.Bind(kbm::kCancel, 1, kbm::KeyFromName(";"));  // a key the INI parser would take for a comment
    b.Bind(kbm::kGps, 2, kbm::KeyFromName("N"));
    b.Clear(kbm::kChat, 0), b.Clear(kbm::kChat, 1), b.Clear(kbm::kChat, 2);
    fsw::ini::Document doc = fsw::ini::parse("[game]\nlanguage = ENG\n[other]\nkept = 1\n");
    kbm::WriteBindings(b, doc);
    CHECK(kbm::ReadBindings(doc) == b);
    using namespace fsw::game;
    PcOptions o;
    CHECK(o.quality() == Quality::High);
    o.levelFog = false;
    for (auto q : {Quality::Low, Quality::Medium, Quality::High}) {
        o.setQuality(q);
        CHECK(o.quality() == q && !o.levelFog);
        CHECK(o.environmentHigh == (q != Quality::Low));
        CHECK(int(o.textureDetail) == int(q) && int(o.shadows) == 2 - int(q));
        CHECK(o.dynamicLights == (q == Quality::High) && o.bloom == o.dynamicLights);
        WriteOptions(o, doc);
        CHECK(ReadOptions(doc) == o);
    }
    o.characterDetail = CharacterDetail::Highest;
    CHECK(o.quality() == Quality::Custom);
    o.levelFog = false, o.drawDistance = fsw::game::DrawDistance::Pc, o.shadows = fsw::game::ShadowDetail::Off;
    o.characterDetail = fsw::game::CharacterDetail::Highest, o.bloom = false;
    o.touchHints = false;
    CHECK(o.hudAspect == fsw::game::PcOptions{}.hudAspect);
    for (int i = 0; i < 4; ++i) {
        o.hudAspect = fsw::game::HudAspect(i);
        fsw::game::WriteOptions(o, doc);
        CHECK(fsw::game::ReadOptions(doc) == o);
    }
    const std::string text = fsw::ini::serialize(doc, "test");
    const fsw::ini::Document back = fsw::ini::parse(text);
    CHECK(kbm::ReadBindings(back) == b);
    for (int slot = 0; slot < kbm::kSlots; ++slot) {
        kbm::Bindings sparse;
        for (int c = 0; c < kbm::kCommandCount; ++c)
            sparse.keys[c][slot] = 4 + c;
        kbm::WriteBindings(sparse, doc);
        CHECK(kbm::ReadBindings(fsw::ini::parse(fsw::ini::serialize(doc, {}))) == sparse);
    }
    CHECK(fsw::game::ReadOptions(back) == o);
    CHECK(back.find("other", "kept") && *back.find("other", "kept") == "1");
    CHECK(back.find("game", "language") && *back.find("game", "language") == "ENG");
    // defaults for a missing section / command, unknown names ignored
    CHECK(kbm::ReadBindings(fsw::ini::parse("")) == kbm::Bindings::Defaults());
    CHECK(fsw::game::ReadOptions(fsw::ini::parse("")) == PcOptions{});
    const kbm::Bindings p = kbm::ReadBindings(fsw::ini::parse("[controls]\nGPS = G BOGUS\nNOPE = X\n"));
    CHECK(p.keys[kbm::kGps][0] == kbm::KeyFromName("G") && p.keys[kbm::kGps][1] == kbm::kNoKey);
    CHECK(p.keys[kbm::kCancel] == kbm::Bindings::Defaults().keys[kbm::kCancel]);
    const PcOptions q = fsw::game::ReadOptions(fsw::ini::parse("[graphics]\nshadows = LOW\ndraw_distance = far\n"));
    CHECK(q.shadows == fsw::game::ShadowDetail::Low && q.drawDistance == fsw::game::DrawDistance::Ps2);
    // PC art (window reflections + PC-only scenery): auto follows the PC data, on/off force it
    CHECK(q.pcArt == fsw::game::PcArt::Auto && fsw::game::PcArtOn(q, true) && !fsw::game::PcArtOn(q, false));
    for (int i = 0; i < 3; ++i) {
        o.pcArt = fsw::game::PcArt(i);
        fsw::game::WriteOptions(o, doc);
        CHECK(fsw::game::ReadOptions(fsw::ini::parse(fsw::ini::serialize(doc, "test"))).pcArt == o.pcArt);
    }
    CHECK(fsw::game::PcArtOn(o, true) == false);
    CHECK(q.startFilm == fsw::StartFilm::New);
    for (const auto film : {fsw::StartFilm::Off, fsw::StartFilm::New, fsw::StartFilm::Original}) {
        o.startFilm = film;
        fsw::game::WriteOptions(o, doc);
        CHECK(fsw::game::ReadOptions(fsw::ini::parse(fsw::ini::serialize(doc, "test"))) == o);
    }
    o.pcArt = fsw::game::PcArt::On;
    CHECK(fsw::game::PcArtOn(o, false));
    CHECK(fsw::game::ReadOptions(fsw::ini::parse("[extras]\npc_art = 0\n")).pcArt == fsw::game::PcArt::Off);
    // the PC-only props: scenery everywhere, the Chapter 5-1 parking gate's Havok barriers kept out (gameplay)
    int gameplay = -1;
    CHECK(fsw::game::PcOnlyPropCount("chapter5_1", &gameplay) == 15 && gameplay == 15);
    CHECK(fsw::game::PcOnlyPropCount("Training1", &gameplay) == 342 && gameplay == 0);
    CHECK(fsw::game::PcOnlyPropCount("Epilogue3", &gameplay) == 0);
    // the owner's 2026-12-15 extras: defaults, round trip, the field of view clamped to its range
    CHECK(PcOptions{}.visibleFlies && PcOptions{}.burningBuildings && !PcOptions{}.fasterAiAwareness);
    CHECK(PcOptions{}.fieldOfView == PcOptions::kPcFieldOfView);
    {
        float fov = 0, x = 0, y = 0;
        PcOptions{}.Projection(&fov, &x, &y);  // the PC: the camera's 80 degrees, no overscan scale
        CHECK(fov == 1.3962634f && x == 1.0f && y == 1.0f);
        PcOptions wide;
        wide.fieldOfView = 100;
        wide.Projection(&fov, &x, &y);
        CHECK(std::fabs(fov - 100 * 0.017453292f) < 1e-6f && x == 1.0f && y == 1.0f);
        wide.fieldOfView = 77;  // between: 77 degrees across, y on the way from the PS2's 1.07 / 1.1 to square
        wide.Projection(&fov, &x, &y);
        CHECK(fov == 1.3962634f && std::fabs(2 * std::atan(std::tan(fov / 2) / x) - 77 * 0.017453292f) < 1e-5f);
        CHECK(y < x && y > x * 1.07f / 1.1f);
    }
    {
        PcOptions e;
        e.visibleFlies = e.burningBuildings = false;
        e.fasterAiAwareness = e.bodyLimit = true;
        e.fieldOfView = PcOptions::kPs2FieldOfView;
        float fov = 0, x = 0, y = 0;
        e.Projection(&fov, &x, &y);  // the PS2 picture: SetProjMatrix's 1.1 / 1.07
        CHECK(fov == 1.3962634f && x == 1.1f && y == 1.07f);
        fsw::ini::Document extras;
        WriteOptions(e, extras);
        CHECK(ReadOptions(extras) == e);
        e.bodyLimit = false;
        WriteOptions(e, extras);
        CHECK(ReadOptions(extras) == e);
        CHECK(ReadOptions(fsw::ini::parse("[graphics]\nfield_of_view = 200\n")).fieldOfView == PcOptions::kMaxFieldOfView);
        CHECK(ReadOptions(fsw::ini::parse("[graphics]\nfield_of_view = 10\n")).fieldOfView == PcOptions::kMinFieldOfView);
        CHECK(ReadOptions(fsw::ini::parse("[graphics]\nfield_of_view = wide\n")).fieldOfView == PcOptions::kPcFieldOfView);
    }
    // player 2's own section
    kbm::WriteBindings(kbm::Bindings{}, doc, 1);
    CHECK(doc.find("controls.p2", "ACTION_BUTTON") && *doc.find("controls.p2", "ACTION_BUTTON") == "none");
}

static void testPad() {
    using namespace fsw::input;
    kbm::PlayerInput p;
    const kbm::Bindings& b = kbm::Bindings::Defaults();
    KbmState k;
    PadState pad;
    kbm::MapToPad(p, b, k, 640, 480, pad);
    CHECK(pad.buttons == 0);
    const int c = kbm::KeyFromName("C");
    CHECK(b.Has(kbm::kSoldierView, c));
    k.setKey(c, true);
    for (int tick = 0; tick < 2; ++tick) {
        pad = {};
        kbm::MapToPad(p, b, k, 640, 480, pad);
        CHECK(pad.buttons == kR1);
    }
    k.setKey(c, false);
    pad = {};
    kbm::MapToPad(p, b, k, 640, 480, pad);
    CHECK(pad.buttons == 0);
    auto custom = kbm::ReadBindings(fsw::ini::parse("[controls]\nSOLDIER_VIEW = G\n"));
    k.setKey(kbm::KeyFromName("G"), true);
    kbm::MapToPad(p, custom, k, 640, 480, pad);
    CHECK(pad.buttons == kR1);
    k = {};
    auto legacy = kbm::ReadBindings(fsw::ini::parse("[controls]\nFACING = C\n"));
    CHECK(legacy.Has(kbm::kFacing, c) && legacy.Has(kbm::kSoldierView, kbm::KeyFromName("G")));
    CHECK(legacy.Conflicts().empty());
    CHECK(kbm::ReadBindings(fsw::ini::parse("[controls]\nSOLDIER_VIEW = none\n")).keys[kbm::kSoldierView][0] ==
          kbm::kNoKey);
    k.setKey(26, true);   // W: SELECT_TL -> D-pad up
    k.setKey(43, true);   // Tab: SWITCH_TEAMS -> Triangle
    k.mouseButtons = 1u << 1;  // LMOUSE: ACTION -> Cross
    pad = PadState{};
    kbm::MapToPad(p, b, k, 640, 480, pad);
    CHECK(pad.buttons == (kUp | kTriangle | kCross));
    // the wheel: ZOOM_IN latches L1 on, ZOOM_OUT off; Escape is Start
    k = KbmState{};
    k.wheel = 1;
    pad = PadState{};
    kbm::MapToPad(p, b, k, 640, 480, pad);
    CHECK(pad.buttons == kL1 && p.zoomLatch);
    pad = PadState{};
    kbm::MapToPad(p, b, k, 640, 480, pad);
    CHECK(pad.buttons == kL1);
    k.wheel = 0;
    k.setKey(41, true);
    pad = PadState{};
    kbm::MapToPad(p, b, k, 640, 480, pad);
    CHECK(pad.buttons == kStart && !p.zoomLatch);
    {
        // Escape still held from the pause menu's Back when the HUD takes the input again: no Start (the menu would
        // open again) until it is let go; the next press is Start
        kbm::PlayerInput fresh;
        KbmState esc;
        esc.setKey(41, true);
        for (int i = 0; i < 2; ++i) {
            pad = PadState{};
            kbm::MapToPad(fresh, b, esc, 640, 480, pad);
            CHECK(!(pad.buttons & kStart));
        }
        pad = PadState{};
        kbm::MapToPad(fresh, b, KbmState{}, 640, 480, pad);
        CHECK(!(pad.buttons & kStart));
        pad = PadState{};
        kbm::MapToPad(fresh, b, esc, 640, 480, pad);
        CHECK(pad.buttons & kStart);
    }
    // The same for the mouse's button or the ACTION key that answered a question in the mission: no order until the next press.
    for (const bool mouse : {true, false}) {
        kbm::PlayerInput fresh;
        KbmState held;
        if (mouse) held.mouseButtons = 1u << 1;
        else held.setKey(b.keys[kbm::kActionButton][0] < kbm::kMouseBase ? b.keys[kbm::kActionButton][0] : b.keys[kbm::kActionButton][1], true);
        for (const auto& [state, action] : {std::pair{held, false}, {held, false}, {KbmState{}, false}, {held, true}, {held, true}}) {
            pad = PadState{};
            kbm::MapToPad(fresh, b, state, 640, 480, pad);
            CHECK(bool(pad.buttons & kCross) == action);
        }
    }
    // the arrows: the held MOVE_* directions
    k = KbmState{};
    k.setKey(80, true);  // left
    k.setKey(81, true);  // down
    kbm::MapToPad(p, b, k, 640, 480, pad);
    CHECK(p.moveH == -1 && p.moveV == 1);
    // DirectInput MOUSE3, the first side button, cancels without opening the movement cursor.
    k = KbmState{};
    k.mouseButtons = 1u << 4;
    pad = PadState{};
    kbm::MapToPad(p, b, k, 640, 480, pad);
    CHECK((pad.buttons & kCircle) && !p.movementCursorHeld);
    // Movement cursor uses an absolute position and leaves a real pad's axes intact.
    k = KbmState{};
    k.mouseX = 320, k.mouseY = 240;
    pad = PadState{};
    kbm::MapToPad(p, b, k, 640, 480, pad);
    k.mouseButtons = 1u << 3;
    k.mouseX = 325;
    pad = PadState{};
    pad.lx = 180;
    kbm::MapToPad(p, b, k, 640, 480, pad);
    CHECK(pad.lx == 180 && pad.ly == 0x80);
    CHECK(p.pointerX == 325 * 16384 / 640 && p.pointerMoved && p.movementCursorHeld);
    CHECK(!p.movementCursorReleased);
    // The right click that closed the pause menu as its Back does not open the cursor when it is let go.
    kbm::PlayerInput back;
    for (int frame = 0; frame < 4; ++frame) {
        k.mouseButtons = frame < 2 ? 1u << 3 : 0;
        kbm::MapToPad(back, b, k, 640, 480, pad);
        CHECK(!back.movementCursorHeld && !back.movementCursorReleased);
    }
    // A stationary right click after it provides a pick position.
    kbm::PlayerInput fresh;
    kbm::MapToPad(fresh, b, KbmState{}, 640, 480, pad);
    k.mouseButtons = 1u << 3;
    k.mouseX = 480;
    k.mouseY = 120;
    k.hasMousePosition = true;
    pad = PadState{};
    kbm::MapToPad(fresh, b, k, 640, 480, pad);
    CHECK(fresh.pointerX == 12288 && fresh.pointerY == 4096 && fresh.pointerMoved && fresh.movementCursorHeld);
    CHECK(pad.lx == 0x80 && pad.ly == 0x80);
    k.mouseButtons = 0;
    kbm::MapToPad(fresh, b, k, 640, 480, pad);
    CHECK(fresh.movementCursorReleased && !fresh.movementCursorHeld);
    CHECK(fresh.pointerX == 12288 && fresh.pointerY == 4096);
    kbm::MapToPad(fresh, b, k, 640, 480, pad);
    CHECK(!fresh.movementCursorReleased);
    kbm::MapToPad(fresh, b, k, 960, 480, pad);
    CHECK(fresh.pointerX == 8192 && fresh.pointerY == 4096);

    // A button-only replay can activate the command without claiming a screen position.
    kbm::PlayerInput buttonOnly;
    k = KbmState{};
    kbm::MapToPad(buttonOnly, b, k, 640, 480, pad);
    k.mouseButtons = 1u << 3;
    kbm::MapToPad(buttonOnly, b, k, 640, 480, pad);
    CHECK(buttonOnly.movementCursorHeld && !buttonOnly.pointerMoved);
}

static void testPointerDirection() {
    using fsw::render::ComputeFrameLayout;
    const auto normal = ComputeFrameLayout(1920, 1080);
    const auto wide = ComputeFrameLayout(3840, 1080);
    fsw::game::ZeroCamera camera;
    kbm::PlayerInput p;
    CHECK(!kbm::PointerDirection(p, camera, normal));
    p.pointerMoved = true;
    const auto centre = kbm::PointerDirection(p, camera, normal);
    CHECK(centre && near(centre->x, 1.0f, 1e-6f) && near(centre->y, 0.0f, 1e-6f) && near(centre->z, 0.0f, 1e-6f));

    p.pointerX = 8192 + 4096;
    p.pointerY = 4096;
    const auto side = kbm::PointerDirection(p, camera, normal);
    p.pointerX = 8192 + 2048;
    const auto wideSide = kbm::PointerDirection(p, camera, wide);
    CHECK(side && wideSide && side->z > 0.0f && side->y > 0.0f);
    CHECK(side && wideSide && near(side->x, wideSide->x, 1e-6f) && near(side->y, wideSide->y, 1e-6f) &&
          near(side->z, wideSide->z, 1e-6f));

    p.pointerY = 0;
    CHECK(!kbm::PointerDirection(p, camera, ComputeFrameLayout(600, 800)));
}

static void testEdgeScroll() {
    kbm::PlayerInput p;
    fsw::game::CMainCamera cam;
    cam.azimuth = 0.5f, cam.inclination = 0.0f;
    // no pointer motion yet: nothing turns
    CHECK(kbm::EdgeScroll(p, cam, 0.02f) == 1 && cam.azimuth == 0.5f);
    // the arrow key step: ((256 - 64) x 192 / 256 + 64) x 4 / 3 = 277, (int)(2.0 x 0.02 x 150) = 6 ticks:
    // 6 x 277 x 16 / 256 = 103 across, 6 x 277 x 21 / 256 = 136 down
    p.moveH = 1, p.moveV = 1;
    kbm::EdgeScroll(p, cam, 0.02f);
    CHECK(p.pointerX == 8192 + 103 && p.pointerY == 8192 + 136);
    p.moveH = p.moveV = 0;
    // the pointer half way into the left band: azimuth -= 0.5 x 1.5 x 0.7 x dt
    p.pointerX = int(0.05f * 16384), p.pointerY = 8192;
    const float a0 = cam.azimuth;
    CHECK(kbm::EdgeScroll(p, cam, 0.02f) == 6);
    const float x = float(p.pointerX) * 6.1035156e-05f;
    CHECK(near(cam.azimuth - a0, ((x - 0.1f) / 0.1f) * 1.5f * 0.7f * 0.02f, 1e-6f));
    // the bottom band: the inclination goes down, clamped at the camera's minimum; zoomed: x 0.35
    p.pointerX = 8192, p.pointerY = 16383;
    cam.inclination = cam.minInclination + 0.001f;
    CHECK(kbm::EdgeScroll(p, cam, 0.02f) == 5);
    CHECK(cam.inclination == cam.minInclination);
    p.pointerX = 16383, p.pointerY = 8192;
    cam.flags |= 8;
    const float a1 = cam.azimuth;
    kbm::EdgeScroll(p, cam, 0.02f);
    const float xr = float(16383) * 6.1035156e-05f;
    CHECK(near(cam.azimuth - a1, ((xr - 0.9f) / 0.1f) * 1.5f * 0.35f * 0.7f * 0.02f, 1e-6f));

    kbm::SetMissionHud(true);
    kbm::Player(0).pointerMoved = true;
    kbm::Player(0).pointerX = 0;
    auto* mainCamera = fsw::game::CCameraManager::Get()->Main();
    mainCamera->azimuth = 0.5f;
    ui::kbm::SetFrame({}, 640, 480, 640, 480, ui::kbm::Family::Xbox);
    kbm::HudTick(0.02f);
    CHECK(mainCamera->azimuth == 0.5f);
    ui::kbm::SetFrame({}, 640, 480, 640, 480, ui::kbm::Family::Keyboard);
    // outside the pointer states (no CHUDMoveCursorState here) the pointer does not edge scroll; the captured mouse
    // turns the camera instead (game/kbm_input.h PointerState)
    CHECK(!kbm::PointerState());
    kbm::Player(0).lookMode = false;
    kbm::HudTick(0.02f);
    CHECK(mainCamera->azimuth == 0.5f);
    kbm::Player(0).lookMode = true;
    auto* mission = fsw::game::CHUDCmd::Get();
    auto* before = mission->state;
    const uint32_t beforeFlags = mission->flags;
    mission->state = &fsw::game::CHUDInactiveState::s_Instance;
    mission->flags |= 1;
    CHECK(kbm::MouseLooks());
    // the PC's camera axes (CInputMapManager::Update 0x1032f1f0 -> CMainCamera::HandleAxes 0x101ffe50): 100 counts
    // at the default sensitivity 0xc0: (144 + 64) x 100 / 256 = 81, x 0.0091552455 the turn; y steps the inclination
    // by 0.4 x that in the team follow state
    kbm::Player(0).lookX = 100;
    kbm::Player(0).lookY = -40;  // up: -32 scaled
    mainCamera->state = 1;
    mainCamera->inclination = 0.0f;
    const float turn = 81.25f * 0.0091552455f * 0.75f;  // PC 0x10200450, +0x334 x DAT_106dc784
    float pendingTurn, pendingTilt;
    kbm::PendingLook(0, 0, &pendingTurn, &pendingTilt);
    kbm::CameraTick(0.02f);
    CHECK(near(mainCamera->azimuth, .5f + turn, 1e-6f));
    CHECK(near(mainCamera->inclination, 0.4f * 32.5f * 0.0091552455f, 1e-6f));
    // what the pictures before the tick showed is what the tick did
    CHECK(near(pendingTurn, turn, 1e-6f) && near(pendingTilt, mainCamera->inclination, 1e-6f));
    CHECK(kbm::Look().open && near(kbm::Look().turn, turn, 1e-6f) && near(kbm::Look().tilt, pendingTilt, 1e-6f));
    // nothing runs on after the counts: no speed left, no pull
    mainCamera->mouse = true;
    mainCamera->UpdateAngularMotion(.02f);
    CHECK(near(mainCamera->azimuth, .5f + turn, 1e-6f) && mainCamera->azimuthVel == 0);
    mainCamera->mouse = false;
    // single counts add up (the PC's own division drops them)
    mainCamera->azimuth = .5f;
    for (int i = 0; i < 100; ++i) {
        kbm::Player(0).lookX = 1;
        kbm::CameraTick(0.02f);
    }
    CHECK(near(mainCamera->azimuth, .5f + turn, 1e-5f));
    {
        // a lesson's lock on the camera stick holds the mouse too (CHUDCmd::HandleMsg 0x102fda50)
        auto* scripts = fsw::script::CScriptManager::Get();
        scripts->LockInput(fsw::script::kActRightStick, true);
        mainCamera->azimuth = .5f;
        kbm::Player(0).lookX = 100;
        kbm::CameraTick(0.02f);
        CHECK(mainCamera->azimuth == .5f && !kbm::Look().open && kbm::Player(0).lookX == 0);
        scripts->LockAll(false);
        // a picture between ticks: the soldiers blended, the mouse's own turn as new as it is
        fsw::game::OrbitPose a, b;
        a.radius = b.radius = 2, a.vertical = b.vertical = a.lookHeight = b.lookHeight = .6f;
        a.lookatDist = b.lookatDist = a.lookatDist2 = b.lookatDist2 = 3;
        a.minInclination = b.minInclination = -.8f, a.maxInclination = b.maxInclination = .54f;
        b.reference = b.viewed = {1, 0, 0};
        a.azimuth = 3.1f, b.azimuth = -3.1f;  // across the seam: .0832 on
        fsw::game::OrbitPose want = b;
        want.reference = want.viewed = {.5f, 0, 0};
        want.azimuth = 3.1f + .0415927f + .2f, want.inclination = .54f;
        const auto got = fsw::game::late::Place(a, b, .5f, .2f, 5), exact = want.Matrix();
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 3; ++j) CHECK(near(got.m[i][j], exact.m[i][j], 1e-5f));
    }
    mainCamera->PostUpdate();
    mainCamera->azimuth = .5f;
    mainCamera->inclination = 0;
    const auto savedOptions = SettingsGameOptions();
    auto inverted = savedOptions;
    inverted.cameraH = inverted.cameraV = 1;
    SetGameOptions(inverted);
    for (int overrideY : {-1, 0, 1}) {
        kbm::PlayerBindings().mouseInvertY = overrideY;
        kbm::Player(0).lookX = 100;
        kbm::Player(0).lookY = -40;
        mainCamera->inclination = 0;
        mainCamera->azimuth = .5f;
        kbm::CameraTick(.02f);
        CHECK(mainCamera->azimuth < .5f);
        CHECK(overrideY == 0 ? mainCamera->inclination > 0 : mainCamera->inclination < 0);
    }
    SetGameOptions(savedOptions);
    mainCamera->azimuth = .5f;
    mainCamera->inclination = 0;
    kbm::PlayerBindings().mouseInvertY = 1;
    fsw::input::KbmState mouse;
    fsw::input::PadState lookPad;
    mouse.hasMousePosition = true;
    for (int count : {0, 40, 100, 100}) {
        mouse.mouseX = count;
        mouse.mouseY = -count * 2 / 5;
        kbm::MapToPad(kbm::Player(), kbm::PlayerBindings(), mouse, 5120, 1440, lookPad);
    }
    kbm::CameraTick(1.f / 60);
    CHECK(near(mainCamera->azimuth, .5f + turn, 1e-6f));
    CHECK(near(mainCamera->inclination, -.4f * 32.5f * .0091552455f, 1e-6f));
    CHECK(kbm::Player().lookX == 0 && kbm::Player().lookY == 0);
    kbm::Player().lookX = 100;
    kbm::PlayerBindings().cameraSensitivity = 0;
    mainCamera->azimuth = .5f;
    kbm::CameraTick(.02f);
    CHECK(near(mainCamera->azimuth, .5f + .75f * 25 * .0091552455f, 1e-6f));
    kbm::PlayerBindings().Reset();
    kbm::Player(0).lookX = kbm::Player(0).lookY = 0;
    kbm::Player(0).moveH = -1;  // a held arrow key: int(450 x dt) = 9 counts, scaled 7
    mainCamera->azimuth = .5f;
    kbm::CameraTick(0.02f);
    CHECK(near(mainCamera->azimuth, .5f - .75f * 7 * 0.0091552455f, 1e-6f));
    CHECK(kbm::Look().open && kbm::Look().turn == 0);  // (blended between the ticks, not the mouse's)
    kbm::Player(0).moveH = 0;
    kbm::CameraTick(0.02f);
    CHECK(near(mainCamera->azimuth, .5f - .75f * 7 * 0.0091552455f, 1e-6f));
    mainCamera->state = 0;
    kbm::Player(0).lookMode = false;
    {
        // FACING is the PC's command 8 (the PS2's R3); TAKE_COVER / FRAG give the PC's own ids as edges
        kbm::PlayerInput q;
        fsw::input::KbmState k;
        fsw::input::PadState pad;
        k.setKey(9, true);   // F
        k.setKey(44, true);  // Space (TAKE_COVER)
        kbm::MapToPad(q, kbm::Bindings::Defaults(), k, 640, 480, pad);
        CHECK((pad.buttons & fsw::input::kR3) && !(pad.buttons & fsw::input::kCross));
        k = {};
        k.setKey(44, true);
        k.setKey(30, true);  // 1 (FRAG_GRENADE)
        kbm::MapToPad(q, kbm::Bindings::Defaults(), k, 640, 480, pad);
        CHECK(q.pcDown == (1u << 1) && q.pcUp == 0);
        k = {};
        kbm::MapToPad(q, kbm::Bindings::Defaults(), k, 640, 480, pad);
        kbm::MapToPad(q, kbm::Bindings::Defaults(), k, 640, 480, pad);  // another poll during a LAN wait
        CHECK(q.pcUp == ((1u << 0) | (1u << 1)) && q.pcDown == (1u << 1));
    }
    auto* hud = fsw::game::CHUDCmd::Get();
    auto* saved = hud->state;
    hud->state = &fsw::game::CHUDGrenadeState::s_Instance;
    kbm::Player().lookMode = true;
    CHECK(!kbm::MouseLooks());
    hud->grenade.yaw = 0.5f;
    hud->grenade.power = 0.4f;
    kbm::Player().lookX = 100;
    kbm::Player().lookY = 120;
    kbm::HudTick(1.f / 60);
    CHECK(std::abs(hud->grenade.yaw - 0.5604246f) < .00001f);
    CHECK(std::abs(hud->grenade.power - 0.3230959f) < .00001f);
    hud->grenade.HandleMouse(0, 2000);
    CHECK(hud->grenade.power == 0.f);
    auto* tc = fsw::game::CTargetCursor::Get();
    // An upward mouse delta raises both the camera and throw power.
    // Check both directions, including overrides of the saved profile.
    mainCamera->state = 1;
    for (int profile : {0, 1}) {
        auto options = savedOptions;
        options.cameraV = profile;
        SetGameOptions(options);
        for (int overrideY : {-1, 0, 1}) {
            kbm::PlayerBindings().mouseInvertY = overrideY;
            for (int dy : {-40, 40}) {
                const bool flip = overrideY < 0 ? profile != 0 : overrideY != 0;
                const int rise = flip ? dy : -dy;
                for (int item : {1, 2}) { // frag and smoke
                    hud->grenade.item = item;
                    hud->grenade.power = .5f;
                    kbm::Player().lookY = dy;
                    kbm::HudTick(.02f);
                    CHECK(near(hud->grenade.power, .5f + .07f * rise * .0091552455f, 1e-6f));
                    CHECK(kbm::Player().lookY == 0);
                }
                // M203 and team targeting (point / suppression) take their aim from the camera.
                tc->active = true;
                for (int kind : {7, 0}) {
                    tc->kind = kind;
                    if (!kind) hud->state = &fsw::game::CHUDTeamTargetingState::s_Instance;
                    mainCamera->inclination = 0;
                    kbm::Player().lookY = dy;
                    kbm::CameraTick(.02f);
                    CHECK(mainCamera->inclination * rise > 0);
                }
                tc->active = false;
                hud->state = &fsw::game::CHUDGrenadeState::s_Instance;
            }
        }
    }
    SetGameOptions(savedOptions);
    kbm::PlayerBindings().Reset();
    tc->active = true;
    tc->kind = 7;
    CHECK(kbm::MouseLooks());
    fsw::game::CCameraManager::Get()->Reset();
    mainCamera->physics.matrix.m[0][0] = 0;
    mainCamera->physics.matrix.m[0][1] = 0.6f;
    mainCamera->physics.matrix.m[0][2] = 0.8f;
    tc->Update(.02f);
    CHECK(near(tc->box.dir.z, .8f, .00001f) && near(tc->box.dir.y, .6f, .00001f));
    // the soldier's own aim too, without a nudge back
    hud->state = &fsw::game::CHUDSoldierTargetingState::s_Instance;
    tc->kind = 3;
    mainCamera->physics.matrix.m[0][2] = -0.8f;
    const float held = mainCamera->azimuth;
    tc->Update(.02f);
    CHECK(near(tc->box.dir.z, -.8f, .00001f) && mainCamera->azimuth == held);
    mainCamera->physics.matrix.m[0][2] = 0.8f;
    hud->state = &fsw::game::CHUDTeamTargetingState::s_Instance;
    tc->kind = 0;
    mainCamera->physics.matrix.m[0][2] = -0.8f;
    tc->Update(.02f);
    CHECK(near(tc->box.dir.z, -.8f, .00001f));
    hud->state = &fsw::game::CHUDGrenadeState::s_Instance;
    tc->active = false;
    tc->kind = 0;
    hud->flags |= 0x2000;
    CHECK(kbm::PointerState());
    hud->flags &= ~0x2000u;
    hud->state = &fsw::game::CHUDMoveCursorState::s_Instance;
    for (int width : {640, 5120}) {
        kbm::PlayerInput q;
        fsw::input::KbmState k;
        fsw::input::PadState pad;
        k.hasMousePosition = true;
        auto b = kbm::Bindings::Defaults();
        kbm::MapToPad(q, b, k, width, 480, pad);
        k.mouseX += 100;
        k.mouseY -= 40;
        kbm::MapToPad(q, b, k, width, 480, pad);
        CHECK(q.pointerX == (width / 2 + 108) * 16384 / width);
        CHECK(q.pointerY == (240 - 43) * 16384 / 480);
        b.cursorSensitivity = 0;
        k.mouseX -= 100;
        kbm::MapToPad(q, b, k, width, 480, pad);
        CHECK(q.pointerX == (width / 2 + 75) * 16384 / width);
    }
    // FACING turns the team in team view (R3) and sets the facing at the destination with the cursor open (L3)
    for (const bool cursor : {false, true}) {
        hud->state = &fsw::game::CHUDInactiveState::s_Instance;
        if (cursor) hud->state = &fsw::game::CHUDMoveCursorState::s_Instance;
        kbm::PlayerInput q;
        fsw::input::KbmState k;
        fsw::input::PadState pad;
        kbm::MapToPad(q, kbm::Bindings::Defaults(), k, 640, 480, pad);
        k.setKey(kbm::KeyFromName("F"), true);
        kbm::MapToPad(q, kbm::Bindings::Defaults(), k, 640, 480, pad);
        CHECK(pad.buttons == (cursor ? fsw::input::kL3 : fsw::input::kR3));
    }
    hud->state = saved;
    mission->state = before;
    mission->flags = beforeFlags;
    kbm::SetMissionHud(false);
}

// a real KeyMap.txt (FSW.dll's parser FUN_10321730: ';' comments, "COMMAND key key ..." by whitespace)
static int testKeyMapFile(const char* path) {
    std::ifstream in(path);
    if (!in) {
        std::fprintf(stderr, "cannot read %s\n", path);
        return 77;
    }
    kbm::Bindings b;
    std::string line;
    int lines = 0;
    while (std::getline(in, line)) {
        std::istringstream ls(line);
        std::string cmd;
        if (!(ls >> cmd) || cmd[0] == ';') continue;
        const int c = kbm::CommandFromName(cmd);
        CHECK(c >= 0);
        if (c < 0) continue;
        std::string key;
        int slot = 0;
        while (ls >> key && slot < kbm::kSlots) {
            const int k = kbm::KeyFromName(key);
            CHECK(k != kbm::kNoKey);
            b.keys[size_t(c)][size_t(slot++)] = k;
        }
        ++lines;
    }
    CHECK(lines == kbm::kSoldierView);
    b.keys[kbm::kSoldierView] = kbm::Bindings::Defaults().keys[kbm::kSoldierView];
    CHECK(b == kbm::Bindings::Defaults());
    return 0;
}

// Options > Controls > Controller: the button map (a swap keeps a permutation), its fsw.ini lines
static void testButtonMap() {
    using fsw::input::ButtonMap;
    namespace in = fsw::input;
    ButtonMap m;
    CHECK(m.identity());
    CHECK(m.apply(in::kCross | in::kUp) == (in::kCross | in::kUp));
    CHECK(m.bind(0, in::kCircle) == 1);  // Action <- Circle: Cancel takes Cross
    CHECK(m.source[0] == in::kCircle && m.source[1] == in::kCross && !m.identity());
    CHECK(m.apply(in::kCircle) == in::kCross && m.apply(in::kCross) == in::kCircle);
    CHECK(m.apply(in::kLeft) == in::kLeft);  // the D-pad stays
    CHECK(m.bind(0, in::kCircle) == -1);
    fsw::ini::Document doc;
    kbm::WriteButtonMap(m, doc);
    const fsw::ini::Document back = fsw::ini::parse(fsw::ini::serialize(doc, "test"));
    CHECK(kbm::ReadButtonMap(back) == m);
    CHECK(back.find("pad", "cross") && *back.find("pad", "cross") == "circle");
    CHECK(kbm::ReadButtonMap(fsw::ini::parse("")).identity());
    // not a permutation (two rows from one button): the default
    CHECK(kbm::ReadButtonMap(fsw::ini::parse("[pad]\ncross = circle\n")).identity());
    // split screen: player 2's map in [pad2], apart from player 1's
    ButtonMap two;
    two.bind(4, in::kR1);  // L1 <- R1
    kbm::WriteButtonMap(two, doc, 1);
    const fsw::ini::Document both = fsw::ini::parse(fsw::ini::serialize(doc, "test"));
    CHECK(kbm::ReadButtonMap(both, 0) == m && kbm::ReadButtonMap(both, 1) == two);
    CHECK(both.find("pad2", "l1") && *both.find("pad2", "l1") == "r1");
    CHECK(kbm::ReadButtonMap(back, 1).identity());
}

int main(int argc, char** argv) {
    if (argc >= 2 && !std::strcmp(argv[1], "--keymap")) {
        // the file named, else FSW_TEST_KEYMAP (a copy of the PC version's KeyMap.txt), else skipped
        const char* path = argc >= 3 ? argv[2] : std::getenv("FSW_TEST_KEYMAP");
        if (!path || !*path) {
            std::printf("pcoptions_tests --keymap: no KeyMap.txt (FSW_TEST_KEYMAP): skipped\n");
            return 77;
        }
        const int r = testKeyMapFile(path);
        if (r) return r;
    } else {
        testDefaults();
        testRebind();
        testIni();
    testPortKeys();
    testSettingsFile();
#ifndef _WIN32
    testUnreadSettingsFile(fsw::tests::Unread::LOOK);
    testUnreadSettingsFile(fsw::tests::Unread::READ);
#endif
        testPad();
        testPointerDirection();
        testEdgeScroll();
        testButtonMap();
    }
    std::printf("pcoptions_tests: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
