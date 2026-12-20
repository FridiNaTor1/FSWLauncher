#pragma once
#include <initializer_list>
#include "render/frame_layout.h"

namespace fsw::coop {

// UI team numbers are 1 Alpha, 2 Bravo and 3 Charlie. The network peer
// and the second local viewport use the same command and view context.
enum class Mode { Solo, Online, Split, Continuation, Replay };
enum class Player { One, Two };

enum class Controllers { TwoPads, Keyboard, Swapped };
// Split setup selects a second local control profile. Progress and audio
// still belong to the active campaign profile. -1 shares its controls.
inline int splitProfile = -1;
inline Controllers controllers = Controllers::TwoPads;
inline render::SplitLayout layout = render::SplitLayout::Automatic;
inline Mode mode = Mode::Solo;
inline thread_local Player current = Player::One;
// The player whose context this machine's own simulation runs in (scripts, the mission areas they register): the
// local player online, player one otherwise. Orders dispatched for the partner run in the partner's scope, but read
// the same mission areas on both machines.
inline Player machine = Player::One;

inline void Configure(Mode session, Player local = Player::One) {
    mode = session;
    current = (session == Mode::Online || session == Mode::Continuation) ? local : Player::One;
    machine = current;
}

class PlayerScope {
    Player previous = current;
public:
    explicit PlayerScope(Player player) { current = player; }
    ~PlayerScope() { current = previous; }
    PlayerScope(const PlayerScope&) = delete;
    PlayerScope& operator=(const PlayerScope&) = delete;
};

inline bool Split() { return mode == Mode::Split; }
// Two machines run one game in lockstep: a simulation decision must not read what only this machine has (its
// camera, its cursor), or the machines draw different random numbers and part (Co-op hash mismatch).
inline bool Lockstep() { return mode == Mode::Online; }
template<class F> void ForEachView(F visit) {
    if (!Split()) return visit();
    for (Player player : {Player::One, Player::Two}) {
        PlayerScope scope(player);
        visit();
    }
}

inline int Index() { return current == Player::Two ? 1 : 0; }
inline int DefaultTeam() { return Index() + 1; }
// Keep the local camera, HUD and input context even when a guest inherits Alpha.
inline bool ContinuingSolo() { return mode == Mode::Continuation; }
inline Player Owner(int team) {
    if (ContinuingSolo()) return current;
    return mode != Mode::Solo && team == 2 ? Player::Two : Player::One;
}
inline bool CanCommand(int team) {
    return team >= 1 && team <= 3 && Owner(team) == current;
}

}  // namespace fsw::coop
