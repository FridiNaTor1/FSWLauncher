#pragma once

#include <chrono>
#include <cstdlib>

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
enum Stage { Tick, Script, Decisions, Soldier, List, Poses, Cull, Lighting, Shadows, Particles, Audio, Video, Count };
inline thread_local double ms[Count]{};
class Scope {
    using Clock = std::chrono::steady_clock;
    static inline thread_local Scope* current = nullptr;
    Scope* parent = nullptr;
    Clock::time_point start;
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
        start = Clock::now();
    }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
    ~Scope() {
#ifdef __vita__
        if (stage == Count) return;
#else
        if (!enabled) return;
#endif
        double elapsed = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
#ifdef __vita__
        if (stage == Tick) tickMs += elapsed;
#endif
        ms[stage] += elapsed;
        if (parent) ms[parent->stage] -= elapsed;
        current = parent;
    }
};
}  // namespace fsw::profile
