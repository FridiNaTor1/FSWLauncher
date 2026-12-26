#include "fswth/script/behaviors/objectcreators/CCreateSlot.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CCreateSlot> g_CCreateSlot("[CCreateSlotDescriptor]");
[[maybe_unused]] static CRC crcOnStart = RegisterScriptAction<CCreateSlot>(&CCreateSlot::OnStart,
        CRC("CCreateSlot::OnStart"));

CCreateSlot::CCreateSlot() {
    _bRequired = false;
}

bool CCreateSlot::Setup() {
    return true;
}

void CCreateSlot::OnActivate(bool bActivated) {}

bool CCreateSlot::OnStart() {
    return false;
}

void CCreateSlot::PostParse() {
    CFactionManager::Get().AddSlot(id, _spawnEncounterList, _bRequired, true, CRC(), CRC(), 0);
}

void CCreateSlot::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("GenericString", sToken))
        _spawnEncounterList.Append(GetCRC(buf));
    else if (!str::CompareNoCase("Required", sToken))
        _bRequired = GetInt(buf) == 1;
}

CScriptAction *CCreateSlot::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CCreateSlot::GetDebugName() const {
    return "CCreateSlot";
}

}  // namespace fswth
