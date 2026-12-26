#include "fswth/objects/vehicles/CVehicleEffects.h"
#include "fswth/effects/particles/CParticleEffect.h"
#include "fswth/effects/particles/CParticleManager.h"
#include "fswth/input/InputSysRumble.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/objects/havok/CPhysicalVehicle.h"
#include "fswth/objects/havok/CPhysicalVehicleData.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/split_screen.h"
#include "fswth/sound/CSoundController.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/sound/CSoundSource.h"
#include <algorithm>
#include <cmath>

namespace fswth {

CRC CVehicleEffects::s_crcExhaustParticles("vehicle_exhaust");
CRC CVehicleEffects::s_crcSmokeParticles("vehicle_smoke");

// The height of an exhaust that isn't there
static constexpr float NO_EXHAUST = 1000.0f;

CVehicleEffects::CVehicleEffects(CVehicle *pVehicle)
        : _fExhaustLevel(0.0f), _pVehicle(pVehicle), _bAlwaysPlaySound(false), _pSoundSource(nullptr),
          _bEnableEngineSound(true), _bHadController(false), _pEngineSound(nullptr),
          _fTruckSoundParameterWithInertia(0.0f), _bEngineIdle(false), _fEngineIdleTime(0.0f),
          _fAccumulatedTimeForRender(0.0f), _apExhaustParticles{} {
    for (ZeroMatrix &m : _aExhaustMatrix) {
        m = GetIdentityMatrix();
        m.posit___.y = NO_EXHAUST;
    }
}

CVehicleEffects::~CVehicleEffects() {
    StopSounds(false);
    for (CParticleEffect *&p : _apExhaustParticles)
        if (p) {
            p->Release();
            p = nullptr;
        }
}

void CVehicleEffects::Init() {
    const CPhysicalVehicleData &kData = *_pVehicle->_pPhysicalVehicle->_pData;
    ZeroStrT<32> kVariable;
    kVariable.SetN(kData._strSoundTweakVariable, 31);
    if (kData._crcSoundCueAccel.crc && kData._crcSoundCueDrives.crc)
        SetupSounds(kData._crcSoundCueStart, kData._crcSoundCueStop, kData._crcSoundCueAccel, kData._crcSoundCueDrives,
                kVariable.GetString(), false);
    for (int i = 0; i < 2; i++) {
        const ZeroVector3 &kPos = kData._afExhaustPos[i];
        if (kPos.x == 0.0f && kPos.y == 0.0f && kPos.z == 0.0f)
            continue;
        const ZeroVector2 &kPitchYaw = kData._afExhaustPitchYaw[i];
        _aExhaustMatrix[i] = PitchYawMatrix(kPitchYaw.x, kPitchYaw.y, ZeroVector4(0.0f, 0.0f, 0.0f, 1.0f));
        _aExhaustMatrix[i].posit___ = ZeroVector4(kPos.x, kPos.y, kPos.z, 1.0f);
    }
}

void CVehicleEffects::Update(float fDeltaTime) {
    UpdateSound(fDeltaTime);
    UpdateEffects(fDeltaTime);
    _fAccumulatedTimeForRender += fDeltaTime;
}

void CVehicleEffects::SetupSounds(CRC crcStart, CRC crcStop, CRC crcAccel, CRC crcEngine,
        const char *pszEngineVariable, bool bAlwaysPlay) {
    _crcEngineStart = crcStart;
    _crcEngineStop = crcStop;
    _crcEngineAccel = crcAccel;
    _crcEngineRun = crcEngine;
    _bAlwaysPlaySound = bAlwaysPlay;
    _engineRunVariable.Set(pszEngineVariable);
}

void CVehicleEffects::StopSounds(bool bPlayStopSound) {
    if (_pEngineSound) {
        _pEngineSound->Stop(false);
        _pEngineSound->Release();
        _pEngineSound = nullptr;
    }
    if (_pSoundSource) {
        if (_pSoundSource->GetParent())
            _pSoundSource->Detach();
        if (bPlayStopSound && !_pSoundSource->Play(_crcEngineStop))
            _crcEngineStop = CRC();
        _pSoundSource->Release();
        _pSoundSource = nullptr;
    }
}

CSoundSource *CVehicleEffects::GetSoundSource() {
    if (_pSoundSource)
        return _pSoundSource;
    CSoundEngine &kEngine = CSoundEngine::Get();
    CSoundSource *pSource = kEngine.FindPassiveSource(SOUNDSOURCETYPE_3D);
    if (!pSource) {
        pSource = kEngine.CreateEmptySource();
    } else {
        kEngine.ActivateSource(pSource, SOUNDSOURCEPRIORITY_MEDIUM);
        pSource->AddRef();
    }
    if (!pSource)  // no sound device
        return nullptr;
    _pSoundSource = pSource;
    _pSoundSource->Attach(_pVehicle);
    return _pSoundSource;
}

void CVehicleEffects::KillSounds() {
    StopSounds(true);
    _crcEngineStart = _crcEngineStop = _crcEngineAccel = _crcEngineRun = CRC();
}

void CVehicleEffects::UpdateSound(float fDelta) {
    if (_pVehicle->IsHidden() || !_bEnableEngineSound) {
        StopSounds(false);
        return;
    }
    CPhysicalVehicle &kPhysical = *_pVehicle->_pPhysicalVehicle;
    const ZeroVector4 kPosition = kPhysical.GetBodyMatrix().posit___;
    const ZeroVector3 kVelocity = kPhysical.GetLinearVelocityKMH();
    const ZeroVector4 kTurn = kPhysical.GetAngularVelocity();
    // Revolutions by the way it goes or turns
    const float fRevs = std::max(std::sqrt(kVelocity.x * kVelocity.x + kVelocity.z * kVelocity.z) * 0.1f,
            (kTurn.x * kTurn.x + kTurn.y * kTurn.y + kTurn.z * kTurn.z) * 0.25f);
    if (!_crcEngineRun.crc)
        return;
    const local_players::Scope nearest(split_screen::GetNearest(ZeroVector3(kPosition)));
    const ZeroVector4 &kCamera = ZeroVideo::GetVideo()->_pCamera->_WorldMtx.posit___;
    const ZeroVector3 kWay(kCamera.x - kPosition.x, kCamera.y - kPosition.y, kCamera.z - kPosition.z);
    const float fDistanceSq = kWay.GetLengthSq();
    if (fDistanceSq > 2500.0f) {
        StopSounds(false);
        return;
    }
    if (CSoundEngine::Get().GetStreamLoad() < 0.5f || fDistanceSq < 900.0f) {
        if (!kPhysical._pController) {
            if (_bHadController)
                StopSounds(true);
        } else {
            if (!_pSoundSource && !GetSoundSource())
                return;
            if (_pEngineSound && !_pEngineSound->_pCue) {
                _pEngineSound->Release();
                _pEngineSound = nullptr;
            }
            if (!_pEngineSound) {
                if (_crcEngineAccel.crc && !_pSoundSource->Play(_crcEngineStart))
                    _crcEngineStart = CRC();
                if (_crcEngineRun.crc) {
                    _pEngineSound = _pSoundSource->PrepareControlled(_crcEngineRun);
                    if (!_pEngineSound) {
                        _crcEngineRun = CRC();
                    } else {
                        _pEngineSound->SetParameter(_engineRunVariable.GetString(), 0.0f);
                        _pEngineSound->Play();
                    }
                }
            }
            if (fRevs <= 0.01f) {
                _fEngineIdleTime += fDelta;
            } else {
                if (_fEngineIdleTime > 0.5f && !_pSoundSource->Play(_crcEngineAccel))
                    _crcEngineAccel = CRC();
                _fEngineIdleTime = 0.0f;
            }
        }
    }
    _bHadController = kPhysical._pController != nullptr;
    if (!_pEngineSound || !_engineRunVariable.GetLength())
        return;
    const float fTarget = std::clamp(fRevs, 0.0f, 1.0f);
    if (std::fabs(_fTruckSoundParameterWithInertia - fTarget) < fDelta)
        _fTruckSoundParameterWithInertia = fTarget;
    else
        _fTruckSoundParameterWithInertia += _fTruckSoundParameterWithInertia > fTarget ? 0.0f - fDelta : fDelta;
    _pEngineSound->SetParameter(_engineRunVariable.GetString(), _fTruckSoundParameterWithInertia);
    if (fRevs <= 0.1f)
        return;
    local_players::ForEach([&] {
        const float fDistance = (ZeroVector3(ZeroVideo::GetVideo()->_pCamera->_WorldMtx.posit___) - ZeroVector3(kPosition)).GetLength();
        const float fRumble = 0.33f - std::min(fDistance, 50.0f) * 0.01f;
        if (fRumble > 0.0f)
            g_InputSysRumbleManager->StartLinearFallofRumble(fRumble * 0.1f, 3.0f, fRumble, 3.0f);
    });
}

void CVehicleEffects::UpdateEffects(float fDelta) {
    CPhysicalVehicle &kPhysical = *_pVehicle->_pPhysicalVehicle;
    const ZeroVector3 kVelocity = kPhysical.GetLinearVelocityKMH();
    const float fSpeed = std::sqrt(kVelocity.x * kVelocity.x + kVelocity.z * kVelocity.z);
    const bool bMoving = fSpeed > 1.0f;
    if (s_crcSmokeParticles.crc) {
        // Dust behind the four wheels of the car
        const float fRate = bMoving ? std::min(fSpeed * 5.0f, 1.0f) : 0.0f;
        int i = 0;
        for (auto *node = _pVehicle->_wheelList.first; node && i < 4; node = node->next, i++) {
            CVehicleWheel &kWheel = *node->info;
            if (kWheel._iExtraWheel >= 0)  // a car without all of its four wheels
                break;
            ZeroVector4 kFoot = kPhysical.GetWheelMatrix(i / 2, i & 1).posit___;
            kFoot.y -= kPhysical._pData->_wheelPairArray[i / 2]._fWheelRadius;
            kFoot.w = 1.0f;
            if (!kWheel._pParticles) {
                ZeroMatrix m = GetIdentityMatrix();
                m.posit___ = kFoot;
                kWheel._pParticles = CParticleManager::Get().CreateEffect(s_crcSmokeParticles, m);
                if (!kWheel._pParticles)
                    continue;
                kWheel._pParticles->AddRef();
                kWheel._pParticles->_bOptimized = true;
                kWheel._pParticles->EnableInheritSpeed(0.5f);
            } else {
                kWheel._pParticles->ChangeLocal().posit___ = kFoot;
            }
            kWheel._pParticles->_fBirthRateFactor = fRate;
        }
    }
    if (!s_crcExhaustParticles.crc)
        return;
    for (int i = 0; i < 2; i++) {
        if (_aExhaustMatrix[i].posit___.y == NO_EXHAUST)
            continue;
        const ZeroMatrix m = _aExhaustMatrix[i] * _pVehicle->_WorldMtx;
        if (!_apExhaustParticles[i]) {
            _apExhaustParticles[i] = CParticleManager::Get().CreateEffect(
                    s_crcExhaustParticles, ZeroVector3(m.posit___.x, m.posit___.y, m.posit___.z));
            if (!_apExhaustParticles[i])
                continue;
            _apExhaustParticles[i]->AddRef();
            _apExhaustParticles[i]->_bOptimized = true;
            _apExhaustParticles[i]->EnableInheritSpeed(0.5f);
        }
        _apExhaustParticles[i]->SetLocalMatrix(m);
        const float fLevel = bMoving ? fSpeed * 0.5f : 0.0f;
        _fExhaustLevel = std::clamp(fLevel <= _fExhaustLevel ? _fExhaustLevel - fDelta * 0.15f : fLevel, 0.0f, 1.0f);
        _apExhaustParticles[i]->_fBirthRateFactor = _fExhaustLevel <= 0.4f ? 0.0f : _fExhaustLevel;
    }
}

// inlined
void CVehicleEffects::EnableEngineSound(bool bEnable) {
    _bEnableEngineSound = bEnable;
}

// inlined
bool CVehicleEffects::IsEngineSoundEnabled() {
    return _bEnableEngineSound;
}

}  // namespace fswth
