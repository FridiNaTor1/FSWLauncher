// The debug menu's place on the PS Vita: no window over the picture there, only the commands (debug_commands.h), of a
// file or from the program.
#include <vector>

#include "fswth/runtime/debug_commands.h"
#include "fswth/runtime/debug_menu.h"

namespace fswth::debug_menu {

static std::vector<std::string> g_Posted;

bool Init(const Options &options) {
    return options.commands.empty() || debug_commands::ReadFile(options.commands);
}

void Shutdown() {}

bool IsOpen() {
    return false;
}

void SetOpen(bool) {}

bool HandleEvent(const SDL_Event &) {
    return false;
}

void TakeInput(fsw::input::InputFrame &) {}

void Post(const std::string &line) {
    g_Posted.push_back(line);
}

void BeginStep() {
    debug_commands::CheckSwitches();
    std::vector<std::string> lines;
    lines.swap(g_Posted);
    for (const std::string &line : lines)
        debug_commands::Run(line);
    debug_commands::RunFile(debug_commands::Run);
}

void LeaveMission() {}

void Render(ZeroCamera *) {}

ImDrawData *Build(int, int) {
    return nullptr;
}

}  // namespace fswth::debug_menu
