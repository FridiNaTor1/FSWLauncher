#include "fswth/effects/CBirdEmitter.h"

#include <algorithm>
#include <cmath>

#include "fswth/ai/CAIActor.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/effects/CSimpleShadow.h"
#include "fswth/libraries/animation/Animation.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroQuaternion.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/managers/CEffectsManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/runtime/split_screen.h"
#include "fswth/runtime/unported.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/sound/CSoundSource.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

static constexpr float NO_BIRTH_THREAT_DIST = 7.5f;
static constexpr float BORDER_SIZE = 1.0f;
static constexpr float MAX_BIRDS_PER_SQUARE_METER = 0.15f;
static constexpr float SOUND_SPACING_MIN = 10.0f;
static constexpr float SOUND_SPACING_RND = 10.0f;
static constexpr float BLEND_TIME = 0.25f;
static constexpr float BLEND_START = 0.125f;
static constexpr int MAX_BUZZARDS = 8, MAX_RAVENS = 24, MAX_CHICKENS = 32;
static CCore *s_lplpCores[64];
static char s_cFrame;
static int s_nTotalBuzzards;
static int s_nTotalRavens;
static int s_nTotalChickens;
static int s_dwActorCount;
static char s_cBird;
static ZeroList<CBirdEmitter *> s_birdEmitterList;
static CRC s_crcBuzzard("ch_buzzard_01");
static CRC s_crcRaven("ch_raven_01");
static CRC s_crcChicken("ch_chicken_01");

// Bits of CBirdEmitter::_flags; the names are the port's
static constexpr unsigned char BIRDS_BUZZARD = 1, BIRDS_RAVEN = 2, BIRDS_CHICKEN = 4, BIRDS_RAT = 8,
                               BIRDS_HIDDEN = 0x10;

static uint32_t IRand() {
    return CRandomManager::Get()._effectsRand.GetRand();
}

static float FRand() {
    return CRandomManager::Get()._effectsRand.GetRandFloat();
}

static float FRandC() {
    return CRandomManager::Get()._effectsRand.GetRandCentered();
}

// The original asks once in each of its pictures, which are 1/30 second long; here the chance goes by the time
static bool Chance(float perPicture, float dt) {
    return perPicture > 0.0f && FRand() < 1.0f - std::pow(1.0f - std::fmin(perPicture, 1.0f), dt * 30.0f);
}

static const ZeroMatrix &CameraMatrix() {
    return ZeroVideo::GetVideo()->_pCamera->_WorldMtx;
}

static int *TotalOf(CRC mesh) {
    return mesh == s_crcChicken ? &s_nTotalChickens
            : mesh == s_crcBuzzard ? &s_nTotalBuzzards : mesh == s_crcRaven ? &s_nTotalRavens : nullptr;
}

CBird::CBird() {
    Init();
    CLoadSave::UnregisterSaveID();
}

CBird::~CBird() {}

void CBird::Init() {
    _animRootPos = ZeroVector3(0.0f, 0.0f, 0.0f);
    _animationDeltaPos = ZeroVector3(0.0f, 0.0f, 0.0f);
    _fTimeInState = 0.0f;
    _fAnimationTime = 0.0f;
    _pRoot = nullptr;
    _pEmitter = nullptr;
    _eState = STATE_NONE;
    _eNextState = STATE_NONE;
    _pLastAnimation = nullptr;
    _pAnimation = nullptr;
    _bAnimationLoop = false;
    _fGroundY = 0.0f;
    _fCastRayY = 0.0f;
    _bKeepOnGround = false;
    _pNextAnimation = nullptr;
    _bNextAnimationLoop = false;
    _bStartAnim = false;
    _fThreatLevel = 0.0f;
    _fSpontaneousFlyoff = FRand() * 60.0f + 45.0f;
    _fTimeSinceSound = FRand() * SOUND_SPACING_RND + SOUND_SPACING_MIN;
}

