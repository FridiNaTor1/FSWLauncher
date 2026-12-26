#pragma once
// What the launcher's window needs from the system it runs on, and what it offers there. One implementation per kind of
// system: platform.cpp (computers) and android/launcher_platform.cpp. ChildProcess (core/process.h) starts the game.
#include <cstdint>
#include <optional>
#include <string>

namespace fsw::ui::platform {
#ifdef __ANDROID__
inline constexpr bool phone = true;
#else
inline constexpr bool phone = false;
#endif
// A phone has no folders to choose from (the system's picker gives one file), no windows, no second program beside the
// launcher, and nothing to prepare a Vita's files with.
inline constexpr bool folders = !phone, windows = !phone, tools = !phone, vita = !phone;
inline constexpr bool openXr = !phone;       // (the Quest has its own package)

struct Metrics {
    float density = 0;                                // pixels per dp; 0: a computer, sizes follow the window
    float fontScale = 1;                              // the system's text size setting
    float left = 0, top = 0, right = 0, bottom = 0;  // what a camera cutout covers
};
Metrics metrics();

// The system's file picker. picked() gives the choice once; a file the readers cannot seek in is copied first.
void pickFile();
struct Picked {
    std::string path, error;
};
std::optional<Picked> picked();
struct Copy {
    uint64_t done = 0, total = 0;
};
std::optional<Copy> copying();
void cancelCopy();
void dropCopy();                                  // that copy is not needed any more
std::string displayName(const std::string& path);  // a source as the player knows it

// The system's installer for a checked update of the launcher (update.h, Kind::AndroidPackage). installState(): empty
// before, "working", "permission" (the system must allow it first: openInstallSetting), "allowed" (now it does),
// "confirm" (the player answers the system), else why it did not work. A success ends this process.
void installUpdate(const std::string& file);
std::string installState();
void openInstallSetting();

void keepAwake(bool on);   // while a task runs
void background();         // Back on the first page: leaves the launcher
bool takeContextLost();    // the graphics were lost: load every texture again
bool touch();              // the pointer is a finger
}  // namespace fsw::ui::platform
