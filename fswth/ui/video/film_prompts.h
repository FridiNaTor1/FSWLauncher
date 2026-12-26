#pragma once
// The buttons that go with the battle drills' films. The Xbox's and the PS2's films have the pictures of their own controller
// in a strip at the bottom, the PC's have none. The port draws the ones of the device in use, on every copy at the same times;
// only the PS2's nineteenth drill is cut in another way.
#include <string_view>
#include <vector>

namespace fswth::film_prompts {

struct Prompt {
    char16_t button;    // as in the texts: the console's (runtime/prompts.h); '<' the left stick
    char direction;     // of the stick: 'u', 'd', 'l', 'r', '*' any; 0 for a button
    bool held;
    float alpha;        // they come and go in a third of a second
    int place, places;  // which of how many in the end, from the left
};

// The film's name with or without its folder and ending
int FindDrill(std::string_view film);  // 1 .. 19, 0: no drill
std::vector<Prompt> Get(int drill, float seconds, bool ps2 = false);
// The command (input/InputSysBindings.h) whose key does all that the buttons do, null: there is none
const char *GetKey(int drill, float seconds, bool ps2 = false);
// 0 .. 1: the plate behind them. It is there before the film's own pictures come and until they are gone.
float GetAlpha(int drill, float seconds, bool ps2 = false);

}  // namespace fswth::film_prompts