void CBird::InitInstance(CRC mesh, const ZeroVector3 &kPos, CBirdEmitter *pEmitter) {
    if (!_Animations)
        CAnimObject::InitInstance(mesh, mesh, CRC());
    _crcMesh = mesh;
    ChangeLocal().posit___ = ZeroVector4(kPos, 1.0f);
    _pos = kPos;
    _yRot = FRand() * 6.28f;
    _cBird = ++s_cBird;
    _fShadowSize = 1.0f;
    _pRoot = static_cast<ZeroObject *>(Find(CRC(0x212d6fae)));
    _fFarThreatDist = 15.0f;
    _anim = {};
    const auto Anim = [this](const char *name) { return _Animations->Find(CalcLowerCRC(name)); };
    if (mesh == s_crcBuzzard) {
        _fFarThreatDist = FRand() * 5.0f + 15.0f;
        _anim = {Anim("look_loop"), Anim("peck_loop"), Anim("breath_loop"), Anim("wing_flap_loop"), Anim("walk"),
                nullptr, Anim("take_off"), Anim("fly_up"), Anim("fly_straight"), Anim("soar")};
        _fShadowSize = 2.0f;
    } else if (mesh == s_crcRaven) {
        _fFarThreatDist = FRand() * 5.0f + 10.0f;
        _anim = {Anim("look_loop"), Anim("feed_loop"), Anim("high_breath_loop"), Anim("fidget_loop"), Anim("walk"),
                Anim("hop"), Anim("take_off"), Anim("rise"), Anim("fly_straight"), Anim("soar")};
        _fShadowSize = 1.2f;
    } else if (mesh == s_crcChicken) {
        // It cannot fly; it runs instead of soaring
        _fFarThreatDist = (FRand() + 1.0f) * 4.0f;
        _anim = {Anim("look_loop"), Anim("feed_loop"), Anim("breath_loop"), Anim("scratch_loop"), Anim("walk"),
                nullptr, nullptr, nullptr, nullptr, Anim("run")};
        _fShadowSize = 1.1f;
    }
    if (_anim.pLook) {
        g_AnimCache.UnpackAnim(_anim.pLook);
        _animRootPos = _anim.pLook->Get(0)->GetPosition(0.0f, nullptr);
    }
    UpdateWorldMatrix(true);
    _Pos[0] = ZeroVector3(0.0f, 0.0f, 0.0f);
    _Rot[0] = ZeroQuaternion(0.0f, 0.0f, 0.0f, 1.0f);
    _bKeepOnGround = false;
    _fGroundY = kPos.y;
    _fCastRayY = kPos.y;
    _cNeedsToTurn = 0;
    _pEmitter = pEmitter;
    _fTimeSinceSound = (FRand() + 1.0f) * 10.0f;
}

bool CBird::HandleThreats(CCore **lplpCores, unsigned int dwCount) {
    ZeroVector3 kThreat;
    bool bNear = false, bFar = false;
    if (_pEmitter->_bGrenadeNotification) {
        kThreat = _pEmitter->_grenadePos;
        if (!_anim.pTakeOff && (kThreat - _pos).GetLengthSq() < 64.0f) {
            _eState = STATE_DIE;
            _eNextState = STATE_NONE;
            _bAnimationLoop = false;
            _threatPos = kThreat;
            return true;
        }
        bNear = true;
    } else if (_pEmitter->_bFireGunNotification && (_pEmitter->_FireGunPos - _pos).GetLengthSq() < 625.0f) {
        kThreat = _pEmitter->_FireGunPos;
        bFar = true;
    } else if (!_pEmitter->_bFireGunNotification && _pEmitter->_bBulletHitNotification &&
            (_pEmitter->_bulletHitPos - _pos).GetLengthSq() < 225.0f) {
        kThreat = _pEmitter->_bulletHitPos;
        bFar = true;
    } else if (!((_cBird ^ s_cFrame) & 3)) {
        for (unsigned int i = 0; i < dwCount && !bNear; i++) {
            CAIActor *pActor = lplpCores[i]->_pActor;
            if (!pActor->_bActive || pActor->IsOut())
                continue;
            const ZeroVector3 kFeet = pActor->GetFeetPos();
            const float distance = (kFeet - _pos).GetLengthSq();
            bNear = distance < 3.0f;
            if (bNear || distance < _fFarThreatDist * _fFarThreatDist) {
                kThreat = kFeet;
                bFar = true;
            }
        }
    }
    if (!bNear && !bFar)
        return false;
    _threatPos = kThreat;
    if (bNear) {
        _fThreatLevel = FRand() * 2.0f + 6.0f;
        if (_anim.pTakeOff) {
            _eState = STATE_TAKEOFF;
            _fTimeSinceSound *= 0.2f;
            StartAnimation(_anim.pTakeOff, false);
            return true;
        }
    } else {
        _fThreatLevel = FRand() + 2.0f;
        if (_anim.pTakeOff) {
            _eState = STATE_DO_NOTHING;
            _eNextState = STATE_TAKEOFF;
            _fTimeSinceSound *= 0.4f;
            SetNextAnimation(_anim.pTakeOff, false);
            return true;
        }
    }
    if (_eState != STATE_IDLE)
        return false;
    _eState = STATE_WALK;
    StartAnimation(_anim.pSoar, false);
    return true;
}

static bool Outside(const ZeroVector3 &kAway, float x, float z) {
    return x < kAway.x || kAway.x < -x || z < kAway.z || kAway.z < -z;
}

