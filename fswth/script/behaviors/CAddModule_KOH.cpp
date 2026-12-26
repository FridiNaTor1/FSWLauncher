#include "fswth/script/behaviors/CAddModule_KOH.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CAddModule_KOH> g_CAddModule_KOH("[CAddModule_KOHDescriptor]");

CAddModule_KOH::CAddModule_KOH() {}

bool CAddModule_KOH::Setup() {
    return false;
}

void CAddModule_KOH::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
}

CScriptAction *CAddModule_KOH::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CAddModule_KOH::GetDebugName() const {
    return "CAddModule_KOH";
}

}  // namespace fswth
