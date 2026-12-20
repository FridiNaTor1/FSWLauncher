#pragma once
#include "mmi/audio.h"
#include <array>
#include <list>
#include <memory>
#include <span>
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

struct Envelope {
    int base = 0;
    Range curve;
    unsigned duration = 0, elapsed = 0;
    bool relative = false, active = false;
    int value() const;
};

struct Track {
    std::vector<Event> events;
    size_t next = 0, restart = 0;
    unsigned clock = 0, loopTime = 0, repeats = 0;
    Envelope volume, pitch;
    bool boost = false;
    std::array<int,6> sends{};
    struct Voice { MMI::AudioSample sample; int handle = -1; };
    std::list<Voice> voices; // MMI retains the sample address until key-on
    bool update(unsigned ms, std::array<float,2> gains);
    void stop();
};

struct Playback {
    std::vector<Track> tracks;
    // The game has already picked one wave per active track.
    struct Selection { unsigned track, wave; };
    void start(const Sound& sound, std::span<const Selection> selected);
    void startLocal(const Sound& sound);
    void pause(bool paused);
    ~Playback();
};
}  // namespace fsw::xact