bool CBird::Update(CCore **lplpCores, unsigned int dwCount, float fDelta) {
    const float fPicture = fDelta;
    if (!_anim.pFlyUp)
        fDelta *= 1.0f - static_cast<float>(_cBird & 7) * 0.015f;
    _fTimeSinceSound -= fDelta;
    if (_eState != STATE_DEAD && _eState != STATE_DIE && _fTimeSinceSound < 0.0f) {
        CSoundEngine *pEngine = CSoundEngine::_pInstance;
        if (pEngine && pEngine->GetStreamLoad() < 0.65f && pEngine->GetMemoryLoad() <= 0.5f) {
            if (CSoundSource *pSource = pEngine->GetTemp3DSource(_pos, SOUNDSOURCEPRIORITY_MEDIUM))
                pSource->Play(CalcLowerCRC(_anim.pFlyUp ? "Ambient::amb_crow"
                                : _pAnimation == _anim.pSoar ? "Ambient::amb_chicken_agitated"
                                                             : "Ambient::amb_chicken"));
        }
        _fTimeSinceSound = FRand() * SOUND_SPACING_RND + SOUND_SPACING_MIN;
        if (_eState == STATE_TAKEOFF)
            _fTimeSinceSound *= 0.3f;
    }
    UpdateState(fDelta);
    _bKeepOnGround = !_pEmitter->_bPointEmitter && (_eState == STATE_IDLE || _eState == STATE_WALK);
    if (_bKeepOnGround) {
        if (!((_cBird ^ s_cFrame) & 0x1f)) {
            CHavokUtils::CCastResult result(1);
            if (CHavokUtils::CastRay(_pos + ZeroVector3(0.0f, 1.0f, 0.0f), _pos - ZeroVector3(0.0f, 1.0f, 0.0f), result,
                        HK_LAYER_RAYCAST_DEFAULT, 0))
                _fCastRayY = result._kPoint.y;
        }
        const float step = fDelta * 0.05f;
        _fGroundY += std::fmin(std::fmax(_fCastRayY - _fGroundY, -step), step);
    }
    _fSpontaneousFlyoff -= fDelta;
    _fThreatLevel = std::fmax(_fThreatLevel - fDelta, 0.0f);

    const ZeroVector3 kCentre(_pEmitter->posit___);
    const ZeroVector4 &kSize = _pEmitter->size;
    const auto Inwards = [&](float speed) {
        ZeroVector3 kWay = kCentre - _pos;
        kWay.y = 0.0f;
        _pos += kWay.GetNormalize() * (speed * fDelta);
    };
    const float side = static_cast<float>(_cBird & 2) - 1.0f;  // each turns to a side of its own
    // Once in a while an unseen one goes, when it is far away
    const bool bMayGo = _Flags & (FLAG_GPU_CULLED | FLAG_LOD_CULLED)
            && !((static_cast<int>(_fTimeInState * 0.5f) ^ static_cast<unsigned char>(_cBird)) & 7);
    // (from every player)
    const auto Away = [&](float distance) {
        return !split_screen::Any([&] {
            return !((_pos - ZeroVector3(CameraMatrix().posit___)).GetLengthSq() > distance * distance);
        });
    };
    const auto Far = [&](float behind, float distance) {
        return !split_screen::Any([&] {
            const ZeroMatrix &kCamera = CameraMatrix();
            const ZeroVector3 kAway = _pos - ZeroVector3(kCamera.posit___);
            return !((kAway ^ kCamera.front___) < -behind || kAway.GetLengthSq() > distance * distance);
        });
    };

    switch (_eState) {
    case STATE_NONE:
        _eState = STATE_IDLE;
        StartAnimation(_anim.pLook, true);
        break;
    case STATE_IDLE:
        if (HandleThreats(lplpCores, dwCount) || _eState == STATE_DIE)
            break;
        // The state that is set when an animation ends counts, so this is one chance for each animation
        if (_pEmitter->_bPointEmitter || _fTimeInState < FRand() * 20.0f + 3.0f) {
            CAnimation *const kIdle[4] = {_anim.pLook, _anim.pPeck, _anim.pBreath, _anim.pWingFlop};
            _eNextState = STATE_NONE;
            SetNextAnimation(kIdle[IRand() & 3], false);
            // The original sets the angle and does not add to it, so the bird does not turn
            if (_pEmitter->_bPointEmitter && _pAnimation == _anim.pWingFlop)
                _yRot = std::sin(_fTimeInState * 0.3f) * std::sin(_fAnimationTime / _pAnimation->_Duration * 3.14f)
                        * fDelta * 1.25f;
        } else {
            _eNextState = STATE_WALK;
        }
        if (_anim.pTakeOff && _fSpontaneousFlyoff < 0.0f) {
            _eState = STATE_DO_NOTHING;
            _eNextState = STATE_TAKEOFF;
            SetNextAnimation(_anim.pTakeOff, false);
        }
        if (bMayGo && Far(15.0f, 30.0f))
            return false;
        break;
    case STATE_WALK: {
        if (HandleThreats(lplpCores, dwCount) && (_anim.pFlyUp || _eState == STATE_DIE))
            break;
        if ((_anim.pFlyUp || _fThreatLevel <= 0.0f) && Chance((_fTimeInState - 5.0f) * 0.01f, fPicture)) {
            StartAnimation(_anim.pWingFlop, false);
            _eState = STATE_DO_NOTHING;
            _eNextState = STATE_IDLE;
            break;
        }
        if (!_anim.pFlyUp && _fThreatLevel > 0.0f)
            StartAnimation(_anim.pSoar, true);
        else if (!_anim.pFlyUp && _pAnimation == _anim.pSoar)
            SetNextAnimation(_anim.pWalk, true);
        else
            StartAnimation(_anim.pWalk, true);
        if (!((_cBird ^ s_cFrame) & 3)) {
            _cNeedsToTurn = 0;
            float nearest = 1000.0f;
            for (auto it = _pEmitter->_kBirds.GetHead(); it; ++it) {
                if (*it == this)
                    continue;
                const ZeroVector3 kAway = (*it)->_pos - _pos;
                const float ahead = kAway ^ _WorldMtx.right___, aside = kAway ^ _WorldMtx.front___;
                if (_fThreatLevel <= 0.0f && ahead > 0.1f && ahead < 0.8f && std::fabs(aside) < 0.7f) {
                    _eState = STATE_IDLE;
                    StartAnimation(_anim.pWingFlop, false);
                    _cNeedsToTurn = 1;
                    break;
                }
                const float distance = (ahead <= 0.0f ? 10.0f : ahead) + std::fabs(aside);
                if (distance < nearest && ahead > -0.3f && ahead < 3.0f && std::fabs(aside) < 1.2f) {
                    _cNeedsToTurn = aside >= 0.0f ? -1 : 1;
                    nearest = distance;
                }
            }
        }
        _yRot += (std::sin(_fTimeInState) * 0.3f + FRandC() * 0.1f) * fDelta;
        const ZeroVector3 kAway = _pos - kCentre;
        if (Outside(kAway, kSize.x - BORDER_SIZE, kSize.z - BORDER_SIZE)) {
            const float distance =
                    (kAway.x * kAway.x + kAway.z * kAway.z) * 0.5f / (kSize.x * kSize.x + kSize.z * kSize.z) + 0.2f;
            const ZeroVector3 kBack = (-kAway).GetNormalizeXZ();
            if (kBack.z * _WorldMtx.right___.z + kBack.x * _WorldMtx.right___.x < 0.75f)
                _yRot += (std::fmin(_fThreatLevel * 0.5f + 1.7f, 3.5f) * distance + 0.1f) * fDelta;
            _pos += (-kAway).GetNormalize() * (0.1f * fDelta);
        } else if (_cNeedsToTurn) {
            _yRot += static_cast<float>(_cNeedsToTurn) * fDelta * 1.25f;
        } else if (_anim.pHop && Chance(13.0f / 1024.0f, fPicture)) {
            _eState = STATE_DO_NOTHING;
            _eNextState = STATE_WALK;
            StartAnimation(_anim.pHop, false);
        }
        break;
    }
    case STATE_TAKEOFF:
        _eNextState = STATE_FLY;
        if (Outside(_pos - kCentre, kSize.x - BORDER_SIZE, kSize.z - BORDER_SIZE)) {
            _yRot += side * fDelta * 1.5f;
            Inwards(0.3f);
        }
        break;
    case STATE_FLY: {
        if ((bMayGo && _fTimeInState > 20.0f) || Away(40.0f))
            return false;
        const float up = static_cast<float>(_cBird & 7) * 0.5f + (_pEmitter->_bPointEmitter ? 2.0f : 5.0f);
        const ZeroVector3 kAway = _pos - kCentre;
        if (_fTimeInState < up) {
            if (Outside(kAway, kSize.x - BORDER_SIZE, kSize.z - BORDER_SIZE)) {
                const float left = (up - _fTimeInState) / up * (_pEmitter->_bPointEmitter ? 0.1f : 1.0f);
                _yRot += side * left * fDelta * 1.5f;
                Inwards(left * 0.3f);
            }
            StartAnimation(_anim.pFlyUp, true);
            break;
        }
        SetNextAnimation(_pAnimation == _anim.pFlyUp || (IRand() & 1) ? _anim.pSoar : _anim.pFlyStraight, false);
        if (Outside(kAway, kSize.x * 2.0f, kSize.z * 2.0f)) {
            float turn = _cBird & 1 ? 1.0f : -1.0f;
            if (((_cBird + static_cast<int>(_fTimeInState)) & 0x1f) > 0xf)
                turn = -turn;
            _yRot += turn * fDelta * 0.5f;
            _pos += (-kAway).GetNormalize() * (0.2f * fDelta);
        } else {
            _yRot += std::sin(_fTimeInState * 0.4f + static_cast<float>(_cBird)) * fDelta * 0.3f;
        }
        if (_pos.y > 35.0f)
            _pos.y -= std::fmin(_pos.y - 35.0f, 0.5f) * fDelta;
        else if (_pos.y < 28.0f)
            _pos.y += std::fmin(28.0f - _pos.y, 0.5f) * fDelta;
        _pos.y += (std::sin(_fTimeInState * 0.131f) + std::sin(_fTimeInState * 0.4f)) * 0.1f * fDelta;
        break;
    }
    case STATE_DIE: {
        _kDeathMatrix = _LocalMtx;
        StartAnimation(_anim.pWingFlop, false);
        const ZeroVector3 kFrom(_kDeathMatrix.posit___), kAway = kFrom - _threatPos;
        const float force = std::clamp(1.0f - kAway.GetLength() * 0.1f, 0.0f, 1.0f) + 0.2f;
        const ZeroVector3 kThrow = kAway.GetNormalizeXZ() * (6.0f * force);
        _threatPos = kFrom + kThrow;
        CHavokUtils::CCastResult result(1);
        if (CHavokUtils::CastRay(_pos + ZeroVector3(0.0f, 1.0f, 0.0f), _threatPos - ZeroVector3(0.0f, 1.0f, 0.0f),
                    result, HK_LAYER_RAYCAST_DEFAULT, 0))
            _threatPos = result._kPoint;
        else
            _threatPos = (kFrom + _threatPos) * 0.5f;
        _threatPos.y += 0.1f;
        _eState = STATE_DEAD;
        break;
    }
    case STATE_DEAD: {
        // Thrown from where it stood to its last place, turning onto its back
        const ZeroVector3 kFrom(_kDeathMatrix.posit___), kWay = _threatPos - kFrom;
        _pAnimation = nullptr;
        const float distance = kWay.GetLength(), whole = distance * 0.25f + 0.2f;
        const float t = std::fmin(_fTimeInState, whole) / whole;
        ZeroMatrix kMatrix = PitchMatrix(t * 1.57f) * _kDeathMatrix;
        _pos = kFrom + kWay * t;
        _fGroundY = _pos.y - 0.1f;
        _pos.y += std::fmod(std::sin(t * t * 9.42f), 3.14f) * (1.0f - t) * distance * 0.2f;
        kMatrix.posit___ = ZeroVector4(_pos, 1.0f);
        SetLocalMatrix(kMatrix);
        if (bMayGo && Far(5.0f, 15.0f))
            return false;
        break;
    }
    default: break;
    }

    if (_pEmitter->_flags & BIRDS_HIDDEN)
        SetHidden(true);
    UpdateAnimation(fDelta);
    UpdateWorldMatrix(false);
    _bPoseWaits = true;
    if (!_pEmitter->_bPointEmitter && !(_Flags & (FLAG_GPU_CULLED | FLAG_LOD_CULLED))) {
        const float shadow = std::fmin(1.0f - (_pos.y - _fGroundY) * 0.6f, 1.0f);
        if (shadow > 0.0f)
            CSimpleShadow::Get().AddShadow(ZeroVector3(_pos.x, _fGroundY + 0.025f, _pos.z),
                    _fShadowSize - shadow * 0.5f, shadow * 0.55f);
    }
    _fTimeInState += fDelta;
    return true;
}

