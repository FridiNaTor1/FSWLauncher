#include "fswth/script/groupmembers/CMemberRegular.h"

#include "fswth/ai/CAITuning.h"
#include "fswth/gameobject/GameObjectFactory.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CLoadSaveManager.h"
#include "fswth/script/CEntityScript.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"

namespace fswth {

[[maybe_unused]] static CObjectFactoryT<CScript,CScriptDescriptor,CMemberRegular> g_CMemberRegular("Regular");
const int CMemberRegular::_LoadSaveType = CLoadSaveManager::Get().AttachCreator(CMemberRegular::LoadSaveCreateInstance, "CMemberRegular");

CMemberRegular::CMemberRegular() {
    _fDeathDetectionTime = CAITuning::Get().GRP_REGULAR_DEATH_DETECT;
    _fGrenadeThrowRange = CAITuning::Get().GRP_REGULAR_GREN_THROWRANGE;
    _fFlankedReactionDelay = CAITuning::Get().GRP_REGULAR_FLANKED_DELAY;
}

float CMemberRegular::GetGutsFactor() {
    if (QG_OfficerPresent())
        return CAITuning::Get().GRP_REGULAR_GUTS + CAITuning::Get().GRP_REGULAR_OFF_GUTS_MOD;
    return CAITuning::Get().GRP_REGULAR_GUTS;
}

CScriptAction *CMemberRegular::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

CLoadSave *CMemberRegular::LoadSaveCreateInstance() {
    return new CMemberRegular;
}

int CMemberRegular::GetLoadSaveTypeID() const {
    return _LoadSaveType;
}

const char *CMemberRegular::GetDebugName() const {
    return "CMemberRegular";
}

}  // namespace fswth
