#pragma once
// The debug menu (F9, or both sticks pressed for a second): the original's lists and commands for its developers
// (CNavigationMenu) and more, in a window over the picture. Closed it does nothing: no hash, no picture and no input is
// another than without it. What the commands do is in debug_commands.h.
//
// --debug-commands FILE runs commands without the menu, one to a line: FRAME[-LAST[/EVERY]] COMMAND. The frame counts
// as in --input. What they say goes to the standard output. "menu ..." works the menu itself:
//   menu open|close, menu page NAME, menu key enter|back|up|down|page-up|page-down, menu select ROW,
//   menu original lists|console|tuner|off, menu type TEXT
#include <filesystem>
#include <string>

#include "fswth/fwd.h"

union SDL_Event;
struct ImDrawData;
namespace fsw::input {
struct InputFrame;
}

namespace fswth::debug_menu {

struct Options {
    bool open = false;
    std::filesystem::path commands;
};
bool Init(const Options &options);  // false: the file of the commands can't be read
void Shutdown();                    // before the display

bool IsOpen();
void SetOpen(bool bOpen);

// A window event; true: it belongs to the menu
bool HandleEvent(const SDL_Event &event);
// While the menu is open the input is its own and the game gets none
void TakeInput(fsw::input::InputFrame &input);

// At the start of a step, before the game: runs what was chosen in the menu since the last one, and the file
void BeginStep();
// The next command for the start of a step
void Post(const std::string &line);
// A mission ends: nothing of it may be kept
void LeaveMission();

// The original's own look of the menu, over everything
void Render(ZeroCamera *pCamera);
// The window; nullptr: closed
ImDrawData *Build(int width, int height);

}  // namespace fswth::debug_menu
