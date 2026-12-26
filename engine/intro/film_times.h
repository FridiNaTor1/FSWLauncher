#pragma once
// When things happen in the start-up film, in seconds. Each lies on a hit or a swell of the sound, which plays unchanged.
namespace fsw::intro {

inline constexpr float kStart = 0.18f;       // the first picture
inline constexpr float kFall = 5.74f;        // the signal falls into a line
inline constexpr float kHit = 6.26f;         // Pandemic's plate lands
inline constexpr float kGlint = 6.66f;       // light runs over it
inline constexpr float kTick = 7.28f;
inline constexpr float kBreak = 7.46f, kTear = 7.64f;                       // the plate breaks, its name leaves
inline constexpr float kChangeFrom = 7.66f, kChangeTo = 8.66f, kLock = 8.64f;   // mask to soldier, plate to ring
inline constexpr float kPoweredAt = 9.02f, kWordAt = 9.20f;                 // the words land
inline constexpr float kSweep = 9.90f;       // light runs over all of it
inline constexpr float kNoise = 11.46f;      // the signal comes back behind the badge
inline constexpr float kGlare = 11.62f;      // it is as bright as day there, and the badge burns
inline constexpr float kHeads = 11.70f;      // nothing but the soldier, large
inline constexpr float kSilence = 11.85f;    // the sound's hard end

}  // namespace fsw::intro