void CBird::StartAnimation(CAnimation *pAnimation, bool bLoop) {
    if (_pAnimation == pAnimation && _bAnimationLoop == bLoop)
        return;
    _pLastAnimation = _pAnimation;
    _bLastAnimationLoop = _bAnimationLoop;
    _fLastAnimationTime = _fAnimationTime;
    _LastAnimRootPos = _animRootPos;
    _LastAnimationDeltaPos = _animationDeltaPos;
    _fBlendTime = 0.0f;
    _bStartAnim = true;
    _fTimeInState = 0.0f;
    _fAnimationTime = 0.0f;
    _pAnimation = pAnimation;
    _bAnimationLoop = bLoop;
    _pNextAnimation = nullptr;
}

void CBird::SetNextAnimation(CAnimation *pAnimation, bool bLoop) {
    if (!_pAnimation) {
        StartAnimation(pAnimation, bLoop);
        return;
    }
    _pNextAnimation = pAnimation;
    _bNextAnimationLoop = bLoop;
    _bAnimationLoop = false;
}

void CBird::UpdateState(float fDelta) {
    if (!_pAnimation)
        return;
    _bStartAnim = false;
    if (_bAnimationLoop) {
        if (_fAnimationTime > _pAnimation->_Duration) {
            _fAnimationTime = std::fmod(_fAnimationTime, _pAnimation->_Duration);
            _bStartAnim = true;
        }
        return;
    }
    if (_fAnimationTime <= _pAnimation->_Duration - BLEND_START)
        return;
    if (_eNextState != STATE_NONE && _eState != _eNextState) {
        _eState = _eNextState;
        _fTimeInState = 0.0f;
        _eNextState = STATE_NONE;
    }
    if (_pNextAnimation)
        StartAnimation(_pNextAnimation, _bNextAnimationLoop);
}

