#include "fswth/camera/CameraAfterEffects.h"

#include "fswth/camera/Camera.h"
#include "fswth/camera/CameraTune.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroQuaternion.h"
#include "fswth/libraries/zero/ZeroRandom.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

local_players::PerPlayer<CameraAfterEffects> g_CameraAfterEffects;

void CameraAfterEffects::Update(float dt) {
    _bApplyVibration = dt > 0.0f;
    UpdateExplosion(dt);
    UpdateSteadyCam(dt);
}

void CameraAfterEffects::Explosion(float Multiplier) {
    const float magnitude = g_CameraTune._ExplosionMagnitude * Multiplier;
    if (_ExplosionMag < magnitude)
        _ExplosionMag = magnitude;
}

void CameraAfterEffects::ApplyEffects(const Camera *pCamera, ZeroMatrix &outMat) {
    outMat = pCamera->_WorldMat;
    if (!pCamera->_bUseAfterEffects)
        return;
    const ZeroVector3 posit = ZeroVector3(outMat.posit___) + _SteadyCamOffset * pCamera->_SteadyCamMultiplier;
    outMat.posit___ = ZeroVector4(posit, outMat.posit___.w);
    const float vibration = pCamera->_Vibration + _ExplosionMag;
    if (!_bApplyVibration || Zero_abs(vibration) <= 1e-06f)
        return;
    ZeroRandom &rand = CRandomManager::Get().GetCameraRand();
    const ZeroVector3 axis = rand.GetRandVec().Normalize();
    ZeroQuaternion rotation(outMat);
    rotation *= ZeroQuaternion(axis, rand.GetRandCentered() * vibration);
    outMat = ZeroMatrix(rotation, outMat.posit___);
}

void CameraAfterEffects::UpdateExplosion(float dt) {
    if (g_CameraTune._ExplosionDuration <= 1e-06f) {
        _ExplosionMag = 0.0f;
        return;
    }
    _ExplosionMag -= g_CameraTune._ExplosionMagnitude / g_CameraTune._ExplosionDuration * dt;
    if (_ExplosionMag < 0.0f)
        _ExplosionMag = 0.0f;
}

void CameraAfterEffects::UpdateSteadyCam(float dt) {
    _SteadyCamTimer -= dt;
    if (_SteadyCamTimer < 0.0f) {
        ZeroRandom &rand = CRandomManager::Get().GetCameraRand();
        _SteadyCamForceVec = rand.GetRandVec() * g_CameraTune._SteadyCamMagnitude;
        const float range = g_CameraTune._SteadyCamMaxTime - g_CameraTune._SteadyCamMinTime;
        _SteadyCamTimer += rand.GetRandFloat() * range + g_CameraTune._SteadyCamMinTime;
        if (_SteadyCamTimer < 0.0f)
            _SteadyCamTimer = 0.0f;
    }
    _SteadyCamVel += (_SteadyCamForceVec - _SteadyCamVel * g_CameraTune._SteadyCamResistance - _SteadyCamOffset) * dt;
    _SteadyCamOffset += _SteadyCamVel * dt;
}

void CameraAfterEffects::Clear() {
    _SteadyCamOffset.x = 0.0f;
    _SteadyCamOffset.y = 0.0f;
    _SteadyCamOffset.z = 0.0f;
    _SteadyCamVel.x = 0.0f;
    _SteadyCamVel.y = 0.0f;
    _SteadyCamVel.z = 0.0f;
    _SteadyCamForceVec.x = 0.0f;
    _SteadyCamForceVec.y = 0.0f;
    _ExplosionMag = 0.0f;
    _SteadyCamForceVec.z = 0.0f;
    _SteadyCamTimer = 0.0f;
    _bApplyVibration = true;
}

CameraAfterEffects::CameraAfterEffects() {
    Clear();
}

void CameraAfterEffects::Setup() {}

void CameraAfterEffects::Cleanup() {}

}  // namespace fswth
