#pragma once
#include <cstdint>
#include "platform/xr_magazine.h"

namespace fsw::game {
class CWeapon;
class CAISoldier;
namespace rifle {
// Seconds between two rounds of the player's own rifle that may hurt somebody; 0: each of them may. A squad's man has one for each of the rules' rounds
// (ROUND_TIME), however many he fires. Both players of a co-op game go by it, so it is no setting.
constexpr float kHurtsEvery=0;
// The same for one that fires as long as the trigger is held (900 rounds a minute): as many as the quickest finger has with the other.
constexpr float kBurstHurtsEvery=.2f;
void reset();
void sample(uint32_t word);
uint32_t take();
bool carried();  // the soldier whose eyes the player has holds one
bool enabled(bool points=false);  // and may fire it now (`points`: ... as soon as he ends pointing at a place)
bool locked();   // a lesson doesn't let anybody fire yet
void submit(uint32_t word);
bool receive(CAISoldier* actor, uint32_t word);
bool manualReload(const CWeapon& weapon);
// What the player's soldier has in his rifle
xr::Rounds rounds();
// The same shot from the soldier's eyes at what the player's own eye has on the line of his rifle
uint32_t aimed(uint32_t word, scene::Vec3 line);
// For the player's eyes: nobody of his own and no wall is in the way of that shot (else the order for it does nothing)
bool clear(uint32_t word);
// The rifle that a headset's player sees in his own hands, since the last picture (avatar.h): what comes out of it is seen there, and not at the one on the
// soldier's animated arms. Nothing else goes by it.
struct Shown {
    const CWeapon* weapon=nullptr;
    scene::Vec3 eye, muzzle, ahead, port, side;
    unsigned rounds=0;  // that it has fired so far
};
inline Shown shown;
}
}