// The root's way in the animation moves the bird; for BLEND_TIME the animation before goes on below the new one. The other bones
// are only seen: they follow from what stands in _kPose here, once somebody looks (ShowPose)
void CBird::UpdateAnimation(float fDelta) {
    if (!_pAnimation)
        return;
    const ZeroVector3 kRoot = _animRootPos;
    _bStartAnim |= _fAnimationTime == 0.0f;
    g_AnimCache.UnpackAnim(_pAnimation);
    _kPose = {_pAnimation, nullptr, _fAnimationTime / _pAnimation->_Duration, 0.0f, 1.0f};
    _animRootPos = _pAnimation->Get(0)->GetPosition(_kPose.fTime, nullptr);
    if (!_bStartAnim)
        _animationDeltaPos = _animRootPos - kRoot;
    ZeroVector3 kTravel = _animationDeltaPos;
    if (_pLastAnimation) {
        bool bStart = _fLastAnimationTime == 0.0f;
        if (_bLastAnimationLoop && _fLastAnimationTime > _pLastAnimation->_Duration) {
            _fLastAnimationTime = std::fmod(_fLastAnimationTime, _pLastAnimation->_Duration);
            bStart = true;
        }
        const float part = _fBlendTime / BLEND_TIME, rest = 1.0f - part;
        const ZeroVector3 kLastRoot = _LastAnimRootPos;
        g_AnimCache.UnpackAnim(_pLastAnimation);
        _kPose.pLast = _pLastAnimation;
        _kPose.fLast = _fLastAnimationTime / _pLastAnimation->_Duration;
        _kPose.fPart = part;
        _LastAnimRootPos = _pLastAnimation->Get(0)->GetPosition(_kPose.fLast, nullptr);
        if (!bStart)
            _LastAnimationDeltaPos = _LastAnimRootPos - kLastRoot;
        kTravel = _animationDeltaPos * part + _LastAnimationDeltaPos * rest;
        _fLastAnimationTime += fDelta;
        _fBlendTime += fDelta;
        if (_fBlendTime >= BLEND_TIME)
            _pLastAnimation = nullptr;
    }
    if (_eState != STATE_DEAD) {
        ZeroMatrix kMatrix = YawMatrix(_yRot);
        _pos += kMatrix.RotateVector(kTravel);
        if (_bKeepOnGround)
            _pos.y = _fGroundY + _animRootPos.y;
        kMatrix.posit___ = ZeroVector4(_pos, 1.0f);
        SetLocalMatrix(kMatrix);
    }
    _fAnimationTime += fDelta;
}

