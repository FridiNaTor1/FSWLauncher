#pragma once
// ZeroRandom (C:/FSW/LIBRARIES/SOURCE/ZERO, SLES_531.14 0x426860..): a linear congruential generator.
//   GetRand() 0x426860          seed = seed * 0x19660d + 0x3c6ef35f, returns the new seed
//   GetRand(n) 0x426888         (GetRand() * n) >> 32: 0..n-1
//   GetRandFloat() 0x4268b8     GetRand(0x400) / 1024
//   GetRandCentered() 0x426918  GetRandFloat() x 2 - 1
#include <cstdint>

class ZeroRandom;
// dev only: called with the generator and its caller before each draw (FSW_DEV_RANDTRACE, a co-op desync's first
// differing draw); null otherwise
inline void (*ZeroRandomTrace)(const ZeroRandom*, const void* caller) = nullptr;

class ZeroRandom {
public:
    explicit ZeroRandom(uint32_t seed = 0) : m_seed(seed) {}
    uint32_t GetRand() {
        if (ZeroRandomTrace) ZeroRandomTrace(this, __builtin_return_address(0));
        return m_seed = m_seed * 0x19660du + 0x3c6ef35fu; }
    uint32_t GetRand(uint32_t n) { return uint32_t((uint64_t(GetRand()) * n) >> 32); }
    float GetRandFloat() { return float(GetRand(0x400)) * 0.0009765625f; }
    float GetRandCentered() {
        const float f = GetRandFloat();
        return (f + f) - 1.0f;
    }
    uint32_t Seed() const { return m_seed; }
    void SetSeed(uint32_t s) { m_seed = s; }

private:
    uint32_t m_seed;
};
