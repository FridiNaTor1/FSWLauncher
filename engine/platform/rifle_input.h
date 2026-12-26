#pragma once
#include "scene/arm_ik.h"
#include <cmath>
#include <cstdint>

namespace fsw::input::rifle {
// No room origin, floats, target pointers or headset state cross the command boundary.
constexpr uint32_t held=1u<<31, manual=1u<<30, fire=1u<<29, reload=1u<<28, raise=1u<<27;
constexpr uint32_t events=fire|reload|raise;  // (raise: it is at his shoulder and points there)
inline uint32_t aim(scene::Vec3 dir) {
    auto component=[](float v) { return uint32_t(std::lround(v*255)+255); };
    return component(dir.x) | (component(dir.y)<<9) | (component(dir.z)<<18);
}
inline scene::Vec3 unpack(uint32_t word) {
    auto component=[](uint32_t w) { return float(int(w&511)-255); };
    return {component(word),component(word>>9),component(word>>18)};
}
inline bool valid(uint32_t word) {
    if (!word) return true;
    const auto event=word&events;
    if (!(word&held) || (event&(event-1))) return false;
    if (!(event&(fire|raise))) return !(word&((1u<<27)-1)) && (!(word&reload) || (word&manual));
    auto v=unpack(word);
    return v.x<=255 && v.y<=255 && v.z<=255 && Dot(v,v)>=254*254 && Dot(v,v)<=256*256;
}
} // namespace fsw::input::rifle
