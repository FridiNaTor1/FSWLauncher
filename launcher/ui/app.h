#pragma once
#include <string>
#include <vector>

namespace fsw::ui {
// Opens the launcher window and runs it until it is closed. `args`: the command line's remaining arguments; the
// screenshot hook takes `--screenshot <png> [--page game|tenhammers|install|install-progress|install-packing|upgrade-live|upgrade-done|vita|settings|about]
// [--size WxH] [--device pad|keyboard|mouse] [--iso <image>]` and renders one frame offscreen (hidden window).
int runApp(const std::vector<std::string>& args);
}  // namespace fsw::ui
