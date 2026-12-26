#pragma once
// The lessons and hints come from the install, and every copy names the controls after its own machine: the Xbox's
// thumbsticks and triggers, the PlayStation's directional buttons, the PC's keys. These rules change what a sentence calls a
// control into the buttons of the device the player holds (runtime/prompts.h); the rest of it stays the install's.
//
// Two steps: every copy's names become the same marks, then the marks what the device has. th_text_rules_tests goes through
// an install's texts and names those that no rule knows.
#include <string>
#include <string_view>

#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth::text_rules {

// What the player holds. A touch screen has buttons as a controller has, and a finger that points as a mouse does
enum Device { CONTROLLER, KEYBOARD, TOUCH, DEVICES };

// A lesson's or hint's text of the install, UTF-8. The result has the buttons as the port's tables do: "{A}", "{confirm}"
std::string Change(CRC key, std::string_view text, TLanguage language, Device device);
// The first step alone
std::string Marks(CRC key, std::string_view text, TLanguage language);
// A subtitle of a battle drill's film
std::string ChangeFilm(std::string_view text, TLanguage language, bool bKeyboard);
// A menu's text: only the few whose key is another than the button's own
std::string ChangeMenu(CRC key, std::string_view text, bool bKeyboard);

}  // namespace fswth::text_rules
