#include "fswth/script/behaviors/CAddModule_Explosives.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CMultiplayerGameManager.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/mpgamemodules/CGM_Explosives.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CAddModule_Explosives> g_CAddModule_Explosives("[CAddModule_ExplosivesDescriptor]");
[[maybe_unused]] static CRC crcOnStart = RegisterScriptAction<CAddModule_Explosives>(&CAddModule_Explosives::OnStart, CRC("CAddModule_Explosives::OnStart"));

CAddModule_Explosives::CAddModule_Explosives() {}

bool CAddModule_Explosives::Setup() {
    return true;
}

void CAddModule_Explosives::OnActivate(bool bActivated) {
    if (bActivated)
        OnStart();
}

bool CAddModule_Explosives::OnStart() {
    CGM_Explosives *pModule = CScriptManager::Get()._pMPGameManager->AddExplosiveModule();
    pModule->SetData(_setupData);
    for (auto *pNode = _targetList.GetFirst(); pNode; pNode = pNode->next)
        pModule->AddTarget(pNode->info);
    pModule->Reset();
    return false;
}

void CAddModule_Explosives::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("TargetsAtStart", sToken))
        _setupData._iTargetsAtStart = GetInt(buf);
    else if (!str::CompareNoCase("TargetsToWin", sToken))
        _setupData._iTargetsToWin = GetInt(buf);
    else if (!str::CompareNoCase("HasExplosivesMsg", sToken))
        _setupData._cHasExplosivesMsg = GetCRC(buf);
    else if (!str::CompareNoCase("NeedsExplosivesMsg", sToken))
        _setupData._cNeedsExplosivesMsg = GetCRC(buf);
    else if (!str::CompareNoCase("ExplosiveSetMsg", sToken))
        _setupData._cExplosiveSetMsg = GetCRC(buf);
    else if (!str::CompareNoCase("TrainedGroup", sToken))
        _setupData._cTrainedGroup = GetCRC(buf);
    else if (!str::CompareNoCase("EquippedGroup", sToken))
        _setupData._cEquippedGroup = GetCRC(buf);
    else if (!str::CompareNoCase("InfiniteExplosives", sToken))
        _setupData._bInfiniteExplosives = GetInt(buf) == 1;
    else if (!str::CompareNoCase("ExplosivesAtCaches", sToken))
        _setupData._bExplosivesAtCaches = GetInt(buf) == 1;
    else if (!str::CompareNoCase("AllowDisarming", sToken))
        _setupData._bAllowDisarming = GetInt(buf) == 1;
    else if (!str::CompareNoCase("ShowTotalDestroyed", sToken))
        _setupData._bShowTotalDestroyed = GetInt(buf) == 1;
    else if (!str::CompareNoCase("SetVictoryTrigger", sToken))
        _setupData._bSetVictoryTrigger = GetInt(buf) == 1;
    else if (!str::CompareNoCase("TargetsAsPrimaries", sToken))
        _setupData._bTargetsAsPrimaries = GetInt(buf) == 1;
    else if (!str::CompareNoCase("TargetsAsSecondaries", sToken))
        _setupData._bTargetsAsSecondaries = GetInt(buf) == 1;
    else if (!str::CompareNoCase("WinningFaction", sToken))
        _setupData._cWinningFaction = GetCRC(buf);
    else if (!str::CompareNoCase("GenericString", sToken))
        _targetList.Append(GetCRC(buf));
}

CScriptAction *CAddModule_Explosives::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CAddModule_Explosives::GetDebugName() const {
    return "CAddModule_Explosives";
}

}  // namespace fswth
