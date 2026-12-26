#include "fswth/script/groupmembers/CMemberMP.h"

#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/gameobject/GameObjectFactory.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CLoadSaveManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/script/CEntityScript.h"
#include "fswth/script/CGroupOrder.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static CObjectFactoryT<CScript,CScriptDescriptor,CMemberMP> g_CMemberMP("MP");
const int CMemberMP::_LoadSaveType = CLoadSaveManager::Get().AttachCreator(CMemberMP::LoadSaveCreateInstance,
        "CMemberMP");

CMemberMP::CMemberMP() {
    _bFlankWithoutOfficer = false;
    _bUseGrenades = false;
    _fFlankedReactionDelay = CAITuning::Get().GRP_MP_FLANKED_DELAY;
}

float CMemberMP::GetGutsFactor() {
    if (QG_OfficerPresent())
        return CAITuning::Get().GRP_MP_GUTS + CAITuning::Get().GRP_MP_OFF_GUTS_MOD;
    return CAITuning::Get().GRP_MP_GUTS;
}

CGroupOrder CMemberMP::GetCurrentOrder() {
    CGroupOrder order = GetCore()->_currentOrder;
    order._cAdvance = CRC();
    order._cIdle = CRC();
    if (CAISoldier *pSoldier = GetSoldierPtr()) {
        if (pSoldier->_pSoldier && pSoldier->_pSoldier->_pCurrentWeapon &&
                pSoldier->_pSoldier->_pCurrentWeapon->IsProjectileWeapon()) {
            order._cEngage = CRC();
            order._cSearch = CRC();
        }
    }
    return order;
}

CScriptAction *CMemberMP::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

CLoadSave *CMemberMP::LoadSaveCreateInstance() {
    return new CMemberMP;
}

int CMemberMP::GetLoadSaveTypeID() const {
    return _LoadSaveType;
}

const char *CMemberMP::GetDebugName() const {
    return "CMemberMP";
}

}  // namespace fswth
