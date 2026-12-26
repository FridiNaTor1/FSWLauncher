#pragma once

#include <chrono>
#include <cstdlib>
#ifndef __vita__
#include "platform/stand_still.h"
#endif

// Optional main-thread wall times. Child scopes are charged to their own
// column only. The presentation thread drains its counters once per submit.
namespace fsw::profile {
#ifdef __vita__
// The Vita also measures the outer Tick for its five-second report.
// Only the overlay and development traces need the nested scopes.
inline thread_local double tickMs = 0;
inline bool enabled = false;
#else
inline const bool enabled = std::getenv("FSW_PROFILE") != nullptr;
#endif
enum Stage {
    Tick, Script, Decisions, Soldier, List, Poses, Cull, Lighting, Shadows, Particles, Audio, Video,
#ifndef __vita__
    Pairs, Placing,  // a picture between two ticks: what is new since the last tick, and where everything is now
    Casting,         // the skins' shadow volumes in each picture
#endif
    Count
};
#ifndef __vita__
inline constexpr const char* stageNames[Count] = {"tick", "script", "decisions", "soldier", "list", "poses", "cull", "lighting",
                                                  "shadows", "particles", "audio", "video", "pairs", "placing", "casting"};
#endif
// FSW_PROFILE=instructions (platform/instruction_counter.h): what this thread has executed so far, in millions, instead
// of a clock. Unlike the time it is the same on a computer that has other things to do.
inline double (*counter)() = nullptr;
inline thread_local double ms[Count]{};
inline int missionTick = -1;  // whose list is shown now, for two runs to be compared tick by tick
class Scope {
    static double now() {
        if (counter) return counter();
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    static inline thread_local Scope* current = nullptr;
    Scope* parent = nullptr;
    double start = 0;
    Stage stage;

public:
    explicit Scope(Stage s) : stage(s) {
#ifdef __vita__
        if (s != Tick && !enabled) { stage = Count; return; }
#else
        if (!enabled) return;
#endif
        parent = current;
        current = this;
#ifndef __vita__
        standstill::at(stageNames[stage], parent ? stageNames[parent->stage] : nullptr);
#endif
        start = now();
    }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
    ~Scope() {
#ifdef __vita__
        if (stage == Count) return;
#else
        if (!enabled) return;
#endif
        const double elapsed = now() - start;
#ifdef __vita__
        if (stage == Tick) tickMs += elapsed;
#endif
        ms[stage] += elapsed;
        if (parent) ms[parent->stage] -= elapsed;
        current = parent;
#ifndef __vita__
        standstill::at(parent ? stageNames[parent->stage] : "between the stages");
#endif
    }
};
}  // namespace fsw::profile
