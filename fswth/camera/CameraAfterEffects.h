#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

class CameraAfterEffects {
public:
    CameraAfterEffects(const CameraAfterEffects &) = default;
    CameraAfterEffects();
    ~CameraAfterEffects() = default;
    void Setup();
    void Cleanup();
    void Update(float dt);
    void Explosion(float Multiplier);
    void ApplyEffects(const Camera *pCamera, ZeroMatrix &outMat);
    void UpdateExplosion(float dt);
    void UpdateSteadyCam(float dt);
    void Clear();
    CameraAfterEffects &operator=(const CameraAfterEffects &) = default;

    float _ExplosionMag;
    ZeroVector3 _SteadyCamOffset;
    ZeroVector3 _SteadyCamVel;
    ZeroVector3 _SteadyCamForceVec;
    float _SteadyCamTimer;
    bool _bApplyVibration;
};

extern local_players::PerPlayer<CameraAfterEffects> g_CameraAfterEffects;

}  // namespace fswth
