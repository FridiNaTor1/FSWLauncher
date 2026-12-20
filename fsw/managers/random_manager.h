#pragma once
// CRandomManager (C:/FSW/FSW/Managers, SLES_531.14 0x196a58..): the game's eight random generators, all seeded with
// 0 (ResetSeeds 0x196b00). Get 0x196a58 creates it on first use. Only the accessors the ported code uses are here:
// GetAIRand 0x196ca8 (+0x4), GetSoundRand 0x196cc8 (+0x10), GetCameraRand 0x196cd0 (+0x14), GetEffectsRand 0x196cd8 (+0x18) and
// GetSkyRand 0x196ce0 (+0x1c), GetProjectileRand 0x196cc0 (+0xc).
#include <cstdint>

#include "zero/random.h"

class CBitStream;

class CRandomManager {
public:
    static CRandomManager* Get();
    void Write(CBitStream& bits) const;
    bool Read(CBitStream& bits);
    uint32_t HashState() const { return m_rand[1].Seed() ^ m_rand[7].Seed(); }  // 0x196c68
    void ResetSeeds(uint32_t seed);
    ZeroRandom* GetMissionRand() { return &m_rand[0]; }  // 0x196ca0
    ZeroRandom* GetAIRand() { return &m_rand[1]; }
    ZeroRandom* GetPropRand() { return &m_rand[2]; }  // 0x196cb8
    ZeroRandom* GetSoundRand() { return &m_rand[4]; }
    ZeroRandom* GetSkyRand() { return &m_rand[7]; }
    ZeroRandom* GetCameraRand() { return &m_rand[5]; }  // 0x196cd0 (+0x14)
    ZeroRandom* GetEffectsRand() { return &m_rand[6]; }  // 0x196cd8 (+0x18)
    ZeroRandom* GetProjectileRand() { return &m_rand[3]; }  // 0x196cc0 (+0xc)
    static void Destroy();  // tests

private:
    ZeroRandom m_rand[8];  // +0x00 .. +0x1c
};
