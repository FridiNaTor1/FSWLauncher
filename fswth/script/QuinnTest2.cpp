#include "fswth/script/QuinnTest2.h"

#include "fswth/gameobject/GameObjectFactory.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CEntityScript.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"

namespace fswth {

[[maybe_unused]] static CObjectFactoryT<CScript,CScriptDescriptor,QuinnTest2> g_QuinnTest2("QuinnTest2Script");

void QuinnTest2::OnActivate(bool bActive) {}

CScriptAction *QuinnTest2::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
