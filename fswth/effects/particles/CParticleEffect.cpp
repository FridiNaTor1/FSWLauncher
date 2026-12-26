#include "fswth/effects/particles/CParticleEffect.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "fswth/effects/particles/CParticleDesc.h"
#include "fswth/effects/particles/CParticleEmitter.h"
#include "fswth/effects/particles/CParticleMaterial.h"
#include "fswth/effects/particles/ParticleSheets.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroSphere.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/ahead.h"
#include "platform/prefetch.h"

namespace fswth {

int CParticleEffect::_nEffects;

CParticleEffect::CParticleEffect()
    : _pRenderGroups(nullptr), _fBirthRateFactor(1.0f), _bBirthRateRange(false), _fBirthRateRangeNear(0.0f),
      _fBirthRateRangeFar(0.0f), _bManualUpdate(false), _bOptimized(false), _kLastPos(0.0f, 0.0f, 0.0f) {
    SetSphereSize(ZeroVector4(1.0f, 1.0f, 1.0f, 1.41f));
    SetHidden(true);
    _nEffects++;
}

CParticleEffect::~CParticleEffect() {
    Ahead::Get().Close();
    Detach();
    _kEmitters.DeleteAll();
    for (CRenderGroup *group = _pRenderGroups, *next; group; group = next) {
        next = group->_pNext;
        delete group;
    }
    _nEffects--;
}

void CParticleEffect::Kill() {
    for (auto it = _kEmitters.GetHead(); it; ++it)
        (*it)->Kill();  // inlined
}

float CParticleEffect::GetLifeTime() {
    float time = 0.0f;
    for (auto it = _kEmitters.GetHead(); it; ++it)
        time = std::max(time, (*it)->GetLifeTime());  // inlined
    return time;
}

CRC CParticleEffect::GetDescCRC() const {
    return _kEmitters.GetFirst() ? _kEmitters.GetFirst()->info->GetDesc()->GetNameCRC() : CRC(0);
}

float CParticleEffect::GetStopTime() const {
    float time = 0.0f;
    for (auto *node = _kEmitters.GetFirst(); node;) {
        const CParticleEmitter *emitter = node->info;
        if (node = node->GetNext(); node)
            fsw::PrefetchAll(node->info);  // (Update wants them next)
        time = std::max(time, emitter->GetStopTime());
    }
    return time;
}

bool CParticleEffect::TraceLine(const ZeroVector3 &kStart, const ZeroVector3 &kEnd, ZeroVector3 *pIntersection,
        ZeroVector3 *pNormal) {
    for (auto it = _kEmitters.GetHead(); it; ++it)
        if ((*it)->TraceLine(kStart, kEnd, pIntersection, pNormal))
            return true;
    return false;
}

void CParticleEffect::EnableOptimization(bool bEnable) {
    _bOptimized = bEnable;
}

void CParticleEffect::EnableEnvironmentCollisions(ECMODE eMode) {
    for (auto it = _kEmitters.GetHead(); it; ++it)
        (*it)->EnableEnvironmentCollisions(eMode);
}

void CParticleEffect::EnableParticleCollisions(float fEnable) {
    for (auto it = _kEmitters.GetHead(); it; ++it)
        (*it)->EnableParticleCollisions(fEnable);
}

void CParticleEffect::EnableWinds(float fEnable) {
    for (auto it = _kEmitters.GetHead(); it; ++it)
        (*it)->EnableWinds(fEnable);
}

void CParticleEffect::EnableWindsEx(WIND eWinds, float fEnable) {
    for (auto it = _kEmitters.GetHead(); it; ++it)
        (*it)->EnableWindsEx(eWinds, fEnable);
}

void CParticleEffect::EnableInheritSpeed(float fEnable) {
    for (auto it = _kEmitters.GetHead(); it; ++it)
        (*it)->EnableInheritSpeed(fEnable);
}

void CParticleEffect::SetMatrix(const ZeroMatrix &kMatrix) {
    SetLocalMatrix(kMatrix);
}

int CParticleEffect::GetPostRenderParticleCount() {
    int count = 0;
    for (auto it = _kPostRenderEmitters.GetHead(); it; ++it)
        count += (*it)->GetParticleCount();
    return count;
}

// Of an emitter with a nested one, only the nested one is drawn. CParticleManager nests them after this call, though,
// so there it is the outer one
void CParticleEffect::AttachEmitter(CParticleEmitter *pEmitter) {
    _kEmitters.Append(pEmitter);
    if (CParticleEmitter *nested = pEmitter->GetNestedEmitter())
        pEmitter = nested;
    if (pEmitter->NeedsPreRender())
        _kPreRenderEmitters.Append(pEmitter);
    else if (pEmitter->NeedsRender())
        _kRenderEmitters.Prepend(pEmitter);
    else if (pEmitter->NeedsPostRender())
        _kPostRenderEmitters.Append(pEmitter);
}

void CParticleEffect::Load(CBitStream *pStream) {
    for (auto it = _kEmitters.GetHead(); it; ++it)
        (*it)->Load(pStream);
}

void CParticleEffect::Save(CBitStream *pStream) {
    for (auto it = _kEmitters.GetHead(); it; ++it)
        (*it)->Save(pStream);
}

void CParticleEffect::Setup() {
    _pRenderGroups = CreateRenderGroup(_kRenderEmitters);
}

void CParticleEffect::Reset() {
    for (auto it = _kEmitters.GetHead(); it; ++it)
        (*it)->Reset();
}

// False when no emitter has anything more to do
bool CParticleEffect::Update(const ZeroMatrix &kCameraMatrix, float dt, bool bUpdateExtents) {
    if (!_kEmitters.GetCount())
        return false;
    UpdateWorldMatrix(true);
    const ZeroVector4 &eye = kCameraMatrix.posit___;
    bool cheat = false;
    if (_bOptimized) {
        const ZeroVector3 way = GetSpherePosition() - eye;
        const ZeroVector4 &front = kCameraMatrix.front___;
        cheat = way.z * front.z + way.y * front.y + front.x * way.x < 0.0f - _LocalMtx.size.w;
    }
    const ZeroVector3 position(_WorldMtx.posit___.x, _WorldMtx.posit___.y, _WorldMtx.posit___.z);
    float factor = _fBirthRateFactor;
    if (_bBirthRateRange) {
        const float distance = (ZeroVector3(eye.x, eye.y, eye.z) - position).GetLength();
        if (distance > _fBirthRateRangeFar)
            factor = 0.0f;
        else if (distance > _fBirthRateRangeNear)
            factor *= 1.0f - (distance - _fBirthRateRangeNear) / (_fBirthRateRangeFar - _fBirthRateRangeNear);
    }
    ZeroVector3 speed(0.0f, 0.0f, 0.0f);
    if ((_kLastPos ^ _kLastPos) > 0.0f && dt > 0.0f)
        speed = (position - _kLastPos) * (1.0f / dt);
    _kLastPos = position;
    const float far = std::numeric_limits<float>::max();
    ZeroVector3 extents[2] = {ZeroVector3(far, far, far), ZeroVector3(-far, -far, -far)};
    bool alive = false;
    for (auto it = _kEmitters.GetHead(); it; ++it) {
        (*it)->SetBirthRateFactor(factor);
        alive |= (*it)->Update(_WorldMtx, speed, bUpdateExtents ? extents : nullptr, dt, cheat);
    }
    if (alive && bUpdateExtents) {
        if (extents[0].x == far)
            SetSphereSize(ZeroVector4(0.0f, 0.0f, 0.0f, 0.0f));
        else
            SetSphereExtents(extents[0], extents[1]);
    }
    return alive;
}

void CParticleEffect::RenderSetup(ZeroRenderItem &) {
    ZeroVideo *video = ZeroVideo::GetVideo();
    const ZeroColor tweak = video->_TweakColor;
    video->_TweakColor = ZeroColor::WHITE;
    video->SetMatrices(&GetIdentityMatrix(), 1);
    ParticleSheets &sheets = ParticleSheets::Get();
    const ParticleSheets::Group *made = sheets.Take(*this, _nSheet);
    const ParticleSheets::Emitters *emitter = _kRenderEmitters.GetFirst();
    for (CRenderGroup *group = _pRenderGroups; group; group = group->_pNext, made++) {
        sheets.Draw(*made, group->_pRenderer->GetMaterial(), emitter, group->_nEmitters);
        for (int i = 0; i < group->_nEmitters; i++)
            emitter = emitter->next;
    }
    video->_TweakColor = tweak;
}

// One group for the neighbours that share a renderer
CParticleEffect::CRenderGroup *CParticleEffect::CreateRenderGroup(ZeroList<CParticleEmitter *> &kEmitters) {
    CRenderGroup *first = nullptr, *last = nullptr;
    for (auto it = kEmitters.GetHead(); it; ++it) {
        CParticleRenderer *renderer = (*it)->GetDesc()->GetRenderer();
        if (last && last->_pRenderer == renderer) {
            last->_nEmitters++;
            continue;
        }
        auto *group = new CRenderGroup();
        group->_pRenderer = renderer;
        (last ? last->_pNext : first) = group;
        last = group;
    }
    return first;
}

void CParticleEffect::PreRender(ZeroCamera *pCamera) {
    for (auto it = _kPreRenderEmitters.GetHead(); it; ++it)
        (*it)->GetDesc()->GetRenderer()->RenderSolid(*it, _WorldMtx, pCamera);
}

void CParticleEffect::Render(ZeroCamera *pCamera) {
    if (!_kRenderEmitters.GetCount())
        return;
    ZeroMatrix matrix = _WorldMtx;
    const ZeroVector3 centre = GetSpherePosition();
    matrix.posit___.Set(centre.x, centre.y, centre.z, 1.0f);
    if (_LocalMtx.VisibilityTest(pCamera, matrix) < 0)
        return;
    int count = 0;
    for (auto it = _kRenderEmitters.GetHead(); it; ++it)
        count += (*it)->GetParticleCount();
    if (count)
        ZeroVideo::GetVideo()->SubmitCallback(*this, 6);
}

void CParticleEffect::PostRender(ZeroCamera *pCamera) {
    for (auto it = _kPostRenderEmitters.GetHead(); it; ++it)
        (*it)->GetDesc()->GetRenderer()->RenderImmediate(*it, _WorldMtx, pCamera->_WorldMtx);
}

int CParticleEffect::GetActiveEffects() {
    return _nEffects;  // inlined
}

float CParticleEffect::GetBirthRateFactor() const {
    return _fBirthRateFactor;  // inlined
}

void CParticleEffect::SetBirthRateFactor(float value) {
    _fBirthRateFactor = value;  // inlined
}

void CParticleEffect::SetBirthRateRange(float fNear, float fFar) {
    _bBirthRateRange = true;  // inlined
    _fBirthRateRangeNear = fNear;
    _fBirthRateRangeFar = fFar;
}

bool CParticleEffect::IsManualUpdate() const {
    return _bManualUpdate;  // inlined
}

void CParticleEffect::SetManualUpdate(bool value) {
    _bManualUpdate = value;  // inlined
}

CParticleEffect::CRenderGroup::CRenderGroup()
    : _pNext(nullptr), _nEmitters(1), _pRenderer(nullptr) {}  // inlined

ZeroRenderItem::ZeroRenderItem() {}  // inlined

}  // namespace fswth
