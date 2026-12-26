#include "fswth/script/groupmembers/CMemberElite.h"

#include "fswth/ai/CAITuning.h"
#include "fswth/gameobject/GameObjectFactory.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CLoadSaveManager.h"
#include "fswth/script/CEntityScript.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"

namespace fswth {

[[maybe_unused]] static CObjectFactoryT<CScript,CScriptDescriptor,CMemberElite> g_CMemberElite("Elite");
const int CMemberElite::_LoadSaveType = CLoadSaveManager::Get().AttachCreator(CMemberElite::LoadSaveCreateInstance,
        "CMemberElite");

CMemberElite::CMemberElite() {
    _fDeathDetectionTime = CAITuning::Get().GRP_ELITE_DEATH_DETECT;
    _fGrenadeThrowRange = CAITuning::Get().GRP_ELITE_GREN_THROWRANGE;
    _fFlankedReactionDelay = CAITuning::Get().GRP_ELITE_FLANKED_DELAY;
    _bFlankWithoutOfficer = true;
}

float CMemberElite::GetGutsFactor() {
    if (QG_OfficerPresent())
        return CAITuning::Get().GRP_ELITE_GUTS + CAITuning::Get().GRP_ELITE_OFF_GUTS_MOD;
    return CAITuning::Get().GRP_ELITE_GUTS;
}

CScriptAction *CMemberElite::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

CLoadSave *CMemberElite::LoadSaveCreateInstance() {
    return new CMemberElite;
}

int CMemberElite::GetLoadSaveTypeID() const {
    return _LoadSaveType;
}

const char *CMemberElite::GetDebugName() const {
    return "CMemberElite";
}

}  // namespace fswth
