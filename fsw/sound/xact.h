#pragma once
#include "audio/xact_program.h"
#include "mmi/audio.h"
#include <array>
#include <list>
#include <memory>
#include <span>
#include <vector>

namespace fsw::xact {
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
