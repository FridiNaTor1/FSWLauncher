#include "fswth/effects/particles/CParticleEmitter.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "fswth/effects/particles/CParticleDesc.h"
#include "fswth/effects/particles/CParticleEffect.h"
#include "fswth/effects/particles/CParticleManager.h"
#include "fswth/effects/particles/CParticleMaterial.h"
#include "fswth/effects/particles/CParticleState.h"
#include "fswth/effects/particles/CParticleWind.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/managers/CBulletManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/utility/CBitStream.h"
#include "platform/prefetch.h"

namespace fswth {

static CParticlePool s_kVisParticles(1024);
static CParticlePool s_kSimParticles(512);
int CParticleEmitter::_nEmitters;

CParticlePool::CParticlePool(int nParticles)
    : _nParticles(0), _nMaxParticles(nParticles), _pParticles(nullptr), _pFirstFreeParticle(nullptr) {}

CParticlePool::~CParticlePool() {
    Cleanup();
}

void CParticlePool::Setup() {
    _nParticles = 0;
    _pParticles = new CParticle[static_cast<size_t>(_nMaxParticles)];
    _pFirstFreeParticle = nullptr;
}

void CParticlePool::Cleanup() {
    delete[] _pParticles;
    _nParticles = 0;
    _pParticles = nullptr;
    _pFirstFreeParticle = nullptr;
}

CParticle *CParticlePool::Allocate() {
    if (_nParticles >= _nMaxParticles)
        return nullptr;
    if (!_pParticles)
        Setup();
    if (CParticle *particle = _pFirstFreeParticle) {
        _pFirstFreeParticle = particle->_pNext;
        _nParticles++;
        return particle;
    }
    return _pParticles + _nParticles++;
}

void CParticlePool::Free(CParticle *pParticle) {
    pParticle->_pNext = _pFirstFreeParticle;
    _pFirstFreeParticle = pParticle;
    _nParticles--;
}

void CParticlePool::FreeList(CParticle *pFirstParticle, CParticle *pLastParticle, int nParticles) {
    if (!pFirstParticle || !pLastParticle)
        return;
    pLastParticle->_pNext = _pFirstFreeParticle;
    _pFirstFreeParticle = pFirstParticle;
    _nParticles -= nParticles;
}

CParticleEmitter::CParticleEmitter(CParticleDesc *pDesc, bool bPhysical)
    : _pDesc(pDesc), _pNestedEmitter(nullptr), _eEnvironmentCollisions(EC_NONE), _fParticleCollisions(0.0f),
      _eAffectedByWindType(WIND_ALL), _fAffectedByWind(1.0f), _fBirthRateFactor(1.0f), _fInheritSpeed(0.0f),
      _bPhysical(bPhysical), _bDie(false), _fAge(0.0f - pDesc->_fDelay), _fRest(0.0f), _kLastPos(0.0f, 0.0f, 0.0f),
      _pFirstParticle(nullptr), _pLastParticle(nullptr), _nParticles(0), _nMaxParticles(0), _bBuilt(false),
      _nSkipRenderings(0), _nMaxSkipRenderings(0) {
    _fStopTime = GetLifeTime();  // inlined
    _nEmitters++;
}

CParticleEmitter::~CParticleEmitter() {
    delete _pNestedEmitter;
    (_bPhysical ? s_kSimParticles : s_kVisParticles).FreeList(_pFirstParticle, _pLastParticle, _nParticles);
    _nEmitters--;
}

void CParticleEmitter::Kill() {
    for (CParticleEmitter *emitter = this; emitter; emitter = emitter->_pNestedEmitter)
        emitter->_bDie = true;
}

void CParticleEmitter::Reset() {
    for (CParticleEmitter *e = this; e; e = e->_pNestedEmitter) {
        e->_bDie = false;
        e->_fAge = 0.0f - e->_pDesc->_fDelay;
        e->_fRest = 0.0f;
        (e->_bPhysical ? s_kSimParticles : s_kVisParticles)
                .FreeList(e->_pFirstParticle, e->_pLastParticle, e->_nParticles);
        e->_nParticles = 0;
        e->_pFirstParticle = nullptr;
        e->_pLastParticle = nullptr;
    }
}

// The time of all births; the descriptor's own when these take longer than a particle lives
float CParticleEmitter::GetLifeTime() {
    const float births = (_pDesc->_nParticles - 1.0f) * _pDesc->_fBirthRate;
    if (!_pDesc->_pFirstState)
        return births;
    return _pDesc->_pFirstState->GetMaxLifetime() > births ? births : _pDesc->_fLifeTime;
}

// Colours go out as bytes; their changes per second lose their sign and fraction that way, as in the original
static void WriteColour(CBitStream &kStream, const ZeroColorValue &c) {
    for (float f : {c.r, c.g, c.b, c.a})
        kStream.WriteI8(static_cast<unsigned char>(static_cast<int>(f)));
}

static ZeroColorValue ReadColour(CBitStream &kStream) {
    float c[4];
    for (float &f : c)
        f = static_cast<float>(kStream.ReadI8());
    return ZeroColorValue(c[0], c[1], c[2], c[3]);
}

void CParticleEmitter::Load(CBitStream *pStream) {
    _eEnvironmentCollisions = static_cast<ECMODE>(pStream->ReadBits(2));
    _fParticleCollisions = pStream->ReadF32();
    _eAffectedByWindType = static_cast<WIND>(pStream->ReadBits(8));
    _fAffectedByWind = pStream->ReadF32();
    _fBirthRateFactor = pStream->ReadF32();
    _fInheritSpeed = pStream->ReadF32();
    _bDie = pStream->ReadBit();
    _fAge = pStream->ReadF32();
    _fRest = pStream->ReadF32();
    _fStopTime = pStream->ReadF32();
    _kLastPos = pStream->ReadVector3();
    // The original leaves the particles out of the emitter's list, so they stay taken from the pool and are never seen
    for (int n = pStream->ReadI16(); n > 0; n--) {
        CParticle lost, *particle = s_kSimParticles.Allocate();
        if (!particle)
            particle = &lost;
        particle->_lIndex = pStream->ReadI16();
        particle->_bNonInteractive = 0;
        particle->_kPosition = pStream->ReadVector3();
        particle->_kVelocity = pStream->ReadVector3();
        particle->_fSize = pStream->ReadF32();
        particle->_lRotation = pStream->ReadI16();
        particle->_lState = pStream->ReadI16();
        particle->_lRotationSpeed = static_cast<int32_t>(pStream->ReadI32());
        particle->_kColor = ReadColour(*pStream);
        particle->_fTimeLeft = pStream->ReadF32();
        particle->_kStateAcceleration = pStream->ReadVector3();
        particle->_fStateSizeDelta = pStream->ReadF32();
        particle->_kStateColorDelta = ReadColour(*pStream);
    }
}

void CParticleEmitter::Save(CBitStream *pStream) {
    pStream->WriteBits(_eEnvironmentCollisions, 2);
    pStream->WriteF32(_fParticleCollisions);
    pStream->WriteBits(static_cast<uint32_t>(_eAffectedByWindType), 8);
    pStream->WriteF32(_fAffectedByWind);
    pStream->WriteF32(_fBirthRateFactor);
    pStream->WriteF32(_fInheritSpeed);
    pStream->WriteBit(_bDie);
    pStream->WriteF32(_fAge);
    pStream->WriteF32(_fRest);
    pStream->WriteF32(_fStopTime);
    pStream->WriteVector3(_kLastPos);
    pStream->WriteI16(static_cast<unsigned short>(_nParticles));
    for (const CParticle *particle = _pFirstParticle; particle; particle = particle->_pNext) {
        pStream->WriteI16(static_cast<unsigned short>(particle->_lIndex));
        pStream->WriteVector3(particle->_kPosition);
        pStream->WriteVector3(particle->_kVelocity);
        pStream->WriteF32(particle->_fSize);
        pStream->WriteI16(particle->_lRotation);
        pStream->WriteI16(particle->_lState);
        pStream->WriteI32(static_cast<uint32_t>(particle->_lRotationSpeed));
        WriteColour(*pStream, particle->_kColor);
        pStream->WriteF32(particle->_fTimeLeft);
        pStream->WriteVector3(particle->_kStateAcceleration);
        pStream->WriteF32(particle->_fStateSizeDelta);
        WriteColour(*pStream, particle->_kStateColorDelta);
    }
}

bool CParticleEmitter::TraceLine(const ZeroVector3 &kStart, const ZeroVector3 &kEnd, ZeroVector3 *pIntersection,
        ZeroVector3 *pNormal) {
    for (CParticle *particle = _pFirstParticle; particle; particle = particle->_pNext) {
        if (!CBulletManager::Get().BulletSphereHit(kStart, kEnd, particle->_fSize * 0.5f, particle->_kPosition,
                nullptr))
            continue;
        if (pIntersection)
            *pIntersection = particle->_kPosition;
        if (pNormal)
            *pNormal = (kEnd - kStart).Normalize();
        return true;
    }
    return false;
}

// Moves the particle on; false when its last state is over
bool CParticleEmitter::UpdateParticleState(CParticle *pParticle, float fDelta) {
    if (fDelta >= pParticle->_fTimeLeft) {
        // Smoke stops sight, so it is part of the simulation. The original takes the picture's stream here for it, too; that
        // one is another on each machine: with the view, and with what a release has to show.
        ZeroRandom &random = _bPhysical ? CRandomManager::Get().GetProjectileRand() : CRandomManager::Get().GetEffectsRand();
        pParticle->_lState++;
        const CParticleState *state = _pDesc->_pFirstState;
        for (int n = pParticle->_lState; state && n > 0; n--)
            state = state->_pNextState;
        if (!state)
            return false;
        float lifetime = state->_fLifetime;
        if (!_pNestedEmitter)
            lifetime = random.GetRandFloat() * state->_fLifetimeDelta + lifetime;
        lifetime = std::max(lifetime, 0.01f);
        fDelta = std::min(fDelta, lifetime);
        pParticle->_fTimeLeft = lifetime;
        const float rate = 1.0f / lifetime;
        const float size = random.GetRandFloat() * state->_fSizeDelta + state->_fSize;
        const float colour = random.GetRandFloat();
        ZeroVector3 &velocity = pParticle->_kVelocity, &acceleration = pParticle->_kStateAcceleration;
        if (state->_eMTT == CParticleState::MTT_ACCELERATION) {
            acceleration = state->_kAcceleration + state->_kAccelerationDelta * random.GetRandFloat();
        } else if (state->_eMTT == CParticleState::MTT_VELOCITY) {
            acceleration = (state->_kTargetVelocity
                    + state->_kTargetVelocityDelta * random.GetRandFloat() - velocity) * rate;
        } else if (state->_eMTT == CParticleState::MTT_VELOCITY_SCALE) {
            acceleration = velocity * ((random.GetRandFloat() * state->_fVelocityScaleDelta
                    + state->_fVelocityScale - 1.0f) * rate);
        } else {
            acceleration.Set(0.0f, 0.0f, 0.0f);
        }
        const ZeroColorValue &c = state->_kColor, &d = state->_kColorDelta, &now = pParticle->_kColor;
        pParticle->_kStateColorDelta.Set((c.r + d.r * colour - now.r) * rate, (c.g + d.g * colour - now.g) * rate,
                (c.b + d.b * colour - now.b) * rate, (c.a + d.a * colour - now.a) * rate);
        pParticle->_fStateSizeDelta = (size - pParticle->_fSize) * rate;
    }
    pParticle->_kPosition += pParticle->_kVelocity * fDelta;
    pParticle->_lRotation = static_cast<unsigned short>(
            pParticle->_lRotation + static_cast<int>(static_cast<float>(pParticle->_lRotationSpeed) * fDelta));
    pParticle->_kVelocity += pParticle->_kStateAcceleration * fDelta;
    ZeroColorValue &c = pParticle->_kColor;
    const ZeroColorValue &d = pParticle->_kStateColorDelta;
    c.Set(d.r * fDelta + c.r, d.g * fDelta + c.g, d.b * fDelta + c.b, d.a * fDelta + c.a);
    pParticle->_fSize = pParticle->_fStateSizeDelta * fDelta + pParticle->_fSize;
    return true;
}

static ZeroVector3 Axis(const ZeroVector4 &v) {
    return ZeroVector3(v.x, v.y, v.z);
}

// Grows the box of the emitter's space, its two corners, around a sphere
static void GrowExtents(ZeroVector3 *pExtents, const ZeroMatrix &kMatrix, const ZeroVector3 &kCentre, float fRadius) {
    const ZeroVector3 d = kCentre - Axis(kMatrix.posit___);
    const float x = d ^ Axis(kMatrix.front___), y = d ^ Axis(kMatrix.up___), z = d ^ Axis(kMatrix.right___);
    pExtents[0].Set(std::min(pExtents[0].x, x - fRadius), std::min(pExtents[0].y, y - fRadius),
            std::min(pExtents[0].z, z - fRadius));
    pExtents[1].Set(std::max(pExtents[1].x, x + fRadius), std::max(pExtents[1].y, y + fRadius),
            std::max(pExtents[1].z, z + fRadius));
}

// bCheat: nobody looks, so the particles of the picture only age; false when the emitter is through
bool CParticleEmitter::Update(const ZeroMatrix &kMatrix, const ZeroVector3 &kSpeed, ZeroVector3 *pExtents, float dt,
        bool bCheat) {
    fsw::PrefetchAll(_pFirstParticle);
    bCheat = bCheat && !_bPhysical;
    ZeroRandom &random = _bPhysical ? CRandomManager::Get().GetProjectileRand()
            : CRandomManager::Get().GetEffectsRand();
    CParticlePool &pool = _bPhysical ? s_kSimParticles : s_kVisParticles;
    if (_nMaxParticles == 0)
        _nMaxParticles = static_cast<int>(random.GetRandFloat() * _pDesc->_nParticlesDelta + _pDesc->_nParticles);
    if (_fAge > _fStopTime || _bDie) {
        if (_nParticles == 0)
            return false;
        _fAge += dt;
        _fRest = 0.0f;
    } else {
        if (_fAge < 0.0f) {
            _fAge = std::min(_fAge + dt, 0.0f);
            _fRest = 0.0f;
            return true;
        }
        const float until = _fBirthRateFactor * dt + _fRest + _fAge;
        for (; until - _fAge > _pDesc->_fBirthRate; _fAge += _pDesc->_fBirthRate) {
            if (_nParticles >= _nMaxParticles || bCheat)
                continue;
            CParticle *particle = pool.Allocate();
            if (!particle)
                continue;
            const CParticleDesc &desc = *_pDesc;
            const auto between = [&random](float delta, float value) { return random.GetRandFloat() * delta + value; };
            const int index = _pLastParticle ? _pLastParticle->_lIndex + 1 : 0;
            if (!_pFirstParticle)
                _pFirstParticle = particle;
            if (_pLastParticle)
                _pLastParticle->_pNext = particle;
            _pLastParticle = particle;
            particle->_pNext = nullptr;
            _nParticles++;
            const float speed = between(desc._fVelocityDelta, desc._fVelocity);
            particle->_lIndex = index & 0x3fffffff;
            particle->_lState = 0xffff;
            particle->_fTimeLeft = 0.0f;
            const ZeroVector3 front = Axis(kMatrix.front___), up = Axis(kMatrix.up___), right = Axis(kMatrix.right___);
            particle->_kPosition = Axis(kMatrix.posit___);
            particle->_kPosition += front * between(desc._kPositionDelta.x, desc._kPosition.x);
            particle->_kPosition += up * between(desc._kPositionDelta.y, desc._kPosition.y);
            particle->_kPosition += right * between(desc._kPositionDelta.z, desc._kPosition.z);
            ZeroVector3 &velocity = particle->_kVelocity;
            velocity = front * between(desc._kDirectionDelta.x, desc._kDirection.x);
            velocity += up * between(desc._kDirectionDelta.y, desc._kDirection.y);
            velocity += right * between(desc._kDirectionDelta.z, desc._kDirection.z);
            if ((velocity ^ velocity) > 0.0f)
                velocity.SetLength(speed);
            else
                velocity.y = speed;
            particle->_kExternalVelocity = kSpeed * _fInheritSpeed;
            particle->_kImpulse.Set(0.0f, 0.0f, 0.0f);
            particle->_fSize = between(desc._fSizeDelta, desc._fSize);
            particle->_lRotation = static_cast<unsigned short>(
                    static_cast<int>(between(desc._fRotationDelta, desc._fRotation) * 4096.0f));
            particle->_lRotationSpeed = static_cast<int32_t>(between(desc._fRotationSpeedDelta,
                    desc._fRotationSpeed) * 4096.0f);
            particle->_kColor.r = between(desc._kColorDelta.r, desc._kColor.r);
            particle->_kColor.g = between(desc._kColorDelta.g, desc._kColor.g);
            particle->_kColor.b = between(desc._kColorDelta.b, desc._kColor.b);
            particle->_kColor.a = between(desc._kColorDelta.a, desc._kColor.a);
            particle->_bNonInteractive = 0;
        }
        _fRest = until - _fAge;
    }
    if (!_pDesc->_pFirstState)
        return false;
    // The age that the nested emitter has with this particle
    const auto nestedAge = [this](const CParticle &particle) {
        float age = 0.0f - particle._fTimeLeft;
        const CParticleState *state = _pDesc->_pFirstState;
        for (int n = particle._lState; state && n >= 0; n--, state = state->_pNextState)
            age += state->_fLifetime;
        return age;
    };
    CParticle *previous = nullptr;
    for (CParticle *particle = _pFirstParticle, *next; particle; particle = next) {
        next = particle->_pNext;
        fsw::PrefetchAll(next);
        ZeroVector3 &position = particle->_kPosition, &external = particle->_kExternalVelocity;
        const ZeroVector3 from = position;
        if (!UpdateParticleState(particle, dt)) {
            if (_pLastParticle == particle)
                _pLastParticle = previous;
            (previous ? previous->_pNext : _pFirstParticle) = next;
            _nParticles--;
            pool.Free(particle);
            continue;
        }
        previous = particle;
        if (bCheat) {
            if (_pNestedEmitter) {
                _pNestedEmitter->_fAge = nestedAge(*particle);
                _pNestedEmitter->Update(kMatrix, kSpeed, pExtents, dt, true);
            }
            particle->_fTimeLeft -= dt;
            continue;
        }
        if (_fAffectedByWind > 0.0f)
            for (auto it = CParticleManager::Get().GetWindList().GetHead(); it; ++it)
                if (_eAffectedByWindType & (*it)->GetType())
                    (*it)->UpdateParticle(particle, _fAffectedByWind);
        position += particle->_kImpulse;
        position += external * dt;
        particle->_kImpulse.Set(0.0f, 0.0f, 0.0f);
        external *= 1.0f - dt;
        if (_fParticleCollisions > 0.0f)
            for (CParticle *other = _pFirstParticle; other; other = other->_pNext) {
                const ZeroVector3 d = position - other->_kPosition;
                const float distance2 = d ^ d;
                if (other == particle || distance2 > particle->_fSize * particle->_fSize
                        + other->_fSize * other->_fSize)
                    continue;
                const float scale = 1.0f / std::sqrt(distance2);
                const ZeroVector3 push = d * scale;
                position += push * (particle->_fSize * scale * _fParticleCollisions * dt);
                other->_kPosition -= push * (other->_fSize * scale * _fParticleCollisions * dt);
            }
        if (_eEnvironmentCollisions == EC_FLAT) {
            const ZeroVector3 to = position;
            const float fall = to.y - from.y;
            if (to.y < 0.0f && fall < 0.0f) {
                position = (to - from) * (from.y / (from.y - to.y)) + from;
                position.y += 0.001f;
                particle->_kImpulse.Set(to.x - position.x, 0.0f - fall + to.y - position.y, to.z - position.z);
                external *= 0.1f;
            }
        } else if (_eEnvironmentCollisions == EC_FULL) {
            const ZeroVector3 to = position, way = to - from;
            CHavokUtils::CCastResult hit(3);
            if ((way ^ way) > 0.001f && CHavokUtils::CastRay(from, to, hit, HK_LAYER_RAYCAST_DEFAULT, 0)) {
                const float into = way ^ hit._kNormal;
                if (into <= 0.0f) {
                    position = hit._kPoint + hit._kNormal * 0.001f;
                    particle->_kImpulse = hit._kNormal * (0.0f - into) + to - position;
                }
            }
        }
        if (_pNestedEmitter) {
            ZeroMatrix matrix = RollMatrix(static_cast<float>(particle->_lRotation) * 3.1415927f * 0.00024414062f);
            matrix.posit___.Set(position.x, position.y, position.z, 1.0f);
            const float far = std::numeric_limits<float>::max();
            ZeroVector3 nested[2] = {ZeroVector3(far, far, far), ZeroVector3(-far, -far, -far)};
            _pNestedEmitter->_fAge = nestedAge(*particle);
            _pNestedEmitter->Update(matrix, kSpeed, pExtents ? nested : nullptr, dt, false);
            if (pExtents && nested[0].x != far) {
                // The nested box counts as a sphere in the world, though its corners are in the particle's space
                const ZeroVector3 half = (nested[1] - nested[0]) * 0.5f;
                GrowExtents(pExtents, kMatrix, nested[0] + half, std::sqrt(half ^ half));
            }
        } else if (pExtents) {
            GrowExtents(pExtents, kMatrix, position, particle->_fSize);
        }
        particle->_fTimeLeft -= dt;
    }
    return true;
}

bool CParticleEmitter::NeedsPreRender() {
    return _pDesc->_pRenderer->GetRenderType() == CParticleRenderer::RENDERTYPE_PRERENDER;
}

bool CParticleEmitter::NeedsRender() {
    return _pDesc->_pRenderer->GetRenderType() == CParticleRenderer::RENDERTYPE_RENDER;
}

bool CParticleEmitter::NeedsPostRender() {
    return _pDesc->_pRenderer->GetRenderType() == CParticleRenderer::RENDERTYPE_POSTRENDER;
}

int CParticle::GetMaxParticles() {
    return s_kVisParticles._nMaxParticles + s_kSimParticles._nMaxParticles;
}

int CParticle::GetActiveParticles() {
    return s_kVisParticles._nParticles + s_kSimParticles._nParticles;
}

void CParticle::Cleanup() {
    s_kVisParticles.Cleanup();
    s_kSimParticles.Cleanup();
}

int CParticleEmitter::GetActiveEmitters() {
    return _nEmitters;  // inlined
}

float CParticleEmitter::GetStopTime() const {
    return _fStopTime;  // inlined
}

float CParticleEmitter::GetBirthRateFactor() const {
    return _fBirthRateFactor;  // inlined
}

void CParticleEmitter::SetBirthRateFactor(float value) {
    _fBirthRateFactor = value;  // inlined
}

void CParticleEmitter::EnableEnvironmentCollisions(ECMODE eMode) {
    _eEnvironmentCollisions = eMode;  // inlined
}

void CParticleEmitter::EnableParticleCollisions(float fEnable) {
    _fParticleCollisions = fEnable;  // inlined
}

void CParticleEmitter::EnableWinds(float fEnable) {
    EnableWindsEx(WIND_ALL, fEnable);  // inlined
}

void CParticleEmitter::EnableWindsEx(WIND eWinds, float fEnable) {
    _eAffectedByWindType = eWinds;  // inlined
    _fAffectedByWind = fEnable;
}

void CParticleEmitter::EnableInheritSpeed(float fEnable) {
    _fInheritSpeed = fEnable;  // inlined
}

const CParticleDesc *CParticleEmitter::GetDesc() const {
    return _pDesc;
}

int CParticleEmitter::GetParticleCount() const {
    return _nParticles;  // inlined
}

// The first one after nullptr
CParticle *CParticleEmitter::GetNextParticle(CParticle *pParticle) {
    return pParticle ? pParticle->_pNext : _pFirstParticle;  // inlined
}

CParticleEmitter *CParticleEmitter::AttachNestedEmitter(CParticleEmitter *pEmitter) {
    return _pNestedEmitter = pEmitter;  // inlined
}

CParticleEmitter *CParticleEmitter::GetNestedEmitter() const {
    return _pNestedEmitter;  // inlined
}

int CParticlePool::GetParticleCount() const {
    return _nParticles;  // inlined
}

int CParticlePool::GetMaxParticleCount() const {
    return _nMaxParticles;  // inlined
}

}  // namespace fswth
