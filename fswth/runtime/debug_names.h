#pragma once
// Names for the debug menu and its console. The game itself only knows the CRC of a name; the way back is compiled out
// of the original. The level's pak still has the exporter's list of names, and its behaviours are text.
#include <string_view>

#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth::debug_names {

void Learn(std::string_view name);
// The names of a level; the pak is read again for them, once per level
void LearnLevel(const char *pPakFile);

// The name, "#0123abcd" when it is not known, "-" for no name. Stays valid.
const char *Text(CRC name);
const char *Text(CCore *pCore);
// What Text gave, or any name
CRC Value(const char *pText);

}  // namespace fswth::debug_names
