#pragma once
// The news ticker of the online pages (the first game's: fsw/ui/news_ticker.h): the server's message, below it in red
// the restart it announced and the release that is wanted from then on. The original has nothing like it.
#include <string>

namespace fswth::news_ticker {

void Render();  // over the shell's online pages, nothing elsewhere
bool IsShown();

// "Version 0.5.1 is out. Update within 47 minutes to keep playing online."; empty: nothing to say
std::u16string UpdateLine();
// Why the server refused this version: both versions, and where the new one comes from
std::u16string UpdateRequired(char16_t between = u'\n');

}  // namespace fswth::news_ticker
