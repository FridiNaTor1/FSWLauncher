#include "fswth/script/behaviors/scriptbehaviors/CActivateSave.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/hud/hud_indicators/CHUDObjectiveBox.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CSavePointManager.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CTriggerParser.h"
#include "fswth/script/triggers/CBoxTrigger.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

static const CFaction *LocalFaction() {
    CFactionManager &factions = CFactionManager::Get();
    const CFaction *faction = factions.GetFaction(CPlayerManager::Get().GetLocalPlayer()->_cFactionName);
    return faction ? faction : factions.GetFaction(CRC("FirstFaction"));
}

[[maybe_unused]] static CBehaviorFactoryT<CActivateSave> g_CActivateSave("[CActivateSaveDescriptor]");
[[maybe_unused]] static CRC crcOnRegister = RegisterScriptAction<CActivateSave>(&CActivateSave::OnRegister,
        CRC("CActivateSave::OnRegister"));
[[maybe_unused]] static CRC crcOnUnregister = RegisterScriptAction<CActivateSave>(&CActivateSave::OnUnregister,
        CRC("CActivateSave::OnUnregister"));
[[maybe_unused]] static CRC crcOnSavePoint = RegisterScriptAction<CActivateSave>(&CActivateSave::OnSavePoint,
        CRC("CActivateSave::OnSavePoint"));
[[maybe_unused]] static CRC crcOnExitSavePoint = RegisterScriptAction<CActivateSave>(&CActivateSave::OnExitSavePoint, CRC("CActivateSave::OnExitSavePoint"));
[[maybe_unused]] static CRC crcOnLoadedSavePoint = RegisterScriptAction<CActivateSave>(&CActivateSave::OnLoadedSavePoint, CRC("CActivateSave::OnLoadedSavePoint"));
[[maybe_unused]] static CRC crcOnRequestedSave = RegisterScriptAction<CActivateSave>(&CActivateSave::OnRequestedSave, CRC("CActivateSave::OnRequestedSave"));
[[maybe_unused]] static CRC crcS_BothTeamsSave("S_BothTeamsSave");
[[maybe_unused]] static CRC crcS_SaveReportRequest("S_SaveReportRequest");
[[maybe_unused]] static CRC crcS_SaveReportNoWait("S_SaveReportNoWait");
[[maybe_unused]] static CRC crcS_SaveReportNoAlpha("S_SaveReportNoAlpha");
[[maybe_unused]] static CRC crcS_SaveReportNoBravo("S_SaveReportNoBravo");
[[maybe_unused]] static CRC crcS_SaveReportNoEnemy("S_SaveReportNoEnemy");
[[maybe_unused]] static CRC crcS_SaveReportYes("S_SaveReportYes");

CActivateSave::CActivateSave() {
    _crcSaveTrigger = CRC();
    _crcUnregisterTrigger = CRC();
    _crcName = CRC();
    _pSavingSoldier = nullptr;
}

void CActivateSave::OnActivate(bool Activated) {
    _bActivated = Activated;
    if (Activated)
        Setup();
    _tUnregisterTrigger = CScriptManager::Get().CreateTrigger(_crcUnregisterTrigger);
    OnRegister();
}

bool CActivateSave::OnRegister() {
    RegisterSavePoint(_crcSaveTrigger, true, _crcName);
    CreateScriptAction(this, crcOnUnregister, _tUnregisterTrigger, 0.0f);
    return false;
}

bool CActivateSave::OnUnregister() {
    CSavePoint *pSavePoint = CSavePointManager::Get().GetSavePoint(_crcSaveTrigger);
    if (pSavePoint)
        pSavePoint->_bEnabled = false;
    return false;
}

bool CActivateSave::ProximityTest(CBoxTrigger *pBox) {
    const CBoxTriggerParser *pParser = pBox->GetScriptData();
    if (!pParser)
        return false;
    const ZeroVector3 pos = pParser->_Matrix.posit___;
    const CFaction *pFaction = LocalFaction();
    for (const CRC crcGroup : {pFaction ? pFaction->_alphaGroup : CRC(), pFaction ? pFaction->_bravoGroup : CRC()}) {
        CAITeam *pTeam = CAIManager::Get().GetTeamByCRC(crcGroup, false);
        if (!pTeam)
            continue;
        ZeroList<CCore *> soldiers;
        pTeam->GetSoldiersDeep(soldiers, false);
        for (auto *node = soldiers.GetFirst(); node; node = node->next) {
            CAIActor *pActor = node->info->_pActor;
            CAISoldier *pSoldier = pActor ? pActor->GetSoldierPtr() : nullptr;
            if (!pSoldier)
                continue;
            const ZeroVector3 feet = pSoldier->GetFeetPos();
            const float x = feet.x - pos.x, y = feet.y - pos.y, z = feet.z - pos.z;
            if (std::sqrt(x * x + y * y + z * z) > 15.0f)
                return false;
        }
    }
    return true;
}

