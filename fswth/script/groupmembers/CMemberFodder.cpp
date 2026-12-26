#include "fswth/script/groupmembers/CMemberFodder.h"

#include "fswth/ai/CAITuning.h"
#include "fswth/gameobject/GameObjectFactory.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CLoadSaveManager.h"
#include "fswth/script/CEntityScript.h"
#include "fswth/script/CGroupOrder.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static CObjectFactoryT<CScript,CScriptDescriptor,CMemberFodder> g_CMemberFodder("Fodder");
const int CMemberFodder::_LoadSaveType = CLoadSaveManager::Get().AttachCreator(CMemberFodder::LoadSaveCreateInstance, "CMemberFodder");

CMemberFodder::CMemberFodder() {
    _bFlankWithoutOfficer = false;
    _bUseGrenades = false;
    _fFlankedReactionDelay = CAITuning::Get().GRP_ROOKIE_FLANKED_DELAY;
}

float CMemberFodder::GetGutsFactor() {
    return CAITuning::Get().GRP_ROOKIE_GUTS * 1.5f;
}

CGroupOrder CMemberFodder::GetCurrentOrder() {
    CGroupOrder order = GetCore()->_currentOrder;
    order._cAdvance = CRC();
    order._cIdle = CRC();
    order._cFlee = CRC();
    order._cSelfPres = CRC();
    return order;
}

CScriptAction *CMemberFodder::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

CLoadSave *CMemberFodder::LoadSaveCreateInstance() {
    return new CMemberFodder;
}

int CMemberFodder::GetLoadSaveTypeID() const {
    return _LoadSaveType;
}

const char *CMemberFodder::GetDebugName() const {
    return "CMemberFodder";
}

}  // namespace fswth
