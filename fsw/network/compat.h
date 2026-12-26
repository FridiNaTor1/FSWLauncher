#pragma once
// Co-op between builds and platforms: the protocol version every co-op service checks (the LAN packets, the
// rooms' ",pv=" field, the load barrier's content tag) and the session tick rate the host announces there.
//
// The online simulation itself does not run at the VBlank rate: UpdateMultiplayer (0x197cf8) advances ZeroTime by
// a fixed 66 ms per step on both machines, paced by the wall clock (StepClock below), whatever their VBlank rate.
// The VBlank rate decides how often a machine polls input, menus and the turn queue and draws. A Vita in the
// session runs its missions at 30 Hz (it cannot hold 60), so the host announces 30 and every machine uses it for
// the session; without a Vita the host's own rate. Game speed is the same at every rate (StepClock).
#include <chrono>
#include <cstdint>

#include "platform/tick_rate.h"

namespace fsw::coop {
// 1: the first co-op builds; 2: the ragdoll rest poses (team order 32); 3: the session tick rate in the load
// barrier (guest's Loaded / host's Start, offset 20) and ",pv=" in the rooms; 4: enemies walk through the cells a
// script blocks against the teams (Pathfind).
inline constexpr uint32_t protocolVersion = 4;

// The VBlank rate a machine needs for an online mission: the Vita 30, other platforms none (0: their own rate).
constexpr int NeededTickRate(bool vita) { return vita ? minTickRate : 0; }
inline int PlatformTickRate() {
#ifdef __vita__
    return NeededTickRate(true);
#else
    return NeededTickRate(false);
#endif
}

// The rate the host announces: the lowest rate a machine needs, else the host's own. 0 = no valid rate (the
// guest refuses the session).
constexpr int SessionTickRate(int hostOwn, int hostNeeds, int guestNeeds) {
    int rate = 0;
    for (int need : {hostNeeds, guestNeeds})
        if (need && validTickRate(unsigned(need)) && (!rate || need < rate)) rate = need;
    if (!rate && hostOwn > 0 && validTickRate(unsigned(hostOwn))) rate = hostOwn;
    return rate;
}

// UpdateMultiplayer 0x197cf8: one 66 ms simulation step whenever the wall clock reaches the next step time. A
// machine that polls at 30, 50 or 60 Hz takes the step on its first poll at or after that time and keeps the
// schedule (lateness under one step is carried, not dropped), so 66 ms of game time pass per 66 ms of real time
// at every rate; only a machine more than a whole step behind (a load, a stall) starts the schedule again.
class StepClock {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr std::chrono::milliseconds step{66};
    bool due(Clock::time_point now) const { return now >= next; }
    void advance(Clock::time_point now) {
        if (now - next >= step) next = now;
        next += step;
    }
    void reset() { next = {}; }
private:
    Clock::time_point next{};
};
}
