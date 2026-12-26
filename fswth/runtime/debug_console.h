#pragma once
// The original's console (ZeroConsole) and tuner (CRealtimeTuner), which nothing in its build opens, for the debug menu:
// with the original's commands and all of ours, and with the menu's rule for what changes the game.
#include <string>

#include "fswth/fwd.h"

namespace fswth::debug_console {

// Makes the commands, once
void Setup();
bool Knows(const std::string &command);
// Runs a command of the console and gives what it wrote
std::string Run(const std::string &line);
// A key for the tuner: values only change where that is allowed
void Tune(InputKeyEvent &event);
// A mission ends: what the original's commands changed in it is as before
void Restore();

}  // namespace fswth::debug_console
