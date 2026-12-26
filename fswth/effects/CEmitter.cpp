#include "fswth/effects/CEmitter.h"

#include "fswth/effects/CBirdEmitter.h"
#include "fswth/effects/CDistantBird.h"
#include "fswth/effects/CFly.h"
#include "fswth/effects/CGnat.h"
#include "fswth/effects/CLeaves.h"
#include "fswth/effects/CTumbleWeed.h"
#include "fswth/managers/CEffectsManager.h"
#include "fswth/managers/CRandomManager.h"

namespace fswth {

CEmitter::CEmitter(const ZeroSphere &kSphere) : ZeroSphere(kSphere) {
    _dwLastCullPlane = 0;
    _fBirthTime = _fBirthRate = (CRandomManager::Get()._effectsRand.GetRandFloat() + 1.0f) * 2.0f;
}

CEmitter::~CEmitter() {}

bool CEmitter::Update(float fDelta) {
    return true;
}

template <class Emitter>
static void AttachMeshEmitter(WLDEmitter &Desc) {
    auto *pEmitter = new Emitter;
    if (pEmitter->Setup(Desc))
        CEffectsManager::Get().AttachBufferedEffect(pEmitter);
    else
        delete pEmitter;
}

void CEmitter::ParseAndCreate(WLDEmitter *pDesc) {
    switch (pDesc->type.crc) {
    case 0xe847f01e:
        CFly::CreateTarget(pDesc->matrix, pDesc->extents, pDesc->maxItems, pDesc->spawnDelay, 0.0f);
        break;
    case 0xd1dd81bd:
        CGnat::CreateEmitter(pDesc->matrix, pDesc->extents, pDesc->maxItems, pDesc->spawnDelay);
        break;
    case 0xc8459f07:
        AttachMeshEmitter<CLeafEmitter>(*pDesc);
        break;
    case 0x965fe14b:
        AttachMeshEmitter<CPaperEmitter>(*pDesc);
        break;
    case 0x15f8c19d:
    case 0x1a643fd5:
    case 0xc581eb84:
    case 0xdd8e3713:
        CBirdEmitter::Create(pDesc->matrix, pDesc->extents, pDesc->type, pDesc->hidden);
        break;
    case 0x71ffdd33:
        CEffectsManager::Get().AttachEffect(new CDistantBirdEmitter(*pDesc));
        break;
    case 0x4c08c037:
        CEffectsManager::Get().AttachEffect(new CTumbleWeedEmitter(*pDesc));
        break;
    }
}

}  // namespace fswth
