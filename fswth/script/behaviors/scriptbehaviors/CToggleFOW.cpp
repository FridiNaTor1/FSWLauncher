#include "fswth/script/behaviors/scriptbehaviors/CToggleFOW.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CToggleFOW> g_CToggleFOW("[CToggleFOWDescriptor]");

CToggleFOW::CToggleFOW() {
    _bFOWOn = false;
}

void CToggleFOW::OnActivate(bool) {
    // Does nothing in the original either.
}

void CToggleFOW::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("FOW_On", sToken))
        _bFOWOn = GetInt(buf) == 1;
}

CScriptAction *CToggleFOW::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
