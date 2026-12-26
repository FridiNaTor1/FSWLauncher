#include "fswth/script/CNPCScript.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/gameobject/GameObjectFactory.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/runtime/unported.h"
#include "fswth/script/CEntityScript.h"
#include "fswth/script/CNPCBehavior.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static CObjectFactoryT<CScript,CScriptDescriptor,CNPCScript> g_CNPCScript("CNPCScript");

CNPCScript::CNPCScript() {
    _pBehavior = nullptr;
}

CNPCScript::~CNPCScript() {

}

void CNPCScript::ChangeBehavior(CNPCBehavior *pNew) {
    KillBehavior();
    if (!pNew) {
        UnpauseAI();
        return;
    }
    pNew->_pCore = _pActor ? _pActor->_pCore : nullptr;
    PauseAI();
}

void CNPCScript::SetBehavior(CNPCBehavior *pNewBehavior) {
    _pBehavior = pNewBehavior;
}

void CNPCScript::KillBehavior() {
    if (_pBehavior) {
        _pBehavior->Kill();
        _pBehavior = nullptr;
    }
}

bool CNPCScript::Setup() {
    return true;
}

void CNPCScript::OnActivate(bool Activated) {
    if (!_pActor->GetTeam()) {
        static_cast<CAISoldier *>(_pActor)->_bSelfPreservationLockout = true;
        static_cast<CAISoldier *>(_pActor)->_bAllowAtEaseChange = false;
    }
    Setup();
}

void CNPCScript::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CHumanScript::LoadSave(pStream, pass);
    if (pass == LSP_LOAD)
        Setup();
}

CScriptAction *CNPCScript::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

void CNPCScript::AddBehavior(CNPCBehavior *) {
    UNPORTED("CNPCScript::AddBehavior");  // inlined
}

int CNPCScript::GetAnger() {
    UNPORTED_RETURN("CNPCScript::GetAnger", int);  // inlined
}

void CNPCScript::SetAnger(int) {
    UNPORTED("CNPCScript::SetAnger");  // inlined
}

bool CNPCScript::IsNPCScript() {
    return true;
}

CNPCBehavior *CNPCScript::GetNPCBehavior() {
    return _pBehavior;
}

const char *CNPCScript::GetDebugName() const {
    return "CNPCScript";
}

}  // namespace fswth