void CBird::ShowPose() {
    if (!_bPoseWaits)
        return;
    _bPoseWaits = false;
    if (_kPose.pAnim) {  // (a dead one keeps the pose of its last step)
        g_AnimCache.UnpackAnim(_kPose.pAnim);
        for (int i = 0; i < _kPose.pAnim->_pUnpacked->_TrackCount; i++) {
            const CAnimTrack *pTrack = _kPose.pAnim->Get(i);
            _Rot[i] = pTrack->GetRotation(_kPose.fTime, nullptr);
            _Pos[i] = pTrack->GetPosition(_kPose.fTime, nullptr);
        }
        if (_kPose.pLast) {
            const float part = _kPose.fPart, rest = 1.0f - part;
            g_AnimCache.UnpackAnim(_kPose.pLast);
            for (int i = 0; i < _kPose.pLast->_pUnpacked->_TrackCount; i++) {
                const CAnimTrack *pTrack = _kPose.pLast->Get(i);
                const ZeroQuaternion q = pTrack->GetRotation(_kPose.fLast, nullptr);
                ZeroQuaternion &r = _Rot[i];
                r = ZeroQuaternion(r.x * part + q.x * rest, r.y * part + q.y * rest, r.z * part + q.z * rest,
                        r.s * part + q.s * rest);
                r.Normalize();
                _Pos[i] = _Pos[i] * part + pTrack->GetPosition(_kPose.fLast, nullptr) * rest;
            }
        }
        _Pos[0] = ZeroVector3(0.0f, 0.0f, 0.0f);
        _kPose.pAnim = nullptr;
    }
    CAnimObject::Update();
}

char CBird::GetAnimID(CAnimation *pAnim) {
    for (char id = 1; id <= 10; id++)
        if (pAnim == GetAnim(id))
            return id;
    return 0;
}

CAnimation *CBird::GetAnim(char id) {
    switch (id) {
    case 1: return _anim.pLook;
    case 2: return _anim.pPeck;
    case 3: return _anim.pBreath;
    case 4: return _anim.pWingFlop;
    case 5: return _anim.pWalk;
    case 6: return _anim.pHop;
    case 7: return _anim.pTakeOff;
    case 8: return _anim.pFlyUp;
    case 9: return _anim.pFlyStraight;
    case 10: return _anim.pSoar;
    default: return nullptr;
    }
}

