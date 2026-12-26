#include "fswth/script/behaviors/scriptbehaviors/CCASEVACed.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/triggers/CCasevacTrigger.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

// Somebody has him on his shoulders
static bool IsCarried(CCore *pCore) {
    CAIActor *actor = pCore->_pActor;
    CAISoldier *soldier = actor ? actor->GetSoldierPtr() : nullptr;
    const CSoldier *body = soldier ? soldier->_pSoldier->GetSoldier() : nullptr;
    return body && body->_bBody;
}

[[maybe_unused]] static CBehaviorFactoryT<CCASEVACed> g_CCASEVACed("[CCASEVACedDescriptor]");
[[maybe_unused]] static CRC crcOnCASEVACed = RegisterScriptAction<CCASEVACed>(&CCASEVACed::OnCASEVACed,
        CRC("CCASEVACed::OnCASEVACed"));
[[maybe_unused]] static CRC crcOnCarried = RegisterScriptAction<CCASEVACed>(&CCASEVACed::OnCarried,
        CRC("CCASEVACed::OnCarried"));
[[maybe_unused]] static CRC crcOnNotCarried = RegisterScriptAction<CCASEVACed>(&CCASEVACed::OnNotCarried,
        CRC("CCASEVACed::OnNotCarried"));

CCASEVACed::CCASEVACed() {
    _cCore = CRC();
    _cSetTrigger = CRC();
    _cCarriedTrigger = CRC();
    // Unset in the original
    _pCore = nullptr;
}

bool CCASEVACed::Setup() {
    _pCore = CSpawnManager::Get().GetCore(_cCore);
    if (_pCore)
        MovementCursor()._pSecurableSoldier = _pCore;
    return true;
}

void CCASEVACed::OnActivate(bool Activated) {
    _bActivated = Activated;
    if (Activated)
        Setup();
    if (!_pCore)
        return;
    CreateScriptAction(this, crcOnCASEVACed, CCasevacTrigger::CreateTrigger(_pCore), 0.0f);
    if (!_cCarriedTrigger.GetCRC())
        return;
    const bool bCarried = IsCarried(_pCore);
    CManualTrigger::SetManualTrigger(_cCarriedTrigger, bCarried, CRC());
    CreateScriptAction(this, bCarried ? crcOnCarried : crcOnNotCarried, CManualTrigger::GetTrueTrigger(), 0.0f);
}

bool CCASEVACed::OnCarried() {
    if (IsCarried(_pCore))
        return true;
    CreateScriptAction(this, crcOnNotCarried, CManualTrigger::GetTrueTrigger(), 0.0f);
    CManualTrigger::SetManualTrigger(_cCarriedTrigger, false, CRC());
    return false;
}

bool CCASEVACed::OnNotCarried() {
    if (!IsCarried(_pCore))
        return true;
    CManualTrigger::SetManualTrigger(_cCarriedTrigger, true, CRC());
    CreateScriptAction(this, crcOnCarried, CManualTrigger::GetTrueTrigger(), 0.0f);
    return false;
}

bool CCASEVACed::OnCASEVACed() {
    CManualTrigger::SetManualTrigger(_cSetTrigger, true, CRC());
    KillScriptAction(this, crcOnCarried, true);
    KillScriptAction(this, crcOnNotCarried, true);
    return false;
}

void CCASEVACed::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Aided", sToken)) {
        _cCore = GetCRC(buf);
    } else if (!str::CompareNoCase("SetTrigger", sToken)) {
        _cSetTrigger = GetCRC(buf);
    } else if (!str::CompareNoCase("CarriedTrigger", sToken)) {
        const CRC crcValue = GetCRC(buf);
        _cCarriedTrigger = crcValue;
        if (!(crcValue != CRC("<None>") && crcValue != CRC("none")))
            _cCarriedTrigger = CRC();
    }
}

CScriptAction *CCASEVACed::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
