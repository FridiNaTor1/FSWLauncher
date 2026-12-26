#pragma once
// What an XACT sound bank asks for when a cue plays: sounds, their tracks and timed events. Plain data for the games'
// players; engine/import/xbox/xact.h reads it from the PC and Xbox versions' sound banks.
#include <array>
#include <memory>
#include <vector>

namespace fsw::xact {
struct Range {
    int low = 0, high = 0;
    int draw(int roll) const { return low + (high - low) * roll / 10000; }
};

// A bank remembers the previous selection across plays of the same list.
struct Choices {
    struct Entry { unsigned index, low, high; };
    std::vector<Entry> entries;
    unsigned mode = 0, previous = 0;
    bool pinned = false;
    int pick(unsigned roll, int parameter = -1);
};

struct Event {
    enum Kind { Play, PlayVariation, Stop, Pitch, Volume, Loop, Sends, Marker } kind = Play;
    unsigned time = 0, duration = 0, repeats = 0;
    bool relative = false, ramp = false;
    Range pitch, volume;
    std::shared_ptr<Choices> waves;
    std::array<int,6> sends{};
};
struct Sound {
    int volume = 0, pitch = 0;
    bool boost = false;
    std::vector<std::vector<Event>> tracks;
};
struct Cue {
    int variable = -1;
    Choices choices;
    std::vector<Sound> sounds;
};
}  // namespace fsw::xact
