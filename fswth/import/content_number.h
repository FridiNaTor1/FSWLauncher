#pragma once
// A number for what the simulation reads of a level, by its content: machines that play together must have the same.
// The releases of the game (languages, consoles, packs that were converted) store and draw a level differently; that
// does not count. Left out: textures, geometry that is only drawn, lights, particles (but for smoke that stops sight), sounds, films, fonts, menus,
// texts and the camera's settings. The lengths of spoken lines are the host's in a session.
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "import/cinematic.h"
#include "import/wld.h"

namespace fswth::import {
// Rises when the edits that make every release the same (canonical.h) change: what was prepared before is made anew.
// When a level gets or loses objects by it, CLoadSaveManager::SAVE_VERSION rises too: old saves then number other things.
inline constexpr uint32_t kCanonicalVersion = 5;

struct ContentNumber {
    struct Part {
        std::string what;
        uint32_t number;
    };
    std::vector<Part> parts;  // to find out where two differ
    uint32_t total() const;
};
// `level`: the name of the level's world file. Appends the parts; false when something of the pak can't be read.
bool AddLevelContent(const WldPak& pak, std::string_view level, ContentNumber& out, std::string* error = nullptr);
bool AddCinematicContent(const CinematicFile& file, ContentNumber& out, std::string* error = nullptr);
}  // namespace fswth::import
