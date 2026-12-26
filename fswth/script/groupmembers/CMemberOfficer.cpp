#include "fswth/script/groupmembers/CMemberOfficer.h"

#include "fswth/ai/CAITuning.h"
#include "fswth/gameobject/GameObjectFactory.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CLoadSaveManager.h"
#include "fswth/script/CEntityScript.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"

namespace fswth {

[[maybe_unused]] static CObjectFactoryT<CScript,CScriptDescriptor,CMemberOfficer> g_CMemberOfficer("Officer");
const int CMemberOfficer::_LoadSaveType = CLoadSaveManager::Get().AttachCreator(CMemberOfficer::LoadSaveCreateInstance, "CMemberOfficer");

CMemberOfficer::CMemberOfficer() {
    _bIsOfficer = true;
}

float CMemberOfficer::GetGutsFactor() {
    return CAITuning::Get().GRP_OFFICER_GUTS;
}

CScriptAction *CMemberOfficer::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

CLoadSave *CMemberOfficer::LoadSaveCreateInstance() {
    return new CMemberOfficer;
}

int CMemberOfficer::GetLoadSaveTypeID() const {
    return _LoadSaveType;
}

const char *CMemberOfficer::GetDebugName() const {
    return "CMemberOfficer";
}

}  // namespace fswth
