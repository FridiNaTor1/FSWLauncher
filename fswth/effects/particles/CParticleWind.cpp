#include "fswth/effects/particles/CParticleWind.h"

#include <algorithm>
#include <cmath>

#include "fswth/debug/DebugDraw.h"
#include "fswth/effects/particles/CParticleEffect.h"
#include "fswth/effects/particles/CParticleEmitter.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/runtime/unported.h"
#include "fswth/sound/CSoundController.h"
#include "fswth/sound/CSoundCue.h"
#include "fswth/sound/CSoundEngine.h"

namespace fswth {

static constexpr float TURN = 6.2831855f;

int CParticleWind::_nWinds;

void CParticleDirectionalWind::UpdateParticle(CParticle *pParticle, float fScale) const {
    pParticle->_kExternalVelocity += _kDirection * fScale;
}

CParticleAmbientWind::CParticleAmbientWind(float fFocusAngle, float fAngleVariance, float fMinSpeed, float fMaxSpeed,
        float fSpeedVariance, float fGustFrequency)
    : CParticleDirectionalWind(ZeroVector3(0.0f, 0.0f, 0.0f)), _fMinSpeed(fMinSpeed), _fMaxSpeed(fMaxSpeed),
      _fFocusAngle(fFocusAngle), _fAngleSpeedVariance(fAngleVariance), _fAccelerationVariance(fSpeedVariance),
      _fGustFrequency(fGustFrequency), _fAge(0.0f), _fAngle(fFocusAngle), _fAngleSpeed(fAngleVariance),
      _bDisableSound(false), _pSoundController(nullptr) {
    _eType = WIND_AMBIENT;
    _fSpeed = (_fMaxSpeed - _fMinSpeed) * GetRand() + _fMinSpeed;
    _fAcceleration = GetRand() * _fAccelerationVariance;
    _fNextGust = (GetRandPivot() * 0.1f + 1.0f) * _fGustFrequency;
    UpdateSound();
}

CParticleAmbientWind::~CParticleAmbientWind() {
    if (_pSoundController)
        _pSoundController->Release();
    _pSoundController = nullptr;
}

float CParticleAmbientWind::GetRand() {
    return CRandomManager::Get().GetProjectileRand().GetRandFloat();
}

float CParticleAmbientWind::GetRandPivot() {
    const float f = GetRand() - 0.5f;
    return f + f;
}

float CParticleAmbientWind::GetAngleDiff(float fAngle1, float fAngle2) {
    const auto angle = static_cast<float>(std::fmod(fAngle1 - fAngle2, static_cast<double>(TURN)));
    return angle < 3.1415927f ? angle : TURN - angle;
}

bool CParticleAmbientWind::Update(float dt) {
    _fNextGust -= dt;
    if (_fNextGust < 0.0f) {
        _fNextGust = (GetRandPivot() * 0.1f + 1.0f) * _fGustFrequency + _fNextGust;
        _fAngleSpeed = GetRandPivot() + _fAngleSpeed;
        _fAcceleration = GetRandPivot() + _fAcceleration;
        _fSpeed = GetRandPivot() * _fMaxSpeed * 0.2f + _fSpeed;
    }
    _fAngleSpeed = GetAngleDiff(_fFocusAngle, _fAngle) * dt * 0.25f + _fAngleSpeed;
    const float swing = GetRandPivot() * 5.0f;
    _fAngleSpeed = (std::cos(_fAge) + swing) * _fAngleSpeedVariance * dt + _fAngleSpeed;
    _fAngleSpeed = std::clamp(_fAngleSpeed, -0.25f, 0.25f);
    _fAcceleration = GetRandPivot() * _fAccelerationVariance * dt + _fAcceleration -
                     _fAccelerationVariance * _fSpeed * dt * 0.1f;
    _fAcceleration = std::clamp(_fAcceleration, -0.1f, 0.1f);
    _fAngle = static_cast<float>(std::fmod(_fAngleSpeed * dt + _fAngle, static_cast<double>(TURN)));
    _fSpeed = std::min(std::max(_fAcceleration * dt + _fSpeed, _fMinSpeed), _fMaxSpeed);
    const float edge = (_fMaxSpeed - _fMinSpeed) * 0.2f;
    if (_fSpeed < _fMinSpeed + edge)
        _fAcceleration = (_fSpeed - _fMinSpeed) * (1.0f / edge) * dt + _fAcceleration;
    else if (_fSpeed > _fMaxSpeed - edge)
        _fAcceleration = _fAcceleration - (_fMaxSpeed - _fSpeed) * (1.0f / edge) * dt;
    _kDirection.Set(std::cos(_fAngle), 0.0f, std::sin(_fAngle));
    _kDirection *= _fSpeed * 0.1f;
    _fAge += dt;
    UpdateSound();
    return true;
}

void CParticleAmbientWind::DebugRender(ZeroCamera *) {
    const ZeroColor kWhite(255, 255, 255, 0xe1), kYellow(255, 255, 0, 0xe1);
    const auto degrees = [](float fAngle) { return static_cast<int>(fAngle * 57.29578f); };
    Debug::Printf(kWhite, "[AmbientWind]");
    Debug::Printf(kYellow, "Direction: %d(%d)", degrees(_fAngle), degrees(_fFocusAngle));
    Debug::Printf(kYellow, "Strength: %1.2f", static_cast<double>(_fSpeed / _fMaxSpeed));
    Debug::Printf(kYellow, "Next Gust: %.1fs", static_cast<double>(_fNextGust));
}

void CParticleAmbientWind::UpdateSound() {
    if (_bDisableSound)
        return;
    if (_pSoundController) {
        if (CSoundCue *cue = _pSoundController->GetCue())
            cue->SetParameter("wind_strength", std::clamp(_fSpeed / _fMaxSpeed, 0.0f, 1.0f));
    } else if (CSoundEngine *engine = CSoundEngine::_pInstance; engine && engine->GetStreamLoad() < 0.5f) {
        _pSoundController = engine->InternalPlayControlled(engine->_p2DSoundSource, CRC(static_cast<int>(0xdf3e9c7e)));
        _bDisableSound = !_pSoundController;
    }
}

CParticleExplosionWind::CParticleExplosionWind(const ZeroVector3 &kPosition, float fRadius, float fLifetime)
    : _kPosition(kPosition), _fRadius(fRadius), _fAgedRadius(fRadius), _fAgedRadiusSq(fRadius * fRadius),
      _fLifetime(fLifetime), _fAge(0.0f) {
    _eType = WIND_EXPLOSION;
}

bool CParticleExplosionWind::Update(float dt) {
    if (_fAge >= _fLifetime)
        return false;
    _fAgedRadius = (1.0f - _fAge / _fLifetime) * _fRadius;
    _fAgedRadiusSq = _fAgedRadius * _fAgedRadius;
    _fAge += dt;
    return true;
}

void CParticleExplosionWind::UpdateParticle(CParticle *pParticle, float fScale) const {
    if (pParticle->_bNonInteractive)
        return;
    const ZeroVector3 d = pParticle->_kPosition - _kPosition;
    const float distance2 = d ^ d;
    if (distance2 > _fAgedRadiusSq)
        return;
    const float distance = std::sqrt(distance2);
    pParticle->_kExternalVelocity += d * (1.0f / distance) * (_fAgedRadius - distance) * fScale * 0.2f;
}

CParticleTunnelWind::CParticleTunnelWind(const ZeroVector3 &kStart, const ZeroVector3 &kEnd, float fRadius,
        const ZeroVector3 &kDirection, float fTimeVariant, float fLifetime, CParticleTunnelWind::MODE eMode)
    : _kStart(kStart), _kEnd(kEnd), _fRadius(fRadius), _fAgedRadius(fRadius), _fAgedRadiusSq(fRadius * fRadius),
      _kDirection(kDirection), _fTimeVariant(fTimeVariant), _fMaxSpeed(kDirection.GetLength()), _fAge(0.0f),
      _fLifetime(fLifetime), _eMode(eMode) {
    _eType = WIND_TUNNEL;
}

bool CParticleTunnelWind::Update(float dt) {
    if (_fTimeVariant > 0.0f) {
        ZeroRandom &random = CRandomManager::Get().GetEffectsRand();
        float wind = _kDirection.GetLength();
        if (random.GetRandFloat() < 1.0f / _fTimeVariant * (9.0f - wind) * dt * 0.22222222f) {
            const float f = random.GetRandCentered();
            wind = wind * 0.25f + (std::fabs(f) * f + 1.0f) * 0.5f * _fMaxSpeed * 0.75f;
        }
        _kDirection.Normalize();
        _kDirection *= wind;
    }
    if (_fLifetime == 0.0f)  // as long as its maker has it
        return GetRefCount() > 1;
    if (_fAge >= _fLifetime)
        return false;
    const float left = 1.0f - _fAge / _fLifetime;
    _fAgedRadius = _fRadius * left * left * left;
    _fAgedRadiusSq = _fAgedRadius * _fAgedRadius;
    _fAge += dt;
    return true;
}

// The way from the line between the two ends to a place, and where along the line from kEnd (0) to kStart (1); false
// next to the ends
static bool FromAxis(const ZeroVector3 &kStart, const ZeroVector3 &kEnd, const ZeroVector3 &kPosition,
    ZeroVector3 &kWay,
        float &fAlong) {
    const ZeroVector3 axis = kStart - kEnd;
    const float length2 = axis ^ axis, along = (kPosition - kEnd) ^ axis;
    if (!(along >= 0.0f && along <= length2))
        return false;
    fAlong = along / length2;
    kWay = kPosition - (kEnd + axis * fAlong);
    return true;
}

void CParticleTunnelWind::UpdateParticle(CParticle *pParticle, float fScale) const {
    ZeroVector3 way;
    float along;
    if (!FromAxis(_kStart, _kEnd, pParticle->_kPosition, way, along))
        return;
    const float distance2 = way ^ way;
    if (distance2 > _fAgedRadiusSq)
        return;
    const float distance = std::sqrt(distance2);
    const float strength = (1.0f - distance / _fAgedRadius) * fScale * 0.2f;
    ZeroVector3 wind = _kDirection;
    if (_eMode == MODE_ATTRACT)
        wind -= way * (1.0f / distance);
    else if (_eMode == MODE_REPELL)
        wind += way * (1.0f / distance);
    else if (_eMode != MODE_SIMPLE)
        return;
    pParticle->_kExternalVelocity += wind * strength;
}

// Two circles of 20 corners with a line between each two
static void DrawTube(const ZeroVector3 &kStart, const ZeroVector3 &kEnd, const ZeroVector3 &kAxis, float fRadius) {
    const ZeroVector3 b = kAxis % ZeroVector3(1.0f, 0.0f, 0.0f), a = kAxis % b;
    ZeroVector3 last;
    for (int i = 0; i <= 20; i++) {
        const float fAngle = static_cast<float>(i) * 0.05f * TURN;
        const ZeroVector3 corner = a * (std::cos(fAngle) * fRadius) + b * (std::sin(fAngle) * fRadius);
        if (i > 0) {
            Debug::Line(kStart + last, kStart + corner, ZeroColor::WHITE, false);
            Debug::Line(kEnd + last, kEnd + corner, ZeroColor::WHITE, false);
        }
        if (i < 20)
            Debug::Line(kStart + corner, kEnd + corner, ZeroColor::WHITE, false);
        last = corner;
    }
}

// The original first updates the wind by no time; that takes random numbers from the game and nothing here needs it
void CParticleTunnelWind::DebugRender(ZeroCamera *) {
    DrawTube(_kStart, _kEnd, (_kStart - _kEnd).GetNormalize(), _fAgedRadius);
}

CParticleHelicopterWind::CParticleHelicopterWind(const ZeroVector3 &kStart, const ZeroVector3 &kEnd, float fRadius)
    : _kStart(kStart), _kEnd(kEnd), _bDirectionDirty(true), _kDirection(0.0f, 0.0f, 1.0f), _fHeight(0.0f),
      _fRadius(fRadius), _fRadiusSq(fRadius * fRadius) {
    _eType = WIND_TUNNEL;
}

bool CParticleHelicopterWind::Update(float) {
    if (_bDirectionDirty) {
        _kDirection = (_kEnd - _kStart).GetNormalize();
        _bDirectionDirty = false;
        _fHeight = (_kEnd - _kStart).GetLength();
    }
    return GetRefCount() > 1;
}

// Down in the middle, out along the ground, up outside and in again at the top
void CParticleHelicopterWind::UpdateParticle(CParticle *pParticle, float fScale) const {
    ZeroVector3 way;
    float height;
    if (!FromAxis(_kStart, _kEnd, pParticle->_kPosition, way, height))
        return;
    const float distance2 = way ^ way, size = pParticle->_fSize;
    if (distance2 > _fRadiusSq || distance2 <= 0.01f || size > 10.0f)
        return;
    if (size > 3.0f)
        fScale = (10.0f - size) * fScale * 0.14285715f;
    const float distance = std::sqrt(distance2) / _fRadius, scale = fScale * 0.2f;
    const ZeroVector3 out = way * (1.0f / std::sqrt(distance2));
    ZeroVector3 &velocity = pParticle->_kExternalVelocity;
    if (height < 0.4f) {
        if (distance >= 0.8f) {
            velocity -= _kDirection * (_fHeight * 2.0f * scale);
        } else {
            velocity += out * (_fRadius * scale * ((0.8f - distance) * 1.25f));
            velocity -= _kDirection * (0.1f * scale * distance);
        }
    } else if (distance >= 0.8f) {
        velocity -= out * (_fRadius * 2.0f * scale);
    } else if (height > 0.6f) {
        velocity += _kDirection * (_fHeight * 4.0f * scale);
    }
}

void CParticleHelicopterWind::DebugRender(ZeroCamera *) {
    Update(0.0f);
    DrawTube(_kStart, _kEnd, -_kDirection, _fRadius);
}

void CParticleHelicopterWind::SetEnd(const ZeroVector3 &value) {
    _kEnd = value;  // inlined
    _bDirectionDirty = true;
}

const ZeroVector3 &CParticleHelicopterWind::GetStart() const {
    return _kStart;  // inlined
}

const ZeroVector3 &CParticleHelicopterWind::GetEnd() const {
    return _kEnd;  // inlined
}

void CParticleTunnelWind::Restart() {
    _fAge = 0.0f;  // inlined
}

CParticleTunnelWind::MODE CParticleTunnelWind::GetMode() const {
    return _eMode;  // inlined
}

void CParticleTunnelWind::SetStart(const ZeroVector3 &value) {
    _kStart = value;  // inlined
}

void CParticleTunnelWind::SetEnd(const ZeroVector3 &value) {
    _kEnd = value;  // inlined
}

void CParticleTunnelWind::SetDirection(const ZeroVector3 &value) {
    _kDirection = value;  // inlined
}

const ZeroVector3 &CParticleTunnelWind::GetStart() const {
    return _kStart;  // inlined
}

const ZeroVector3 &CParticleTunnelWind::GetEnd() const {
    return _kEnd;  // inlined
}

const ZeroVector3 &CParticleTunnelWind::GetDirection() const {
    return _kDirection;  // inlined
}

CParticleDirectionalWind::CParticleDirectionalWind(const ZeroVector3 &kDirection)
    : _kDirection(kDirection) {
    _eType = WIND_DIRECTIONAL;  // inlined
}

const ZeroVector3 &CParticleDirectionalWind::GetDirection() const {
    return _kDirection;  // inlined
}

int CParticleWind::GetActiveWinds() {
    return _nWinds;  // inlined
}

WIND CParticleWind::GetType() const {
    return _eType;  // inlined
}

CParticleWind::CParticleWind() : _eType(WIND_NONE) {
    _nWinds++;  // inlined
}

CParticleWind::~CParticleWind() {
    _nWinds--;
}

bool CParticleWind::Update(float) {
    return true;
}

void CParticleWind::DebugRender(ZeroCamera *) {}

void CParticleHelicopterWind::SetStart(const ZeroVector3 &kStart) {
    _kStart = kStart;
    _bDirectionDirty = true;
}

}  // namespace fswth
