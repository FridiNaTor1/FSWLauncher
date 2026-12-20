#pragma once

#include <array>

namespace fsw::game {
class CAISoldier;
class CAITeam;

// Bits 0..3 follow the original roster, from rifleman through leader.
// Promotions change command rank without changing these bindings.
struct SquadSettings {
    std::array<int, 3> excluded{};
    bool Included(int team, int rank) const {
        return team >= 1 && team <= 3 && rank >= 1 && rank <= 4 && !(excluded[team - 1] & (1 << (rank - 1)));
    }
    void Include(int team, int rank, bool on) {
        if (team < 1 || team > 3 || rank < 1 || rank > 4) return;
        auto& bits = excluded[team - 1];
        if (on) bits &= ~(1 << (rank - 1));
        else bits |= 1 << (rank - 1);
    }
};

inline SquadSettings squadSettings;
const CAISoldier* RosterMember(int team, int rank);
bool RemovedFromRoster(const CAISoldier* member);
bool RosterModified(int team);

}  // namespace fsw::game
