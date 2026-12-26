#include "fswth/script/CSoldierScript.h"

#include "fswth/gameobject/GameObjectFactory.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CEntityScript.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"

namespace fswth {

[[maybe_unused]] static CObjectFactoryT<CScript,CScriptDescriptor,CSoldierScript> g_CSoldierScript("SoldierScript");

CScriptAction *CSoldierScript::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

CSoldierScript::CSoldierScript() {}  // inlined

void CSoldierScript::OnCreate() {}

}  // namespace fswth
