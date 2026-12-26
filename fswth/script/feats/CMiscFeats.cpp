#include "fswth/script/feats/CMiscFeats.h"

#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/spawning/CSpawnManager.h"

namespace fswth {

void CNoCivsLostFeat::SearchForFeat(CScoreTarget *pTarget) {
    ZeroList<CCore *> &cores = CSpawnManager::Get()._CoreList;
    bool civilians = false;
    for (auto it = cores.GetHead(); it.GetNode(); ++it)
        civilians |= (*it)->_eType == CCore::CT_CIVILIAN && (*it)->_coreStats._iTimesSpawned > 0;
    if (!civilians)
        return;
    ZeroList<CScoreAction *> &actions = CScoreManager::Get()._scoreActionList;
    for (auto it = actions.GetHead(); it.GetNode(); ++it)
        if (((*it)->_type == CScoreAction::KILL || (*it)->_type == CScoreAction::INCAPACITATION) &&
                (*it)->GetDestType() == CCore::CT_CIVILIAN)
            return;
    // a wrecked car without a gun was a civilian's, whoever shot it
    for (auto it = cores.GetHead(); it.GetNode(); ++it) {
        const CCore &core = **it;
        CAIVehicle *pActor = core._eType == CCore::CT_VEHICLE && core._pActor ? core._pActor->GetVehiclePtr() : nullptr;
        if (!pActor || !pActor->IsOut())
            continue;
        CVehicle *pVehicle = pActor->GetVehicle();
        if ((pVehicle && !pVehicle->GetMountedWeapon()) || core._cFaction == pTarget->_cFaction)
            return;
    }
    RecordFeat(pTarget);
}

void CSoldierCrushedFeat::SearchForFeat(CScoreTarget *pTarget) {
    ZeroList<CScoreAction *> &actions = CScoreManager::Get()._scoreActionList;
    for (auto it = actions.GetHead(); it.GetNode(); ++it)
        if (((*it)->_type == CScoreAction::KILL || (*it)->_type == CScoreAction::INCAPACITATION) &&
                (*it)->GetDamageScoreType() == DAMAGE_ST_TANKCRUSH && pTarget->IsEquivalentTo((*it)->_pSource))
            RecordFeat(pTarget);
}

CNoCivsLostFeat::CNoCivsLostFeat() {
    _featType = FEAT_NO_CIV_DEATHS;
}

CSoldierCrushedFeat::CSoldierCrushedFeat() {
    _featType = FEAT_ENEMY_KILL_CRUSH;
}

CNoCivsLostFeat::~CNoCivsLostFeat() = default;
CSoldierCrushedFeat::~CSoldierCrushedFeat() = default;

}  // namespace fswth
