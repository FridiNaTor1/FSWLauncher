#pragma once
// What the game asked for and the level or the language does not have: ids without a text, cues without a sound.
#include <cstdint>
#include <string>
#include <vector>

namespace fswth::missing {

enum Kind { TEXT, EMPTY_TEXT, CUE, WAVE_BANK };

void Note(Kind kind, uint32_t id);
std::vector<std::string> List();  // "no text for 0123abcd (3 times)", in the order they were first asked for

}  // namespace fswth::missing
