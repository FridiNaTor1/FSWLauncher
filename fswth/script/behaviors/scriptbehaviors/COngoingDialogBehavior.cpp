#include "fswth/script/behaviors/scriptbehaviors/COngoingDialogBehavior.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/cinematics/COngoingDialog.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/script/triggers/COngoingDialogTrigger.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<COngoingDialogBehavior> g_COngoingDialogBehavior("[COngoingDialogBehaviorDescriptor]");
[[maybe_unused]] static CRC crcOnKill = RegisterScriptAction<COngoingDialogBehavior>(&COngoingDialogBehavior::OnKill, CRC("COngoingDialogBehavior::OnKill"));
[[maybe_unused]] static CRC crcOnEnd = RegisterScriptAction<COngoingDialogBehavior>(&COngoingDialogBehavior::OnEnd,
        CRC("COngoingDialogBehavior::OnEnd"));

COngoingDialogBehavior::COngoingDialogBehavior() {
    _cFireTeam = CRC();
    _fMinStateTime = 0.0f;
    _fMinDelay = 0.0f;
    // Unset in the original
    _dialogID = 0;
}

void COngoingDialogBehavior::OnActivate(bool bActivated) {
    _bActivated = bActivated;
    if (bActivated)
        Setup();
    COngoingDialog *pDialog = new COngoingDialog(_cFireTeam, _fMinStateTime, _fMinDelay);
    _dialogID = pDialog->_ID;
    CAITeam *pTeam = CAIManager::Get().GetTeamByCRC(_cFireTeam, false);
    const CCore *pLeader = pTeam ? pTeam->_pLeaderAI : nullptr;
    const CAISoldier *pSoldier = pLeader && pLeader->_pActor ? pLeader->_pActor->GetSoldierPtr() : nullptr;
    CCore *pRoot = pSoldier ? pSoldier->_pCore : nullptr;
    if (!pRoot) {
        delete pDialog;
        return;
    }
    for (auto *node = _DialogList.GetFirst(); node; node = node->next)
        pDialog->AddEvent(new CDialogEvent(new CIncidentalCinematicSetup(pRoot, node->info, false, true, false, false,
                false, false, false, false, false, false, false, -1.0f, false, 0, false)));
    CCinematicManager::Get().AddOngoingDialog(pDialog);
    CreateScriptAction(this, crcOnKill, CScriptManager::Get().CreateTrigger(_cKillTrigger), 0.0f);
    CTrigger tDialog = COngoingDialogTrigger::CreateTrigger(_dialogID);
    CreateScriptAction(this, crcOnEnd, !tDialog, 0.0f);
}

bool COngoingDialogBehavior::OnKill() {
    CCinematicManager::Get().DeleteOngoingDialog(_dialogID);
    return false;
}

bool COngoingDialogBehavior::OnEnd() {
    CManualTrigger::SetManualTrigger(_cEndTrigger, true, CRC());
    return false;
}

void COngoingDialogBehavior::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("GenericString", sToken))
        _DialogList.Append(GetCRC(buf));
    else if (!str::CompareNoCase("Fireteam", sToken))
        _cFireTeam = GetCRC(buf);
    else if (!str::CompareNoCase("KillTrigger", sToken))
        _cKillTrigger = GetCRC(buf);
    else if (!str::CompareNoCase("EndTrigger", sToken))
        _cEndTrigger = GetCRC(buf);
    else if (!str::CompareNoCase("MinStateTime", sToken))
        _fMinStateTime = GetFloat(buf);
    else if (!str::CompareNoCase("MinDelay", sToken))
        _fMinDelay = GetFloat(buf);
}

void COngoingDialogBehavior::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (!pStream)
        return;
    CBehavior::LoadSave(pStream, pass);
    if (pass == LSP_SAVE)
        pStream->WriteBits(_dialogID & 0xffff, 16);
    else if (pass == LSP_LOAD)
        _dialogID = pStream->ReadBits(16);
}

CScriptAction *COngoingDialogBehavior::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *COngoingDialogBehavior::GetDebugName() const {
    return "COngoingDialogBehavior";
}

}  // namespace fswth