CBirdEmitter::CBirdEmitter() : CEmitter(ZeroSphere()) {}

// A box without a floor area is a place for one bird that comes back after half a minute or more
void CBirdEmitter::Init(const ZeroSphere &kSphere) {
    size = kSphere.size;
    static_cast<ZeroMatrix &>(*this) = kSphere;
    s_birdEmitterList.Append(this);
    _fTimeWithoutNotifications = 0.0f;
    _bGrenadeNotification = false;
    _bBulletHitNotification = false;
    _bFireGunNotification = false;
    _bPointEmitter = size.x < 1.0f && size.z < 1.0f;
    _fBirthRate = _bPointEmitter ? FRand() * 30.0f + 35.0f : FRand() + 1.0f;
    _fBirthTime = std::fmod(FRand(), _fBirthRate);
    Update(0.0f);
}

CBirdEmitter::~CBirdEmitter() {
    s_birdEmitterList.Remove(this);
    for (auto it = _kBirds.GetHead(); it;)
        DestroyBird(*it++);
}

void CBirdEmitter::FrameTick() {
    s_cFrame++;
    CAIManager &manager = CAIManager::Get();
    s_dwActorCount = static_cast<int>(manager.GetHumanTargetList(s_lplpCores, 64));
    s_dwActorCount += static_cast<int>(
            manager.GetVehicleTargetList(s_lplpCores + s_dwActorCount, 64 - s_dwActorCount));
}

void CBirdEmitter::LoadSave(CBitStream *pStream, TLoadSavePass pass) {}

bool CBirdEmitter::Update(float fDelta) {
    _fTimeWithoutNotifications += fDelta;
    while (_fBirthTime >= _fBirthRate) {
        const int most = (_flags & BIRDS_HIDDEN ? 4 : 1);
        if (static_cast<int>(std::fabs(size.x * size.z * 4.0f) * static_cast<float>(most)
                    * MAX_BIRDS_PER_SQUARE_METER) < _kBirds.GetCount())
            break;
        if (_fTimeWithoutNotifications >= 1.0f) {
            CRC kNames[3];
            unsigned int names = 0;
            if (_flags & BIRDS_BUZZARD)
                kNames[names++] = s_crcBuzzard;
            if (_flags & BIRDS_RAVEN)
                kNames[names++] = s_crcRaven;
            if (_flags & BIRDS_CHICKEN)
                kNames[names++] = s_crcChicken;
            if (names)
                CreateBird(s_lplpCores, static_cast<unsigned int>(s_dwActorCount), kNames[IRand() % names]);
        }
        _fBirthTime -= _fBirthRate;
    }
    for (auto it = _kBirds.GetHead(); it;) {
        CBird *pBird = *it++;
        if (!pBird->Update(s_lplpCores, static_cast<unsigned int>(s_dwActorCount), fDelta))
            DestroyBird(pBird);
    }
    _bGrenadeNotification = false;
    _bBulletHitNotification = false;
    _bFireGunNotification = false;
    _fBirthTime += fDelta;
    return true;
}

void CBirdEmitter::Render(ZeroCamera *pCamera) {}

void CBirdEmitter::GrenadeNotifyAll(const ZeroVector3 &pos) {
    for (auto it = s_birdEmitterList.GetHead(); it; ++it)
        (*it)->GrenadeNotification(pos);
}

void CBirdEmitter::BulletHitNotifyAll(const ZeroVector3 &pos) {
    for (auto it = s_birdEmitterList.GetHead(); it; ++it)
        (*it)->BulletHitNotification(pos);
}

void CBirdEmitter::FireGunNotifyAll(const ZeroVector3 &pos) {
    for (auto it = s_birdEmitterList.GetHead(); it; ++it)
        (*it)->FireGunNotification(pos);
}

static bool WithinReach(const CBirdEmitter &emitter, const ZeroVector3 &pos, float reach) {
    return std::fabs(emitter.posit___.x - pos.x) < emitter.size.x + reach
            && std::fabs(emitter.posit___.z - pos.z) < emitter.size.z + reach;
}

void CBirdEmitter::GrenadeNotification(const ZeroVector3 &pos) {
    if (!WithinReach(*this, pos, 35.0f))
        return;
    _fTimeWithoutNotifications = 0.0f;
    _bGrenadeNotification = true;
    _grenadePos = pos;
}

void CBirdEmitter::BulletHitNotification(const ZeroVector3 &pos) {
    if (!WithinReach(*this, pos, 15.0f))
        return;
    _fTimeWithoutNotifications = 0.0f;
    _bBulletHitNotification = true;
    _bulletHitPos = pos;
}

