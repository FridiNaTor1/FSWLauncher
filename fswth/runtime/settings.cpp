#include "fswth/runtime/settings.h"

#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/input/InputSysBindings.h"
#include "fswth/input/InputSysMouse.h"
#include "fswth/input/InputSysTouch.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroTypes.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/picture.h"
#include "fswth/runtime/prompts.h"
#include "fswth/runtime/split_screen.h"
#include "fswth/runtime/touch_buttons.h"
#include "fswth/runtime/xhv.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "network/way.h"
#include "platform/display_modes.h"
#include "platform/fs_util.h"
#include "platform/key_names.h"
#include "platform/settings_ini.h"

namespace fswth::settings {

static std::filesystem::path g_File;
static fsw::ini::Unread g_Unread;
// (without a file, for tests and routes: the original's logos, whose frames they count)
static Display g_Display = {.startFilm = fsw::StartFilm::Original};

constexpr struct { const char *code; TLanguage language; } LANGUAGES[] = {
        {"ENG", LANGUAGE_ENGLISH}, {"GER", LANGUAGE_GERMAN}, {"FRE", LANGUAGE_FRENCH}, {"ITA", LANGUAGE_ITALIAN}};

constexpr const char *HUD_SHAPES[] = {"4:3", "16:9", "16:10", "screen"};

constexpr char HEADER[] = "Full Spectrum Warrior: Ten Hammers settings, read by the game (fswth --settings).\n"
                          "width/height 0: desktop size; window_mode: windowed/borderless/fullscreen; monitor: 0 is the first.\n"
                          "fps_limit: 0 is the display's rate, without vsync no limit; the game's speed never changes with it.\n"
                          "language: ENG, GER, FRE or ITA.\n"
                          "split_screen: two_windows auto, beside or above; row 1: three or four beside each other on displays of 32:9 and\n"
                          "wider; wide 1: the first of three players has the free quarter too.\n"
                          "player2_controls to player4_controls: camera up/down and left/right the other way round, vibration, A or B\n"
                          "for the teams (0 or 1 each), speed of the camera, dead zone.\n"
                          "voice: talking to the other players, 0 off, 1 open microphone, 2 while voice_key is held.\n"
                          "aspect_ratio: the picture's shape, 0: the display's, 1: 4:3, 2: 16:9, 3: 16:10, 4: 21:9, 5: 32:9.\n"
                          "hud_aspect: 4:3, 16:9, 16:10 or screen: how far apart the HUD's parts are; field_of_view: 80..105 degrees, the original's is 80.\n"
                          "anti_aliasing: 0, 2, 4 or 8 samples; anisotropy: 1 (the original's) to 16; render_scale: 25..100 per cent of the resolution;\n"
                          "fsr: 1 draws 67 per cent and makes it larger with FSR 1; dynamic_resolution: 1 keeps target_fps, not below minimum_scale.\n"
                          "shadows: high or off; bloom, specular: 0 leaves out the glow of bright places and the shine of surfaces.\n"
                          "start_film: what comes before the title: new, original (the installed copy's logos) or off.\n"
                          "look_speed: the camera with the stick, 25..300 per cent; camera_sensitivity: the mouse, 0..254; mouse_invert_y: 0 or 1, -1 is as the controller's.\n"
                          "dead_zone: how far a stick has to go before it counts, 10..75 per cent, the original's is 50.\n"
                          "button_prompts: auto: the buttons of the device in use; xbox, playstation, nintendo or steamdeck: always these.\n"
                          "[controls] also has the keys of the missions, two for each command; [pad] to [pad4] which button of a\n"
                          "player's controller does another one's work (cross = circle).";

static int Number(const fsw::ini::Document &doc, const char *key, int value, int low, int high,
        const char *section = "display") {
    const std::string *text = doc.find(section, key);
    if (!text)
        return value;
    char *end = nullptr;
    const long number = std::strtol(text->c_str(), &end, 10);
    return end == text->c_str() || number < low || number > high ? value : static_cast<int>(number);
}

// What a player chose on the page CONTROLLER OPTIONS. The first one's switches are in the profile, as the original's.
static std::string ControlsKey(int player) {
    return "player" + std::to_string(player + 1) + "_controls";
}

static std::string PadSection(int player) {
    return player ? "pad" + std::to_string(player + 1) : "pad";
}

static void ReadControls(const fsw::ini::Document &doc, int player) {
    const local_players::Scope turn(player);
    prompts::GetButtonMap(player) = fsw::keys::readButtonMap(doc, PadSection(player));
    CUIControllerSettings &settings = CUIControllerSettings::Get();
    if (!player) {
        settings._lookSpeed = Number(doc, "look_speed", 100, 25, 300, "controls");
        settings._deadZone = Number(doc, "dead_zone", 50, 10, 75, "controls");
        touch_buttons::Load(doc);
        return;
    }
    const std::string *text = doc.find("split_screen", ControlsKey(player));
    int tilt, pan, rumble, toggle, speed, dead = 50;
    if (!text || std::sscanf(text->c_str(), "%d %d %d %d %d %d", &tilt, &pan, &rumble, &toggle, &speed, &dead) < 5)
        return;
    settings._controllerOptions._bInvertCameraVertical = tilt != 0;
    settings._controllerOptions._bInvertCameraHorizontal = pan != 0;
    settings._controllerOptions._bRumble = rumble != 0;
    settings._controllerOptions._bToggleAB = toggle != 0;
    settings._lookSpeed = std::clamp(speed, 25, 300);
    settings._deadZone = std::clamp(dead, 10, 75);
}

static void WriteControls(fsw::ini::Document &doc, int player) {
    const local_players::Scope turn(player);
    const CUIControllerSettings &settings = CUIControllerSettings::Get();
    const CControllerOptions &options = settings._controllerOptions;
    fsw::keys::writeButtonMap(prompts::GetButtonMap(player), doc, PadSection(player));
    if (!player) {
        doc.set("controls", "look_speed", std::to_string(settings._lookSpeed));
        doc.set("controls", "dead_zone", std::to_string(settings._deadZone));
        touch_buttons::Save(doc);
        return;
    }
    std::string text;
    for (const bool value : {options._bInvertCameraVertical, options._bInvertCameraHorizontal, options._bRumble, options._bToggleAB})
        text += value ? "1 " : "0 ";
    doc.set("split_screen", ControlsKey(player), text + std::to_string(settings._lookSpeed) + ' ' + std::to_string(settings._deadZone));
}

Display Standard() {
    Display display;
    display.fps = fsw::display::defaultCap;
    SDL_DisplayMode screen{};
    if (SDL_WasInit(SDL_INIT_VIDEO) && SDL_GetDesktopDisplayMode(0, &screen) == 0)
        if (const int most = fsw::display::defaultHeight(std::min(screen.w, screen.h)))
            for (const int scale : {50, 60, 67, 75, 80, 90})  // of those the page has
                if (std::min(screen.w, screen.h) * scale <= most * 100)
                    display.picture.scale = scale;
    return display;
}

// The file of a new install
static fsw::ini::Document First(const Display &standard) {
    fsw::ini::Document doc;
    doc.set("display", "width", "0");
    doc.set("display", "height", "0");
    doc.set("display", "window_mode", fsw::window::modeName(standard.mode));
    doc.set("display", "monitor", "0");
    doc.set("display", "vsync", "1");
    doc.set("display", "fps_limit", std::to_string(standard.fps));
    doc.set("display", "smooth_motion", "1");
    doc.set("display", "sharp_fonts", "1");
    doc.set("controls", "camera_sensitivity", "192");
    doc.set("controls", "mouse_invert_y", "-1");
    return doc;
}

static Display Read(const fsw::ini::Document &doc) {
    Display display = Standard();
    display.width = Number(doc, "width", 0, 0, 16384);
    display.height = Number(doc, "height", 0, 0, 16384);
    if (!display.width || !display.height)
        display.width = display.height = 0;
    if (const std::string *mode = doc.find("display", "window_mode"))
        display.mode = fsw::window::modeFromString(*mode, display.mode);
    display.monitor = Number(doc, "monitor", 0, 0, 64);
    display.aspect = Number(doc, "aspect_ratio", 0, 0, static_cast<int>(std::size(fsw::display::ratios)) - 1);
    display.vsync = Number(doc, "vsync", 1, 0, 1) == 1;
    display.fps = Number(doc, "fps_limit", display.fps, 0, 1000);
    display.smooth = Number(doc, "smooth_motion", 1, 0, 1) == 1;
    if (const std::string *shape = doc.find("graphics", "hud_aspect"))
        for (size_t i = 0; i < std::size(HUD_SHAPES); i++)
            if (*shape == HUD_SHAPES[i])
                display.hudShape = static_cast<HUDShape>(i);
    for (const picture::Switch &one : picture::SWITCHES)
        if (const std::string *value = doc.find("picture", one.name))
            picture::Turn(one, *value != "0");
    display.fieldOfView = Number(doc, "field_of_view", kOriginalFieldOfView, kOriginalFieldOfView, kWidestFieldOfView, "graphics");
    display.sharpFonts = Number(doc, "sharp_fonts", 1, 0, 1) == 1;
    const int samples = Number(doc, "anti_aliasing", 0, 0, 16);
    display.picture.samples = samples >= 8 ? 8 : samples >= 4 ? 4 : samples >= 2 ? 2 : 1;
    display.picture.anisotropy = Number(doc, "anisotropy", 1, 1, 16);
    display.picture.scale = Number(doc, "render_scale", display.picture.scale, 25, 100);
    display.picture.fsr = Number(doc, "fsr", 0, 0, 1) == 1;
    display.picture.minimumScale = Number(doc, "minimum_scale", display.picture.minimumScale, 50, 100);
    display.dynamic = Number(doc, "dynamic_resolution", 0, 0, 1) == 1;
    display.targetFps = Number(doc, "target_fps", display.targetFps, 20, 240);
    display.details.bloom = Number(doc, "bloom", 1, 0, 1, "graphics") == 1;
    display.details.specular = Number(doc, "specular", 1, 0, 1, "graphics") == 1;
    if (const std::string *film = doc.find("extras", "start_film"))
        display.startFilm = fsw::StartFilmFrom(*film);
    const std::string *shadows = doc.find("graphics", "shadows");
    display.details.shadows = !shadows || *shadows != "off";
    if (const std::string *code = doc.find("game", "language"))
        for (const auto &row : LANGUAGES)
            if (*code == row.code)
                display.language = row.language;
    split_screen::Options split;
    if (const std::string *pair = doc.find("split_screen", "two_windows"))
        split.pair = *pair == "beside" ? split_screen::Pair::SIDE_BY_SIDE : *pair == "above" ? split_screen::Pair::ABOVE
                                                                                            : split_screen::Pair::AUTOMATIC;
    split.row = Number(doc, "row", 0, 0, 1, "split_screen") == 1;
    split.wide = Number(doc, "wide", 1, 0, 1, "split_screen") == 1;
    split_screen::SetOptions(split);
    for (int player = 0; player < local_players::kMax; player++)
        ReadControls(doc, player);
    voice_chat::SetMode(static_cast<voice_chat::Mode>(Number(doc, "voice", 0, 0, 2, "audio")));
    if (const std::string *key = doc.find("audio", "voice_key"); key && !key->empty())
        voice_chat::SetTalkKey(*key);
    mission_mouse::g_Settings.camera = Number(doc, "camera_sensitivity", 192, 0, 254, "controls");
    mission_mouse::g_Settings.invertY = Number(doc, "mouse_invert_y", -1, -1, 1, "controls");
    bindings::Read(doc);
    fsw::warriorspy::pingRouters = Number(doc, "ping_routers", fsw::warriorspy::pingRouters, 0, 1, "warriorspy") == 1;
    const std::string *style = doc.find("input", "button_prompts");
    prompts::SetStyle(style ? *style : "auto");
    mission_touch::g_bHints = Number(doc, "touch_hints", 1, 0, 1, "extras") == 1;
    return display;
}

static void UsePicture() {
    CUIFont::SetSharp(g_Display.sharpFonts);
    static constexpr float RATIOS[] = {4.0f / 3.0f, 16.0f / 9.0f, 16.0f / 10.0f, 0.0f};
    HUDUtil::SetShape(RATIOS[static_cast<size_t>(g_Display.hudShape)]);
    const auto across = [](int degrees) { return std::tan(static_cast<float>(degrees) * 0.5f * DEG2RAD); };
    ZeroCamera::SetWider(across(g_Display.fieldOfView) / across(kOriginalFieldOfView));
    g_Display.picture.targetFps = g_Display.dynamic ? g_Display.targetFps : 0;
    display::SetPicture(g_Display.picture);
    CSceneManager::_Details = g_Display.details;
}

const Display &Current() {
    return g_Display;
}

void Change(const Display &display) {
    g_Display = display;
    UsePicture();
}

static void Fill(fsw::ini::Document &doc) {
    doc.set("display", "width", std::to_string(g_Display.width));
    doc.set("display", "height", std::to_string(g_Display.height));
    doc.set("display", "window_mode", fsw::window::modeName(g_Display.mode));
    doc.set("display", "aspect_ratio", std::to_string(g_Display.aspect));
    doc.set("display", "vsync", g_Display.vsync ? "1" : "0");
    doc.set("display", "fps_limit", std::to_string(g_Display.fps));
    doc.set("display", "smooth_motion", g_Display.smooth ? "1" : "0");
    doc.set("graphics", "hud_aspect", HUD_SHAPES[static_cast<size_t>(g_Display.hudShape)]);
    doc.set("graphics", "field_of_view", std::to_string(g_Display.fieldOfView));
    doc.set("display", "sharp_fonts", g_Display.sharpFonts ? "1" : "0");
    const display::Picture &picture = g_Display.picture;
    doc.set("display", "anti_aliasing", std::to_string(picture.samples > 1 ? picture.samples : 0));
    doc.set("display", "anisotropy", std::to_string(picture.anisotropy));
    doc.set("display", "render_scale", std::to_string(picture.scale));
    doc.set("display", "fsr", picture.fsr ? "1" : "0");
    doc.set("display", "minimum_scale", std::to_string(picture.minimumScale));
    doc.set("display", "dynamic_resolution", g_Display.dynamic ? "1" : "0");
    doc.set("display", "target_fps", std::to_string(g_Display.targetFps));
    doc.set("graphics", "shadows", g_Display.details.shadows ? "high" : "off");
    doc.set("graphics", "bloom", g_Display.details.bloom ? "1" : "0");
    doc.set("graphics", "specular", g_Display.details.specular ? "1" : "0");
    doc.set("extras", "start_film", fsw::StartFilmName(g_Display.startFilm));
    const split_screen::Options &split = split_screen::GetOptions();
    doc.set("split_screen", "two_windows", split.pair == split_screen::Pair::SIDE_BY_SIDE ? "beside" :
            split.pair == split_screen::Pair::ABOVE ? "above" : "auto");
    doc.set("split_screen", "row", split.row ? "1" : "0");
    doc.set("split_screen", "wide", split.wide ? "1" : "0");
    for (int player = 0; player < local_players::kMax; player++)
        WriteControls(doc, player);
    bindings::Write(doc);
    doc.set("input", "button_prompts", prompts::GetStyle());
    doc.set("extras", "touch_hints", mission_touch::g_bHints ? "1" : "0");
    doc.set("controls", "camera_sensitivity", std::to_string(mission_mouse::g_Settings.camera));
    doc.set("controls", "mouse_invert_y", std::to_string(mission_mouse::g_Settings.invertY));
    doc.set("audio", "voice", std::to_string(static_cast<int>(voice_chat::GetMode())));
    doc.set("audio", "voice_key", voice_chat::GetTalkKey());
    for (const auto &row : LANGUAGES)
        if (g_Display.language == row.language)
            doc.set("game", "language", row.code);
}

Display Load(const std::filesystem::path &file) {
    g_File = file;
    g_Unread.reset();
    std::string text;
    const fsw::FileRead read = fsw::readWholeFile(file, text);
    g_Display = read == fsw::FileRead::Whole ? Read(fsw::ini::parse(text)) : Standard();
    UsePicture();
    if (read == fsw::FileRead::Missing && !fsw::ini::writeFileAtomic(file, fsw::ini::serialize(First(g_Display), HEADER)))
        std::fprintf(stderr, "can't write %s\n", fsw::pathToUtf8(file).c_str());
    if (read == fsw::FileRead::Failed) {
        std::fprintf(stderr, "can't read %s: the standard settings\n", fsw::pathToUtf8(file).c_str());
        Fill(g_Unread.emplace());
    }
    return g_Display;
}

bool Save() {
    if (g_File.empty() || fsw::ini::save(g_File, g_Unread, Fill, HEADER))
        return true;
    std::fprintf(stderr, "can't write %s\n", fsw::pathToUtf8(g_File).c_str());
    return false;
}

std::filesystem::path DefaultFile() {
    return fsw::userConfigDir("FSWLauncher") / "fswth.ini";
}

std::filesystem::path DefaultUserFolder() {
    return fsw::userDataDir("FSWLauncher") / "saves_th";
}

}  // namespace fswth::settings
