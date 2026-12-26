#include "fswth/script/behaviors/civilianbehaviors/CCivStatic.h"

#include "fswth/ai/CAIActor.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCivilianCore.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CCivStatic> g_CCivStatic("[CCivStaticDescriptor]");

CCivStatic::CCivStatic() {
    _Posture = IDLE_STD;
    _bEmotions = false;
    _bReactions = false;
}

void CCivStatic::SetCivilian() {
    CCivilianCore *pCore = GetEntity(0);
    CAISoldier *pSoldier = pCore && pCore->_pActor ? pCore->_pActor->GetSoldierPtr() : nullptr;
    if (pSoldier && pSoldier->_pSoldier)
        pSoldier->_pSoldier->SetIdlePosture(_Posture);
}

void CCivStatic::RestoreCivilian() {
    CCivilianCore *pCore = GetEntity(0);
    CAISoldier *pSoldier = pCore && pCore->_pActor ? pCore->_pActor->GetSoldierPtr() : nullptr;
    if (pSoldier && pSoldier->_pSoldier && pSoldier->_pSoldier->GetSoldier())
        pCore->GetSoldier()->SetIdlePosture(IDLE_STD);
}

void CCivStatic::ParseLine(const char *sToken, char *buf) {
    CCivBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Posture", sToken)) {
        const CRC crcValue = GetCRC(buf);
        if (crcValue == CRC(int(0xceb7db4d)))
            _Posture = CIV_IDLE_KNL_SORROW;
        else if (crcValue == CRC("kneel"))
            _Posture = CIV_IDLE_KNL;
        else if (crcValue == CRC("STAND"))
            _Posture = IDLE_STD;
        else if (crcValue == CRC(int(0xf294fc93)))
            _Posture = CIV_IDLE_CWR;
    }
}

void CCivStatic::OnActivate(bool bActivated) {
    CCivBehavior::OnActivate(bActivated);
    Start();
    CCivilianCore *pCore = GetEntity(0);
    if (!pCore || (pCore->_pActor && pCore->_pActor->GetSoldierPtr()))
        return;
    if (pCore->_iNumberOfDeaths < 1)
        CSpawnManager::Get().SpawnCore(pCore);
}

void CCivStatic::AttachCivilian(CCore *pCore) {
    SetCivilian();
}

void CCivStatic::DetachCivilian(CCore *pCore) {
    RestoreCivilian();
}

CScriptAction *CCivStatic::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
