#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class ZeroRandom {
public:
    ZeroRandom(unsigned int seed) : _seed(seed) {}
    ZeroRandom() : _seed(0) {}
    unsigned int GetSeed() const { return _seed; }
    void SetSeed(unsigned int seed) { _seed = seed; }
    unsigned int GetRand() { return _seed = _seed * 0x19660d + 0x3c6ef35f; }
    // 0 ... maxPlusOne - 1
    uint32_t GetRand(uint32_t maxPlusOne) { return static_cast<uint64_t>(GetRand()) * maxPlusOne >> 32; }
    // 0 ... 1
    float GetRandFloat() { return ToFloat(GetRand()); }
    // -1 ... 1
    float GetRandCentered() {
        const float f = GetRandFloat();
        return f + f - 1.0f;
    }
    // The original's compiler calls the three from the last to the first
    ZeroVector3 GetRandVec() {
        ZeroVector3 v;
        v.z = GetRandCentered();
        v.y = GetRandCentered();
        v.x = GetRandCentered();
        return v;
    }

    unsigned int _seed;

private:
    // The int goes into the register whole, so it is rounded once
    static float ToFloat(uint32_t v) { return static_cast<float>(v) * 2.3283064e-10f; }
};

}  // namespace fswth