void CBirdEmitter::FireGunNotification(const ZeroVector3 &pos) {
    if (!WithinReach(*this, pos, 25.0f))
        return;
    _fTimeWithoutNotifications = 0.0f;
    _bFireGunNotification = true;
    _FireGunPos = pos;
}

CBirdEmitter *CBirdEmitter::Create(const ZeroMatrix &kMatrix, const ZeroVector3 &kExtents, CRC crcType, bool hidden) {
    CBirdEmitter *pEmitter = new CBirdEmitter;
    ZeroSphere kSphere;
    static_cast<ZeroMatrix &>(kSphere) = kMatrix;
    kSphere.size = ZeroVector4(kExtents, kExtents.GetLength());
    switch (crcType.crc) {
    case 0xc581eb84: pEmitter->_flags = BIRDS_BUZZARD; break;
    case 0x1a643fd5: pEmitter->_flags = BIRDS_CHICKEN; break;
    case 0xdd8e3713: pEmitter->_flags = BIRDS_RAT; break;
    default: pEmitter->_flags = BIRDS_RAVEN; break;  // 0x15f8c19d
    }
    if (hidden)
        pEmitter->_flags |= BIRDS_HIDDEN;
    pEmitter->Init(kSphere);
    CEffectsManager::Get().AttachEffect(pEmitter);
    return pEmitter;
}

CBird *CBirdEmitter::CreateBird(CCore **lplpCores, unsigned int dwCount, CRC mesh) {
    int *pTotal = TotalOf(mesh);
    if (!pTotal || *pTotal >= (mesh == s_crcChicken ? MAX_CHICKENS : mesh == s_crcBuzzard ? MAX_BUZZARDS : MAX_RAVENS))
        return nullptr;
    ZeroVector3 kPos(posit___);
    if (_bPointEmitter) {
        if (!ValidatePos(lplpCores, dwCount, kPos))
            return nullptr;
    } else {
        int tries = 5;
        do {
            if (!tries--)
                return nullptr;
            const float z = FRandC() * (size.z - BORDER_SIZE), x = FRandC() * (size.x - BORDER_SIZE);
            kPos = ZeroVector3(posit___) + ZeroVector3(right___) * z + ZeroVector3(front___) * x;
        } while (!ValidatePos(lplpCores, dwCount, kPos));
    }
    CLoadSave::_bEnabled = false;
    CBird *pBird = new CBird;
    CLoadSave::_bEnabled = true;
    ++*pTotal;
    pBird->InitInstance(mesh, kPos, this);
    _kBirds.Append(pBird);
    CSceneManager::Get().AddSceneObject(pBird, 4 | CSceneManager::POSED_LATE);
    return pBird;
}

void CBirdEmitter::DestroyBird(CBird *pBird) {
    if (!pBird)
        return;
    CSceneManager::Get().RemoveObject(pBird);
    _kBirds.Remove(pBird);
    if (int *pTotal = TotalOf(pBird->_crcMesh))
        --*pTotal;
    pBird->Release();
}

// Not where the player sees it come, nor next to another bird or a soldier
bool CBirdEmitter::ValidatePos(CCore **lplpCores, unsigned int dwCount, const ZeroVector3 &kPosition) {
    bool bNear = false;
    const bool bSeen = split_screen::Any([&] {
        const ZeroMatrix &kCamera = CameraMatrix();
        const ZeroVector3 kAway = kPosition - ZeroVector3(kCamera.posit___);
        const float distance = kAway.GetLengthSq();
        bNear = bNear || distance < 12100.0f;
        return distance <= 5625.0f && (kAway.GetNormalize() ^ kCamera.front___) >= 0.5f;
    });
    if (!bNear || bSeen)
        return false;
    for (auto it = _kBirds.GetHead(); it; ++it)
        if (((*it)->_pos - kPosition).GetLengthSq() < 6.25f)
            return false;
    for (unsigned int i = 0; i < dwCount; i++) {
        CAIActor *pActor = lplpCores[i]->_pActor;
        if (pActor->_bActive && !pActor->IsOut()
                && (pActor->GetFeetPos() - kPosition).GetLengthSq() < NO_BIRTH_THREAT_DIST * NO_BIRTH_THREAT_DIST)
            return false;
    }
    return true;
}

bool CBirdEmitter::ValidatePos(ZeroList<CCore *> &, const ZeroVector3 &) {
    UNPORTED_RETURN("CBirdEmitter::ValidatePos", bool);  // inlined
}

CBird *CBird::Create(CRC) {
    return new CBird;  // inlined
}

bool CBird::Update(ZeroList<CCore *> &, float) {
    UNPORTED_RETURN("CBird::Update", bool);  // inlined
}

bool CBird::HandleThreats(ZeroList<CCore *> &) {
    UNPORTED_RETURN("CBird::HandleThreats", bool);  // inlined
}

const char *CBirdEmitter::GetDebugName() const {
    return "CBirdEmitter";
}

}  // namespace fswth
