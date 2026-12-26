#include "fswth/script/behaviors/scriptbehaviors/CResumeCinematic.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CResumeCinematic> g_CResumeCinematic("[CResumeCinematicDescriptor]");
[[maybe_unused]] static CRC crcOnResume = RegisterScriptAction<CResumeCinematic>(&CResumeCinematic::OnResume,
        CRC("CResumeCinematic::OnResume"));

void CResumeCinematic::OnActivate(bool Activated) {
    _tActivate = SetupTriggerFromParsed(_lTriggerList, _lBooleanList, nullptr);
    CreateScriptAction(this, crcOnResume, _tActivate, 0.0f);
}

bool CResumeCinematic::OnResume() {
    return false;
}

void CResumeCinematic::ParseLine(const char *sToken, char *buf) {
    if (!str::CompareNoCase("Trigger", sToken))
        ParseTriggerItem(buf, _lTriggerList, _lBooleanList);
}

CScriptAction *CResumeCinematic::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
