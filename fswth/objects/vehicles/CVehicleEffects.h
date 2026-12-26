#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroStr.h"

namespace fswth {

class CVehicleEffects {
public:
    CVehicleEffects(const CVehicleEffects &) = default;
    CVehicleEffects(CVehicle *pVehicle);
    ~CVehicleEffects();
    void Init();
    void Update(float fDeltaTime);
    void StopSounds(bool bPlayStopSound);
    void KillSounds();
    CSoundSource *GetSoundSource();
    void EnableEngineSound(bool);
    bool IsEngineSoundEnabled();
    void SetupSounds(CRC, CRC, CRC, CRC, const char *, bool);
    void UpdateSound(float fDelta);
    void UpdateEffects(float fDelta);
    CVehicleEffects &operator=(const CVehicleEffects &) = default;

    ZeroMatrix _aExhaustMatrix[2];
    float _fExhaustLevel;
    CVehicle *_pVehicle;
    CRC _crcEngineStart;
    CRC _crcEngineStop;
    CRC _crcEngineAccel;
    CRC _crcEngineRun;
    bool _bAlwaysPlaySound;
    ZeroStrT<32> _engineRunVariable;
    CSoundSource *_pSoundSource;
    bool _bEnableEngineSound;
    bool _bHadController;
    CSoundController *_pEngineSound;
    float _fTruckSoundParameterWithInertia;
    bool _bEngineIdle;
    float _fEngineIdleTime;
    float _fAccumulatedTimeForRender;
    CParticleEffect *_apExhaustParticles[2];
    static CRC s_crcExhaustParticles;
    static CRC s_crcSmokeParticles;
};

}  // namespace fswth
