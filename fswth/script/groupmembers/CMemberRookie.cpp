#include "fswth/script/groupmembers/CMemberRookie.h"

#include "fswth/ai/CAITuning.h"
#include "fswth/gameobject/GameObjectFactory.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CLoadSaveManager.h"
#include "fswth/script/CEntityScript.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"

namespace fswth {

[[maybe_unused]] static CObjectFactoryT<CScript,CScriptDescriptor,CMemberRookie> g_CMemberRookie("Rookie");
const int CMemberRookie::_LoadSaveType = CLoadSaveManager::Get().AttachCreator(CMemberRookie::LoadSaveCreateInstance, "CMemberRookie");

CMemberRookie::CMemberRookie() {
    _fDeathDetectionTime = CAITuning::Get().GRP_ROOKIE_DEATH_DETECT;
    _fGrenadeThrowRange = CAITuning::Get().GRP_ROOKIE_GREN_THROWRANGE;
    _fFlankedReactionDelay = CAITuning::Get().GRP_ROOKIE_FLANKED_DELAY;
}

float CMemberRookie::GetGutsFactor() {
    if (QG_OfficerPresent())
        return CAITuning::Get().GRP_ROOKIE_GUTS + CAITuning::Get().GRP_ROOKIE_OFF_GUTS_MOD;
    return CAITuning::Get().GRP_ROOKIE_GUTS;
}

CScriptAction *CMemberRookie::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

CLoadSave *CMemberRookie::LoadSaveCreateInstance() {
    return new CMemberRookie;
}

int CMemberRookie::GetLoadSaveTypeID() const {
    return _LoadSaveType;
}

const char *CMemberRookie::GetDebugName() const {
    return "CMemberRookie";
}

}  // namespace fswth
