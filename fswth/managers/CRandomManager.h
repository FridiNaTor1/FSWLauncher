#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroRandom.h"

namespace fswth {

// One stream per purpose. Mission, AI, props and projectiles are part of the simulation; the others are for the
// picture and the sound only.
class CRandomManager {
public:
    static CRandomManager &Get();
    CRandomManager() : _resetSeed(0) { SetSeeds(0); }
    void SetSeeds(unsigned int seed);
    void ResetSeeds(unsigned int seed) { _resetSeed = seed; }
    void Reset() { SetSeeds(_resetSeed); }
    void Write(CBitStream *pOut);
    void Read(CBitStream *pIn);
    uint32_t HashState();
    bool operator==(const CRandomManager &cmp) const;
    bool operator!=(const CRandomManager &cmp) const { return !(*this == cmp); }
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    ZeroRandom &GetMissionRand() { return _missionRand; }
    ZeroRandom &GetAIRand() { return _aiRand; }
    ZeroRandom &GetPropRand() { return _propRand; }
    ZeroRandom &GetProjectileRand() { return _projectileRand; }
    ZeroRandom &GetSoundRand() { return _soundRand; }
    ZeroRandom &GetCameraRand() { return _cameraRand; }
    ZeroRandom &GetEffectsRand() { return _effectsRand; }
    ZeroRandom &GetSkyRand() { return _skyRand; }

    unsigned int _resetSeed;
    ZeroRandom _missionRand;
    ZeroRandom _aiRand;
    ZeroRandom _propRand;
    ZeroRandom _projectileRand;
    ZeroRandom _soundRand;
    ZeroRandom _cameraRand;
    ZeroRandom _effectsRand;
    ZeroRandom _skyRand;
};

}  // namespace fswth
