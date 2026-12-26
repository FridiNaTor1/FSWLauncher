#include "fswth/script/behaviors/scriptbehaviors/CGateBehavior.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/objects/props/CAnimGate.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CGateBehavior> g_CGateBehavior("[CGateBehaviorDescriptor]");

CGateBehavior::CGateBehavior() {
    _bOpen = false;
}

void CGateBehavior::OnActivate(bool) {
    CAnimGate *pGate = static_cast<CAnimGate *>(CPropManager::Get().FindAnimProp(_crcGate));
    pGate->SetGateState(_bOpen ? eGATE_OPEN : eGATE_CLOSED);
    Finished();
}

void CGateBehavior::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Gate", sToken))
        _crcGate = GetCRC(buf);
    else if (!str::CompareNoCase("Open", sToken))
        _bOpen = GetInt(buf) == 1;
}

CScriptAction *CGateBehavior::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
