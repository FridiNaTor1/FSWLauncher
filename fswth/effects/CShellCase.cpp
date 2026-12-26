#include "fswth/effects/CShellCase.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"

#include <algorithm>

#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/sound/CSoundSource.h"

namespace fswth {

int CShellCase::_nSoundRestrict = 10;
int CShellCase::_nShellCasings;

static float Half() {
    return CRandomManager::Get()._effectsRand.GetRandFloat() - 0.5f;
}

CShellCase::CShellCase(const ZeroVector3 &kPos, const ZeroVector3 &kFacing, const ZeroVector3 &kDirection,
        float fSpeed) : _kPosition(kPos), _kVelocity(kDirection), _iRestTime(0), _fTime(2.0f) {
    SetLocalMatrix(DirectionMatrix(ZeroVector4(kFacing, 1.0f), ZeroVector4(0.0f, 1.0f, 0.0f, 1.0f),
            ZeroVector4(0.0f, 0.0f, 0.0f, 1.0f)));
    _kVelocity.x += Half() * 0.8f;
    _kVelocity.y += Half() * 0.5714286f;
    _kVelocity.z += Half() * 0.8f;
    _kVelocity.SetLength(Half() * 0.5f + fSpeed);
    NewRotations(0.1f);
    _bFirstImpulse = 1;
    _bRest = 0;
    ++_nShellCasings;
}

CShellCase::~CShellCase() {
    --_nShellCasings;
}

void CShellCase::NewRotations(float fSpeed) {
    for (float &rotation : _afRotations)
        rotation = Half() * (fSpeed + fSpeed);
}

void CShellCase::OnImpulse() {
    NewRotations(5.0f);
    _kVelocity.x *= 0.75f;
    _kVelocity.z *= 0.75f;
    // Evolve has always taken the flag away already, so the original's casings make no sound
    if (!_bFirstImpulse)
        return;
    if (_nSoundRestrict == 10) {
        CSoundEngine::_pInstance->GetTemp3DSource(_kPosition, SOUNDSOURCEPRIORITY_MEDIUM)->Play(CRC(0x44b7ceb3));
        _nSoundRestrict = 0;
    } else {
        ++_nSoundRestrict;
    }
}

bool CShellCase::Evolve(float dt) {
    if (_kPosition.y < -50.0f) {
        _bRest = 1;
        return false;
    }
    if (_bRest) {
        ++_iRestTime;
        if (_iRestTime <= 16 || !(_iRestTime & 1))
            return true;
    }
    const ZeroVector3 kOldPos = _kPosition;
    _kPosition += _kVelocity * dt;
    _kPosition += _kImpulse;
    const CHavokManager &kHavok = CHavokManager::Get();
    const ZeroVector3 &kMin = kHavok._kWorldMin, &kMax = kHavok._kWorldMax;
    if (_kPosition.x < kMin.x || _kPosition.x > kMax.x || _kPosition.z < kMin.z || _kPosition.z > kMax.z ||
            _kPosition.y < kMin.y || _kPosition.y > kMax.y)
        return false;
    _kVelocity.y -= dt * 2.0f;
    _kImpulse = ZeroVector3(0.0f, 0.0f, 0.0f);
    const ZeroVector3 kNewPos = _kPosition;
    if (_bRest) {
        // Something that it lay on is gone
        if (CHavokUtils::CastRay(kOldPos, kNewPos, HK_LAYER_RAYCAST_DEFAULT, 0))
            _bRest = 0;
        return true;
    }
    CHavokUtils::CCastResult kResult(3);
    if (!CHavokUtils::CastRay(kOldPos, kNewPos, kResult, HK_LAYER_RAYCAST_DEFAULT, 0))
        return true;
    const ZeroVector3 &kNormal = kResult._kNormal;
    const float into = kNormal ^ (kNewPos - kOldPos);
    if (into > 0.0f)
        return true;
    _kVelocity += kNormal * (-(_kVelocity ^ kNormal) * 2.0f * 0.6f);
    _bFirstImpulse = 0;
    if (kNormal.y > 0.8f && _kVelocity.GetLengthSq() < 0.010000001f) {
        _bRest = 1;
        return true;
    }
    _kPosition = kResult._kPoint + kNormal * 0.001f;
    _kImpulse = kNormal * -into + kNewPos - _kPosition;
    OnImpulse();
    return true;
}

bool CShellCase::Update(float dt, bool bFade) {
    Evolve(dt);
    if (!_bRest) {
        ZeroMatrix kMatrix = _LocalMtx * YawPitchRollMatrix(_afRotations[1] * dt, _afRotations[2] * dt,
                _afRotations[0] * dt, ZeroVector4(0.0f, 0.0f, 0.0f, 1.0f));
        kMatrix.posit___ = ZeroVector4(_kPosition, 1.0f);
        SetLocalMatrix(kMatrix);
        for (float &rotation : _afRotations)
            rotation *= 1.0f - dt * 0.1f;
    }
    // It fades once there are too many
    if (bFade || (!_bFirstImpulse && _fTime != 2.0f)) {
        _fTime -= dt;
        return _fTime > 0.0f;
    }
    return true;
}

void CShellCase::Render(ZeroCamera *, ZeroObject *pObject) {
    ZeroVideo *video = ZeroVideo::GetVideo();
    const ZeroColor tweak = video->_TweakColor;
    video->_TweakColor.a = static_cast<unsigned char>(static_cast<int>(std::min(1.0f, _fTime) * 255.0f));
    XBDrawState &state = XBVideo::GetVideo()->_State;
    state.BeginNames(this, 0);
    pObject->RenderDynamic(_LocalMtx, 0);
    state.EndNames();
    video->_TweakColor = tweak;
}

int CShellCase::GetActiveShellCasings() {
    return _nShellCasings;  // inlined
}

}  // namespace fswth
