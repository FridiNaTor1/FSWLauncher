#include "fswth/effects/CGnat.h"

#include <algorithm>

#include "fswth/effects/CFly.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/managers/CEffectsManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/runtime/unported.h"

namespace fswth {

float CGnat::_fLocalDistance = 4.0f;
float CGnat::_fSeparateStrength = 1.0f;
float CGnat::_fAlignStrength = 1.0f;
float CGnat::_fCohesStrength = 0.5f;
ZeroMaterial *CGnat::_pMaterial;
CSoundSource *CGnat::_pSoundSource;
CSoundController *CGnat::_pSoundController;
ZeroList<CGnat *> CGnat::_kGnats;
ZeroList<CGnatPosition *> CGnat::_kDelayedEmitters;
ZeroList<CGnatPosition *> CGnat::_kEmitters;

// inlined
CGnatPosition::CGnatPosition(const ZeroMatrix &kMatrix, const ZeroVector3 &kExtents, int nMaxGnats, float fDelay)
    : _kMatrix(kMatrix), _kExtents(kExtents), _fTime(0.0f), _fDelay(fDelay), _nMaxGnats(nMaxGnats), _nGnats(0) {}

void CGnat::CreateEmitter(const ZeroMatrix &kMatrix, const ZeroVector3 &kExtents, int nMaxGnats, float fDelay) {
    _kDelayedEmitters.Append(new CGnatPosition(kMatrix, kExtents, nMaxGnats, fDelay));
}

void CGnat::CreateGnats(int nMaxGnats) {
    if (_kGnats.GetCount() >= nMaxGnats || !_kEmitters.GetCount())
        return;
    ZeroRandom &kRand = CRandomManager::Get()._effectsRand;
    auto it = _kEmitters.GetHead();
    for (unsigned int n = kRand.GetRand() % static_cast<unsigned int>(_kEmitters.GetCount()); n; --n)
        ++it;
    CGnatPosition *pEmitter = *it;
    const ZeroMatrix &m = pEmitter->_kMatrix;
    if (pEmitter->_nMaxGnats == pEmitter->_nGnats || !InsectSwarm::InSight(ZeroVector3(m.posit___), 2401.0f))
        return;
    if (!pEmitter->_nGnats) {
        // The first of a swarm chooses its place in the box
        const float z = (kRand.GetRandFloat() - 0.5f) * pEmitter->_kExtents.z;
        const float x = (kRand.GetRandFloat() - 0.5f) * pEmitter->_kExtents.x;
        pEmitter->_SpawnPos = m.TransformVector(ZeroVector3(x, 0.0f, z));
    }
    const float z = kRand.GetRandFloat() - 0.5f, y = kRand.GetRandFloat(), x = kRand.GetRandFloat() - 0.5f;
    CGnat *pGnat = new CGnat(pEmitter, pEmitter->_SpawnPos + ZeroVector3(x, y, z));
    if (pEmitter->_fDelay > 0.0f) {
        pEmitter->_fTime = 0.0f;
        _kEmitters.Remove(pEmitter);
        _kDelayedEmitters.Append(pEmitter);
    }
    CEffectsManager::Get().AttachEffect(pGnat);
}

CGnat::CGnat(CGnatPosition *pEmitter, const ZeroVector3 &kPos)
    : _pEmitter(pEmitter), _kPos(kPos), _kDirection(InsectSwarm::StartDirection(0.6f)), _fSpeed(0.0f), _fTime(0.0f),
      _fGround(kPos.y) {
    _kGnats.Append(this);
    ++_pEmitter->_nGnats;
}

CGnat::~CGnat() {
    --_pEmitter->_nGnats;
    _kGnats.Remove(this);
}

void CGnat::FollowSoldiers() {
    UNPORTED("CGnat::FollowSoldiers");  // never called
}

bool CGnat::GetLocalGnats(ZeroList<CGnat *> &kList) {
    CGnat *lplpGnats[161];
    const int numGnats = GetLocalGnats(lplpGnats, 161);
    for (int i = 0; i < numGnats; ++i)
        kList.Append(lplpGnats[i]);
    return numGnats > 0;
}

// The nearest comes first, however far it is
int CGnat::GetLocalGnats(CGnat **lplpOutGnats, int buffSize) {
    CGnat *pBest = nullptr;
    float fBest = 0.0f;
    for (auto it = _kGnats.GetHead(); it; ++it) {
        if (*it == this)
            continue;
        const float fDistance = ((*it)->_kPos - _kPos).GetLengthSq();
        if (!pBest || fDistance < fBest) {
            pBest = *it;
            fBest = fDistance;
        }
    }
    if (!pBest)
        return -1;
    lplpOutGnats[0] = pBest;
    int n = 1;
    for (auto it = _kGnats.GetHead(); it && n != buffSize; ++it)
        if (*it != this && *it != pBest && ((*it)->_kPos - _kPos).GetLengthSq() <= _fLocalDistance * _fLocalDistance)
            lplpOutGnats[n++] = *it;
    return n;
}

static int ToArray(ZeroList<CGnat *> &kList, CGnat **lplpGnats, int size) {
    int n = 0;
    for (auto it = kList.GetHead(); it && n < size; ++it)
        lplpGnats[n++] = *it;
    return n;
}

void CGnat::Separate(ZeroList<CGnat *> &kList) {
    CGnat *lplpGnats[161];
    Separate(lplpGnats, ToArray(kList, lplpGnats, 161));
}

// Only the nearest counts: a quarter of a metre is what it keeps
void CGnat::Separate(CGnat **lplpGnats, int numGnats) {
    if (numGnats <= 0)
        return;
    ZeroVector3 kVector = lplpGnats[0]->_kPos - _kPos;
    const float fDistance = kVector.GetLength();
    kVector.SetLength(_fSeparateStrength * std::clamp(fDistance / _fLocalDistance, 0.05f, 0.1f));
    if (fDistance < 0.25f)
        _kDirection -= kVector;
    else if (fDistance > 0.25f)
        _kDirection += kVector;
}

void CGnat::Align(ZeroList<CGnat *> &kList) {
    CGnat *lplpGnats[161];
    Align(lplpGnats, ToArray(kList, lplpGnats, 161));
}

void CGnat::Align(CGnat **lplpGnats, int numGnats) {
    ZeroVector3 kVector;
    for (int i = 0; i < numGnats; ++i)
        kVector += lplpGnats[i]->_kDirection;
    const float fLength = kVector.GetLength();
    if (fLength != 0.0f)
        _kDirection += kVector * (1.0f / fLength * _fAlignStrength * 0.05f);
}

void CGnat::Cohes(ZeroList<CGnat *> &kList) {
    CGnat *lplpGnats[161];
    if (kList.GetCount())
        Cohes(lplpGnats, ToArray(kList, lplpGnats, 161));
}

// Towards the middle of the box around the others
void CGnat::Cohes(CGnat **lplpGnats, int numGnats) {
    ZeroVector3 kMin(3.4028235e+38f, 3.4028235e+38f, 3.4028235e+38f);
    ZeroVector3 kMax(-3.4028235e+38f, -3.4028235e+38f, -3.4028235e+38f);
    for (int i = 0; i < numGnats; ++i)
        for (int j = 0; j < 3; ++j) {
            kMin[j] = std::min(kMin[j], lplpGnats[i]->_kPos[j]);
            kMax[j] = std::max(kMax[j], lplpGnats[i]->_kPos[j]);
        }
    const ZeroVector3 kVector = (kMax - kMin) * 0.5f + kMin - _kPos;
    const float fLength = kVector.GetLength();
    if (fLength != 0.0f)
        _kDirection += kVector * (1.0f / fLength * 0.05f * _fCohesStrength);
}

bool CGnat::Update(float dt) {
    if (!InsectSwarm::InSight(_kPos, 2500.0f))
        return false;
    const ZeroMatrix &m = _pEmitter->_kMatrix;
    const float x = _kPos.x - m.posit___.x, z = _kPos.z - m.posit___.z;
    if (std::abs(x * m.front___.x + z * m.front___.z) > _pEmitter->_kExtents.x ||
            std::abs(x * m.right___.x + z * m.right___.z) > _pEmitter->_kExtents.z) {
        _fTime = std::min(_fTime, 5.0f) - dt * 3.0f;
        if (_fTime < 0.0f)
            return false;
    } else {
        _fTime += dt;
    }
    CGnat *lplpGnats[161];
    const int numGnats = GetLocalGnats(lplpGnats, 161);
    if (numGnats > 0) {
        Separate(lplpGnats, numGnats);
        Align(lplpGnats, numGnats);
        Cohes(lplpGnats, numGnats);
    }
    InsectSwarm::Turn(_kDirection, dt);
    const float fHeight = _kPos.y - _fGround - 0.5f;
    if (fHeight < 1.0f)
        _kDirection.y -= fHeight - 1.0f;
    if (fHeight > 2.0f)
        _kDirection.y -= (fHeight - 2.0f) * 0.1f;
    _kDirection.Normalize();
    _kPos += _kDirection * _fSpeed * dt;
    _fSpeed = InsectSwarm::NewSpeed(_fSpeed, dt);
    return true;
}

void CGnat::UpdateData(float dt) {
    for (auto it = _kDelayedEmitters.GetHead(); it;) {
        CGnatPosition *pEmitter = *it++;
        const float fTime = pEmitter->_fTime;
        pEmitter->_fTime += dt;
        if (fTime > pEmitter->_fDelay) {
            _kDelayedEmitters.Remove(pEmitter);
            _kEmitters.Append(pEmitter);
        }
    }
}

void CGnat::StopSound() {
    InsectSwarm::StopSound(_pSoundSource, _pSoundController);
}

void CGnat::UpdateSound(ZeroCamera *pCamera) {
    const ZeroVector3 kCamera(pCamera->_WorldMtx.posit___);
    const CGnat *pBest = nullptr;
    float fBest = 0.0f;
    for (auto it = _kGnats.GetHead(); it; ++it)
        if (const float fDistance = ((*it)->_kPos - kCamera).GetLengthSq(); !pBest || fDistance < fBest) {
            pBest = *it;
            fBest = fDistance;
        }
    if (pBest)
        InsectSwarm::UpdateSound(_pSoundSource, _pSoundController, pBest->_kPos, pBest->_kDirection);
    else
        StopSound();
}

void CGnat::RenderAll(ZeroCamera *pCamera) {
    UpdateSound(pCamera);
    std::vector<InsectSwarm::Dot> dots;
    for (auto it = _kGnats.GetHead(); it; ++it)
        dots.push_back({(*it)->_kPos, std::min((*it)->_fTime * 0.5f, 1.0f), &**it});
    if (!dots.empty())
        InsectSwarm::Draw(_pMaterial, "Gnat", dots);
}

void CGnat::Cleanup() {
    if (_pMaterial)
        _pMaterial->Release();
    _pMaterial = nullptr;
    _kEmitters.DeleteAll();
    _kDelayedEmitters.DeleteAll();
    StopSound();
}

void CGnat::Render(ZeroCamera *pCamera) {}

}  // namespace fswth
