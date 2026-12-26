#pragma once
// The system's own screen keyboard over a text field: Android's, and Steam's on a Steam Deck (SDL opens it). Shared by
// the runtime (pad.h setTyping) and the launcher on Android.
#include <cstdint>

namespace fsw::keyboard {

// Name: letters and digits as typed, no suggestions. Password: also nothing learnt from it.
enum class Kind { Text, Name, Password };

struct Field {
    Kind kind = Kind::Text;
    int x = 0, y = 0, w = 0, h = 0;  // the text line in window coordinates: kept in sight above the keyboard
    uint32_t asked = 0;              // counts the player's taps on that line: each opens the keyboard again
};

bool supported();
void show(const Field& field);  // also for the next field while it is open
bool shown();                   // false once the player put it away
void hide();
// Text events without a screen keyboard (a keyboard that is plugged in).
void textOnly();

}  // namespace fsw::keyboard
