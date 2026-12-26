#include "fswth/effects/CFly.h"
#include "fswth/libraries/graphic/graphicxb/XBRenderCooky.h"

#include <algorithm>
#include <cmath>

#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/managers/CEffectsManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/split_screen.h"
#include "fswth/sound/CSoundController.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/sound/CSoundSource.h"

namespace fswth {

// The original draws point sprites: 1 / sqrt(25000 + 3000 d2) of the picture's height, but no less than one of its 480
// lines. Here they are quads of that size, for the points of today's graphics chips have limits of their own.
static constexpr float s_fPointScaleA = 25000.0f, s_fPointScaleC = 3000.0f;
ZeroMaterial *CFly::_pMaterial;
CSoundSource *CFly::_pSoundSource;
CSoundController *CFly::_pSoundController;
ZeroList<CFly *> CFly::_kFlies;
ZeroList<CFlyTarget *> CFly::_kDelayedTargets;
ZeroList<CFlyTarget *> CFly::_kTargets;

namespace InsectSwarm {

static float Random() {
    return CRandomManager::Get()._effectsRand.GetRandFloat();
}

ZeroVector3 StartDirection(float up) {
    const float z = Random() - 0.5f, y = Random() - 0.5f, x = Random() - 0.5f;
    return ZeroVector3(x + x, y * 0.1f + up, z + z);
}

void Turn(ZeroVector3 &d, float dt) {
    const auto rotate = [dt](float &a, float &b) {
        const float angle = (Random() - 0.5f) * dt * 6.2831855f, s = std::sin(angle), c = std::cos(angle), old = a;
        a = c * a - s * b;
        b = c * b + s * old;
    };
    rotate(d.z, d.x);
    rotate(d.y, d.z);
    rotate(d.x, d.y);
}

float NewSpeed(float speed, float dt) {
    return (1.0f - dt) * speed + Random() * dt * 5.0f;
}

bool InSight(const ZeroVector3 &position, float distance2) {
    const local_players::Scope nearest(split_screen::GetNearest(position));
    return (position - ZeroVector3(ZeroVideo::GetVideo()->_pCamera->_WorldMtx.posit___)).GetLengthSq() <= distance2;
}

void StopSound(CSoundSource *&source, CSoundController *&controller) {
    if (controller) {
        controller->Stop(true);
        controller->Release();
    }
    controller = nullptr;
    if (source)
        source->Release();
    source = nullptr;
}

// One buzz for all of them, at the nearest
void UpdateSound(CSoundSource *&source, CSoundController *&controller, const ZeroVector3 &position,
        const ZeroVector3 &velocity) {
    const bool start = !source;
    if (start)
        source = CSoundEngine::_pInstance->Get3DSource(SOUNDSOURCEPRIORITY_MEDIUM);
    source->ChangeLocal().posit___ = ZeroVector4(position, 1.0f);
    source->SetVelocity(velocity);
    if (start) {
        source->SetPhysical(false);
        controller = source->PlayControlled(CRC(0x3dacae66));
    }
}

float DotSize(float depth, float distance2, float projection) {
    const float size = 1.0f / std::sqrt(s_fPointScaleA + s_fPointScaleC * distance2);
    return std::max(size, 1.0f / 480.0f) * 2.0f * depth / projection;
}

void Draw(ZeroMaterial *&material, const char *name, const std::vector<Dot> &dots) {
    ZeroVideo *video = ZeroVideo::GetVideo();
    if (!material) {
        material = video->CreateMaterial(ZeroMaterialDesc(CalcLowerCRC(name), AttribData(0xf0), 0, nullptr, 0));
        material->SetStateGroup(ZeroStateGroup::Create(0xf0, nullptr, g_TexStatesVColor, nullptr, nullptr, nullptr));
    }
    ZeroRenderDescriptor desc;
    desc.format = 0x10;
    desc.primitive = ZERO_PRIMITIVE_QUADLIST;
    desc.vertexCount = static_cast<unsigned int>(dots.size() * 4) & 0x1ffff;
    ZeroVertexRecord record;
    desc.Lock(9, record);
    XBRenderCookie &cookie = XBRenderCookie::BeginElements(desc, 4);
    const ZeroMatrix &camera = video->_pCamera->_WorldMtx;
    for (const Dot &dot : dots) {
        cookie.AddElement(dot.owner, 0);
        const ZeroVector3 way = dot.position - ZeroVector3(camera.posit___);
        const float half = 0.5f * DotSize(way ^ camera.front___, way.GetLengthSq(), video->_mProjMatrix.up___.y);
        const ZeroVector3 right = ZeroVector3(camera.right___) * half, up = ZeroVector3(camera.up___) * half;
        const ZeroColor colour(0, 0, 0, static_cast<unsigned char>(static_cast<int>(dot.alpha * 127.0f)));
        for (const ZeroVector3 &corner : {up - right, up + right, right - up, -up - right}) {
            record.AddVertexPos(dot.position + corner);
            record.AddVertexColor(colour);
        }
    }
    desc.Unlock();
    video->SetMatrices(&GetIdentityMatrix(), 1);
    video->Render(desc, material);
}

}  // namespace InsectSwarm

CFlyTarget::CFlyTarget(const ZeroVector3 &kPosition, int nMaxFlies, float fDelay, float fLifetime)
    : CFlyTarget(GetIdentityMatrix(), ZeroVector3(4.0f, 4.0f, 4.0f), nMaxFlies, fDelay, fLifetime) {
    _kMatrix.posit___ = ZeroVector4(kPosition, 1.0f);
}

CFlyTarget::CFlyTarget(const ZeroMatrix &kMatrix, const ZeroVector3 &kExtents, int nMaxFlies, float fDelay,
        float fLifetime)
    : _kMatrix(kMatrix), _kExtents(kExtents), _fTime(0.0f), _fDelay(fDelay), _fLifetime(fLifetime),
      _nMaxFlies(nMaxFlies), _nFlies(0) {}  // inlined

void CFly::CreateTarget(const ZeroVector3 &kPosition, int nMaxFlies, float fDelay, float fLifetime) {
    _kDelayedTargets.Append(new CFlyTarget(kPosition, nMaxFlies, fDelay, fLifetime));
}

void CFly::CreateTarget(const ZeroMatrix &kMatrix, const ZeroVector3 &kExtents, int nMaxFlies, float fDelay,
        float fLifetime) {
    _kDelayedTargets.Append(new CFlyTarget(kMatrix, kExtents, nMaxFlies, fDelay, fLifetime));
}

void CFly::CreateFlies(int nMaxFlies) {
    if (_kFlies.GetCount() >= nMaxFlies || !_kTargets.GetCount())
        return;
    ZeroRandom &kRand = CRandomManager::Get()._effectsRand;
    auto it = _kTargets.GetHead();
    for (unsigned int n = kRand.GetRand() % static_cast<unsigned int>(_kTargets.GetCount()); n; --n)
        ++it;
    CFlyTarget *pTarget = *it;
    const ZeroVector3 kCentre(pTarget->_kMatrix.posit___);
    if (pTarget->_nFlies == pTarget->_nMaxFlies || !InsectSwarm::InSight(kCentre, 2401.0f))
        return;
    const float z = kRand.GetRandFloat() * 36.0f - 18.0f, y = kRand.GetRandFloat() * 9.0f;
    const float x = kRand.GetRandFloat() * 36.0f - 18.0f;
    CFly *pFly = new CFly(pTarget, kCentre + ZeroVector3(x, y, z));
    if (pTarget->_fDelay > 0.0f) {
        pTarget->_fTime = 0.0f;
        _kTargets.Remove(pTarget);
        _kDelayedTargets.Append(pTarget);
    }
    CEffectsManager::Get().AttachEffect(pFly);
}

CFly::CFly(CFlyTarget *pTarget, const ZeroVector3 &kPos)
    : _pTarget(pTarget), _kPos(kPos), _fSpeed(0.0f), _fTime(0.0f) {
    if (pTarget)
        ++pTarget->_nFlies;
    _kDirection = InsectSwarm::StartDirection(0.0f);
    _kFlies.Append(this);
}

CFly::~CFly() {
    _kFlies.Remove(this);
    if (_pTarget)
        --_pTarget->_nFlies;
}

bool CFly::Update(float dt) {
    if (!InsectSwarm::InSight(_kPos, 2500.0f) || _fTime < 0.0f)
        return false;
    InsectSwarm::Turn(_kDirection, dt);
    if (_pTarget) {
        const ZeroMatrix &m = _pTarget->_kMatrix;
        const ZeroVector3 &kExtents = _pTarget->_kExtents;
        ZeroVector3 kAway = _kPos - ZeroVector3(m.posit___);
        const ZeroVector3 kInside((kAway ^ m.front___) / kExtents.x, (kAway ^ m.up___) / kExtents.y,
                (kAway ^ m.right___) / kExtents.z);
        const float fOut = kInside.GetLength();
        kAway.Normalize();
        if (fOut > 1.0f)
            _kDirection -= kAway * 0.5f;
        else if (fOut > 0.5f)
            _kDirection -= kAway * (fOut * 2.0f - 1.0f);
        if (kAway.y < 0.5f)
            _kDirection.y -= (kAway.y - 0.5f) * 2.0f;
    }
    _kDirection.Normalize();
    _kPos += _kDirection * _fSpeed * dt;
    _fSpeed = InsectSwarm::NewSpeed(_fSpeed, dt);
    _fTime += _pTarget ? dt : -dt;
    // Enough of them: one flies off
    if (_pTarget && _pTarget->_nFlies == _pTarget->_nMaxFlies && _pTarget->_fTime > 5.0f) {
        _kDirection.y += 1.0f;
        --_pTarget->_nFlies;
        _pTarget = nullptr;
    }
    return true;
}

void CFly::UpdateData(float dt) {
    for (auto it = _kDelayedTargets.GetHead(); it;) {
        CFlyTarget *pTarget = *it++;
        const float fTime = pTarget->_fTime;
        pTarget->_fTime += dt;
        if (fTime > pTarget->_fDelay) {
            _kDelayedTargets.Remove(pTarget);
            _kTargets.Append(pTarget);
        }
    }
    for (auto it = _kTargets.GetHead(); it;) {
        CFlyTarget *pTarget = *it++;
        if (pTarget->_fLifetime == 0.0f || (pTarget->_fLifetime -= dt) > 0.0f)
            continue;
        for (auto kFly = _kFlies.GetHead(); kFly; ++kFly)
            if ((*kFly)->_pTarget == pTarget) {
                (*kFly)->_fTime = 5.0f;
                (*kFly)->_pTarget = nullptr;
            }
        _kTargets.Remove(pTarget);
        delete pTarget;
    }
}

void CFly::StopSound() {
    InsectSwarm::StopSound(_pSoundSource, _pSoundController);
}

void CFly::UpdateSound(ZeroCamera *pCamera) {
    const ZeroVector3 kCamera(pCamera->_WorldMtx.posit___);
    const CFly *pBest = nullptr;
    float fBest = 0.0f;
    for (auto it = _kFlies.GetHead(); it; ++it)
        if (const float fDistance = ((*it)->_kPos - kCamera).GetLengthSq(); !pBest || fDistance < fBest) {
            pBest = *it;
            fBest = fDistance;
        }
    if (pBest)
        InsectSwarm::UpdateSound(_pSoundSource, _pSoundController, pBest->_kPos, pBest->_kDirection);
    else
        StopSound();
}

void CFly::Render(ZeroCamera *pCamera) {}

void CFly::RenderAll(ZeroCamera *pCamera) {
    UpdateSound(pCamera);
    std::vector<InsectSwarm::Dot> dots;
    for (auto it = _kFlies.GetHead(); it; ++it)
        dots.push_back({(*it)->_kPos, std::min((*it)->_fTime * 0.2f, 1.0f), &**it});
    if (!dots.empty())
        InsectSwarm::Draw(_pMaterial, "Fly", dots);
}

void CFly::Cleanup() {
    if (_pMaterial)
        _pMaterial->Release();
    _pMaterial = nullptr;
    _kTargets.DeleteAll();
    _kDelayedTargets.DeleteAll();
    StopSound();
}

}  // namespace fswth
