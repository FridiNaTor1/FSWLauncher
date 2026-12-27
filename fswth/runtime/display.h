#pragma once
// The window and the graphics device behind XBVideo, and what a finished frame does: it goes to the display and, when
// asked, into a file. The game's steps and the display's pictures have their own rates: a step is 33 ms of game time
// and comes 30 times a second, always; pictures come as often as the settings and the display allow, each one between
// the last two steps (engine/render/gpu_blend.h). Nothing of it reaches the game.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "platform/window.h"

namespace fswth::display {

// For tests: which steps have a picture (and those to be written). The mission has to stay the same.
struct Rate {
    std::uint32_t each = 1, shift = 0;  // 0: none
    bool uneven = false;                // each one, each third, none for a while, and so on

    // N, N:SHIFT, none or uneven
    bool Read(const char *text) {
        *this = {};
        uneven = !std::strcmp(text, "uneven");
        if (!std::strcmp(text, "none"))
            each = 0;
        else if (!uneven && (std::sscanf(text, "%u:%u", &each, &shift) < 1 || !each))
            return false;
        return true;
    }
    bool Has(std::uint32_t frame) const {
        if (!uneven)
            return each && (frame + shift) % each == 0;
        const std::uint32_t part = (frame / 16 + 1) * 2654435761u;
        return part >> 28 && (frame + (part >> 20)) % (1 + (part >> 28) / 2) == 0;
    }
};

struct Options {
    bool hidden = false;        // no window; without a picture to write nothing is drawn at all
    int width = 0, height = 0;  // 0: the display's, hidden 640 x 480
    fsw::window::Mode mode = fsw::window::Mode::Borderless;
    int monitor = 0;
    double shape = 0;           // SetShape
    bool vsync = true;
    int fps = 0;                // pictures a second at most; 0: the display's rate with vsync, else as many as can be
    bool smooth = true;         // pictures between the steps
    int subframes = 1;          // runs with frame::Options::step: so many pictures for a step; all are written
    std::filesystem::path screenshot;       // the pictures of these frames, NAME-<frame>.png
    std::vector<std::uint32_t> screenshotFrames;
    Rate pictures;
};
bool Init(const Options &options);
void Shutdown();
#ifdef __vita__
// The system's box over an empty screen until the player closes it: the game can't begin, or can't go on
void ShowBox(const char *text);
#endif

// Before the system may end the program without a word (a phone)
void EnterBackground();

// The next frame's picture, for tests (needs a `screenshot` in the options, else there is no device)
void TakePicture(const std::filesystem::path &file);

// A film that draws itself (ui/video/CStartFilm.h), for as long as it is set: its pictures are shown in place of the game's, also
// between the steps when nothing else is smooth
using FilmPicture = void (*)(float fraction, int width, int height);
void SetFilm(FilmPicture film);

// After the frame's commands are complete: outside of a step (loading) it is shown at once, in a step at its end. True:
// the display has another size now
bool Present();
// Around one step of the game. The end shows its pictures until the next step is due. When the steps are late, pictures
// are left out: the game keeps its speed.
void BeginStep();
void EndStep();
// False: the step that runs will be left out, so there is nothing to draw for it
bool HasPicture();
// Near the end of a step: the next one is due, and its picture may be finished in that one (MissionHandler::FinishPicture)
bool IsLate();
// For a picture of the step before: Present shows it at once, though a step runs
extern bool g_bAtOnce;
// Can be changed while the game runs
void SetRate(int fps, bool vsync, bool smooth);
void SetWindow(fsw::window::Mode mode, int width, int height);  // 0 0: the desktop's, a window 1280 x 720
// Width / height of the picture, 0: the window's. One of another shape stands in the middle, black beside it. TargetSize is
// the picture's size, and ToPicture tells where a place of the window (0..1) lies in it, below 0 or above 1 beside it
void SetShape(double shape);
void ToPicture(float &x, float &y);
void ToWindow(float &x, float &y);
void SetHiddenSize(int width, int height);  // for tests: of the pictures without a window
// How the world is drawn; from the next frame on
struct Picture {
    int samples = 1;              // of a pixel: anti-aliasing
    int anisotropy = 1;           // of textures, at least what the game says itself
    int scale = 100;              // per cent of the resolution
    bool fsr = false;             // made larger with FSR 1; draws 67 per cent
    int targetFps = 0, minimumScale = 60;  // dynamic resolution: the scale that keeps this rate, 0 off
    bool operator==(const Picture &) const = default;
};
void SetPicture(const Picture &picture);
int GetMaxSamples();
bool HasSamples();  // several of a pixel
int SceneScale();
bool SceneIsSharp();
// The sizes to choose from: 0 0, then those of a shape (engine/platform/display_modes.h aspects; 0: the display's own)
std::vector<std::pair<int, int>> GetSizes(int aspect = 0);

struct Count {
    std::uint64_t steps, pictures, empty;  // `empty`: steps that got no picture
    double lost;                           // seconds the game stood still: steps too late to be made good
};
const Count &GetCount();
void TargetSize(int &width, int &height);

}  // namespace fswth::display
