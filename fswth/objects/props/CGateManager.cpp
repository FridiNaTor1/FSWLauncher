#include "fswth/objects/props/CGateManager.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/cellmap/CAIDynamicCell.h"
#include "fswth/objects/props/CAnimGate.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

void CGateManager::Cleanup() {
    _Gates.RemoveAll();
}

CAnimGate *CGateManager::FindGate(const ZeroVector3 &vPos) {
    for (auto *node = _Gates.first; node; node = node->next)
        if (node->info->_pDynamicCell && node->info->_pDynamicCell->ContainsPoint(&vPos, true, nullptr, true))
            return node->info;
    return nullptr;
}

CAnimGate *CGateManager::FindGateNotClear(CCore *pCore) {
    for (auto *node = _Gates.first; node; node = node->next)
        if (node->info->WaitingToClose() && !node->info->HasCrossed(pCore))
            return node->info;
    return nullptr;
}

bool CGateManager::TrackGates(CCore *pCore) {
    CAISoldier *soldier = pCore->_pActor ? pCore->_pActor->GetSoldierPtr() : nullptr;
    if (!soldier)
        return false;
    if (CAnimGate *gate = FindGate(soldier->GetFeetPos())) {
        gate->TouchedGate(pCore);
        return true;
    }
    return FindGateNotClear(pCore) != nullptr;
}

CGateManager &CGateManager::Get() {
    static CGateManager manager;
    return manager;
}

void CGateManager::Setup() {}

void CGateManager::RegisterGate(CAnimGate *pGate) {
    _Gates.Append(pGate);  // inlined
}

}  // namespace fswth
