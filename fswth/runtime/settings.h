#pragma once
// The port's own settings, fswth.ini (the launcher passes its path): the same sections and keys as the first game's.
#include <filesystem>

#include "engine/intro/start_film.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/utility/LocationStrings.h"
#include "fswth/runtime/display.h"
#include "platform/window.h"

namespace fswth::settings {

enum class HUDShape { Ratio4x3, Ratio16x9, Ratio16x10, Screen };
constexpr int kOriginalFieldOfView = 80, kWidestFieldOfView = 105;

struct Display {
    int width = 0, height = 0;  // 0: the monitor's
    fsw::window::Mode mode = fsw::window::Mode::Borderless;
    int monitor = 0;
    int aspect = 0;  // [display] aspect_ratio: which of engine/platform/display_modes.h `aspects`, the first game's key
    bool vsync = true;
    int fps = 0;         // [display] fps_limit: pictures a second, 0: the display's (vsync) or as many as can be
    bool smooth = true;  // [display] smooth_motion: pictures between the 30 steps a second
    HUDShape hudShape = HUDShape::Ratio4x3;  // [graphics] hud_aspect: 4:3, 16:9, 16:10 or screen
    int fieldOfView = kOriginalFieldOfView;  // [graphics] field_of_view: degrees across a 4:3 or 16:9 picture
    bool sharpFonts = true;  // [display] sharp_fonts: the letters drawn for the display's pixels
    // [display] anti_aliasing (0, 2, 4, 8), anisotropy, render_scale, fsr, dynamic_resolution, target_fps, minimum_scale:
    // keys and values of the first game. `picture.targetFps` is only filled for the display (Load and Change)
    display::Picture picture;
    bool dynamic = false;
    int targetFps = 50;
    CSceneManager::Details details;  // [graphics] shadows (high or off), bloom, specular
    fsw::StartFilm startFilm = fsw::StartFilm::New;  // [extras] start_film: new, original or off
    TLanguage language = LANGUAGE_NONE;  // [game] language, codes as in the first game's file; none: English
};

// Of a new install. A phone starts like the first game there: 60 pictures a second, at most 900 lines of the world
Display Standard();
// Reads the file, the mouse's part into mission_mouse::g_Settings; writes one with the values in force if there is none.
// One that can't be read now stays as it is: the values are those of a new install, and Save looks again.
Display Load(const std::filesystem::path &file);
// What is in force, for the DISPLAY page; Save writes it into the file that was read (none: nothing is written) and keeps
// what else stands there. False: it couldn't be written (port_menus::SaveSettings tells the player)
const Display &Current();
void Change(const Display &display);
bool Save();

std::filesystem::path DefaultFile();        // $XDG_CONFIG_HOME/FSWLauncher/fswth.ini
std::filesystem::path DefaultUserFolder();  // $XDG_DATA_HOME/FSWLauncher/saves_th

}  // namespace fswth::settings
