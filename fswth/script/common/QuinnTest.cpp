#include "fswth/script/common/QuinnTest.h"

#include "fswth/ai/CAIActor.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/gameobject/GameObjectFactory.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CEntityScript.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"

namespace fswth {

[[maybe_unused]] static CObjectFactoryT<CScript,CScriptDescriptor,QuinnTest> g_QuinnTest("QuinnTest");
static CRC myloc = CRC(0xc79abb3a);

void QuinnTest::OnActivate(bool Activated) {
    _PosPatrol[1].x = -60.11f;
    _PosPatrol[1].y = 0.5f;
    _PosPatrol[1].z = -23.67f;
    _PosPatrol[0].y = 0.5f;
    _PosPatrol[0].x = -68.71f;
    _PosPatrol[0].z = -23.57f;
    _IndexPatrol = 0;
}

void QuinnTest::OnTick(unsigned int MilliSec) {
    const CLocator loc(_PosPatrol[0], ZeroVector3(-1.0f, -1.0f, -1.0f), myloc);
    if (!_pActor || _pActor->IsBusy() || _IndexPatrol)
        return;
    _IndexPatrol = 1;
    MoveAndPath(&loc, -1.0f, MOVE_RUN, IDLE_STD, true);
}

CScriptAction *QuinnTest::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

QuinnTest::QuinnTest() {}  // inlined

void QuinnTest::LoadSave(CBitStream *pStream, TLoadSavePass pass) {}

}  // namespace fswth