bool CActivateSave::OnSavePoint() {
    if (CScriptManager::Get()._bGameOver)
        return false;
    const CFaction *pFaction = LocalFaction();
    for (auto it = CSavePointManager::Get().GetFirst(); it; ++it) {
        CSavePoint *pSavePoint = *it;
        if (!pSavePoint->_bEnabled || !pSavePoint->_pBox->Evaluate())
            continue;
        CCore *pSaver = nullptr;
        for (auto *node = pSavePoint->_pBox->GetCoreList().GetFirst(); node; node = node->next) {
            CAIActor *pActor = node->info->_pActor;
            CAISoldier *pSoldier = pActor ? pActor->GetSoldierPtr() : nullptr;
            CAITeam *pTeam = pSoldier ? pSoldier->GetTeam() : nullptr;
            if (pTeam && (!pFaction || pTeam->_Label != pFaction->_charlieGroup))
                pSaver = node->info;
        }
        if (pSaver) {
            pSavePoint->_bEnabled = false;
            CSavePointManager::Get()._CurrentSavePoint = pSavePoint;
            CSettings::_pSettings->Save(false, false);
        }
    }
    return true;
}

bool CActivateSave::OnExitSavePoint() {
    for (auto it = CSavePointManager::Get().GetFirst(); it; ++it) {
        CSavePoint *pSavePoint = *it;
        if (pSavePoint->_bEnabled && pSavePoint->_state != CSavePoint::NONE && !pSavePoint->_pBox->Evaluate())
            pSavePoint->_state = CSavePoint::NONE;
    }
    return true;
}

bool CActivateSave::OnRequestedSave() {
    if (CScriptManager::Get()._bGameOver)
        return false;
    for (auto it = CSavePointManager::Get().GetFirst(); it; ++it) {
        CSavePoint *pSavePoint = *it;
        if (pSavePoint->_bEnabled && pSavePoint->_state == CSavePoint::ENTERED)
            pSavePoint->_state = CSavePoint::REQUESTED;
    }
    return false;
}

bool CActivateSave::OnLoadedSavePoint() {
    return false;
}

bool CActivateSave::RegisterSavePoint(CRC cBoxTrigger, bool bEnable, CRC cName) {
    if (CRulesManager::Get()._Difficulty == DIFFICULTY_IRON ||
            !str::CompareNoCase(CProfileManager::_pProfileManager->_currentProfile._name.GetString(),
                    g_DefaultProfile.GetString()))
        return false;
    CTrigger tSavePoint = CScriptManager::Get().CreateTrigger(cBoxTrigger);
    if (!CSavePointManager::Get().AddSavePoint(cBoxTrigger, static_cast<CBoxTrigger *>(tSavePoint.GetExpression()),
                bEnable, cName))
        return false;
    CreateScriptAction(this, crcOnSavePoint, tSavePoint, 0.0f);
    CreateScriptAction(this, crcOnExitSavePoint, !tSavePoint, 0.0f);
    return true;
}

bool CActivateSave::EnableSavePoint(CRC cBoxTrigger, bool bEnable) {
    CSavePoint *pSavePoint = CSavePointManager::Get().GetSavePoint(cBoxTrigger);
    if (!pSavePoint)
        return false;
    if (pSavePoint->_bEnabled != bEnable) {
        if (bEnable)
            pSavePoint->_effectTime = 0.0f;
        pSavePoint->_bEnabled = bEnable;
    }
    return true;
}

void CActivateSave::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("UnregisterTrigger", sToken))
        _crcUnregisterTrigger = GetCRC(buf);
    else if (!str::CompareNoCase("SaveTrigger", sToken))
        _crcSaveTrigger = GetCRC(buf);
    else if (!str::CompareNoCase("Name", sToken))
        _crcName = GetCRC(buf);
}

CScriptAction *CActivateSave::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
