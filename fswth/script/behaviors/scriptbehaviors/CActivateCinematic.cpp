#include "fswth/script/behaviors/scriptbehaviors/CActivateCinematic.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/cinematics/CIdleCinematic.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/main/Messages.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/triggers/CBoxTrigger.h"
#include "fswth/script/triggers/CCinematicKilledTrigger.h"
#include "fswth/script/triggers/CCinematicPausedTrigger.h"
#include "fswth/script/triggers/CCinematicTrigger.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/script/triggers/CThreatTrigger.h"
#include "fswth/script/triggers/CTimerTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

int CActivateCinematic::s_MaxCID = 131072;
[[maybe_unused]] static CBehaviorFactoryT<CActivateCinematic> g_CActivateCinematic("[CActivateCinematicDescriptor]");
[[maybe_unused]] static CRC crcOnActivateBoxTrigger = RegisterScriptAction<CActivateCinematic>(
        &CActivateCinematic::OnActivateBoxTrigger, CRC("CActivateCinematic::OnActivateBoxTrigger"));
[[maybe_unused]] static CRC crcOnDeactivateBoxTrigger = RegisterScriptAction<CActivateCinematic>(
        &CActivateCinematic::OnDeactivateBoxTrigger, CRC("CActivateCinematic::OnDeactivateBoxTrigger"));
[[maybe_unused]] static CRC crcOnPlay = RegisterScriptAction<CActivateCinematic>(&CActivateCinematic::OnPlay,
        CRC("CActivateCinematic::OnPlay"));
[[maybe_unused]] static CRC crcOnCinemaEnded = RegisterScriptAction<CActivateCinematic>(
        &CActivateCinematic::OnCinemaEnded, CRC("CActivateCinematic::OnCinemaEnded"));
[[maybe_unused]] static CRC crcOnCinemaKilled = RegisterScriptAction<CActivateCinematic>(
        &CActivateCinematic::OnCinemaKilled, CRC("CActivateCinematic::OnCinemaKilled"));
[[maybe_unused]] static CRC crcOnWaitForReactivate = RegisterScriptAction<CActivateCinematic>(
        &CActivateCinematic::OnWaitForReactivate, CRC("CActivateCinematic::OnWaitForReactivate"));
[[maybe_unused]] static CRC crcOnKill = RegisterScriptAction<CActivateCinematic>(&CActivateCinematic::OnKill,
        CRC("CActivateCinematic::OnKill"));
[[maybe_unused]] static CRC crcOnPause = RegisterScriptAction<CActivateCinematic>(&CActivateCinematic::OnPause,
        CRC("CActivateCinematic::OnPause"));
[[maybe_unused]] static CRC crcOnDelay = RegisterScriptAction<CActivateCinematic>(&CActivateCinematic::OnDelay,
        CRC("CActivateCinematic::OnDelay"));
[[maybe_unused]] static CRC crcOnCache = RegisterScriptAction<CActivateCinematic>(&CActivateCinematic::OnCache,
        CRC("CActivateCinematic::OnCache"));
[[maybe_unused]] static CRC crcOnExitTrigger = RegisterScriptAction<CActivateCinematic>(
        &CActivateCinematic::OnExitTrigger, CRC("CActivateCinematic::OnExitTrigger"));
[[maybe_unused]] static CRC crcOnLoadSaveAfter = RegisterScriptAction<CActivateCinematic>(
        &CActivateCinematic::OnLoadSaveAfter, CRC("CActivateCinematic::OnLoadSaveAfter"));
// Never set in the original.
static bool bFlood;

CActivateCinematic::CActivateCinematic() {
    _crcRootSoldier = CRC();
    _crcRootTeam = CRC();
    _crcCinematic = CRC();
    _crcBravoCinematic = CRC();
    _crcKillTrigger = CRC();
    _crcPauseTrigger = CRC();
    _crcTriggerGuy = CRC();
    _crcEndTrigger = CRC();
    _crcInterruptTrigger = CRC();
    _crcCursorBox = CRC();
    _cNetworkManualTrigger = CRC();
    _uniqueID = -1;
    _pCacheCore = nullptr;
    _pRoot = nullptr;
    _bUseTriggerList = false;
    _bCursorBox = false;
    _pCursorBox = nullptr;
    _bCursorBoxActive = false;
    _fTimeDelay = 0.0f;
    _bBravoCinematic = false;
    _bResetPos = false;
    _bCinematicMode = false;
    _bCommonCinematic = false;
    _bWaitForPlayerOnTeam = false;
    _bWaitForPlayerOnRoot = false;
    _bForceCameraToRoot = false;
    _bUseTriggerGuy = false;
    _bReactivate = false;
    _bTimedReactivate = false;
    _bLoadSaveAfter = false;
    _fTimeToReactivate = 0.0f;
    _bIdleCinematic = false;
    _fMinIdleDelay = 0.0f;
    _fMaxIdleDelay = 0.0f;
    _idleChooser = IDLE_CHOOSE_RANDOM_NO_REPEATS;
    _bRestrictOrders = false;
    _bInterruptOnOrder = false;
    _bInterruptVO = false;
    _bPriority = false;
    _bLowPriority = false;
    _bNoThreatTrigger = false;
    _bKillOnThreat = false;
    _bAllowBoredom = false;
    _bLateKill = false;
    _bLoadInstant = false;
    _bWaitForIdle = false;
    _IdleWaitTimer = 0.0f;
    _ActionSetupFailedHandler.Init(*this);
    _CID = GetCID();
}

CActivateCinematic::~CActivateCinematic() {
    if (_pCursorBox) {
        MovementCursor().RemoveCinemaTrigger(_pCursorBox);
        _pCursorBox->RemPassiveRef();
    }
}

bool CActivateCinematic::Setup() {
    // Makes the named triggers, so that they exist when somebody sets or reads them.
    CScriptManager::Get().CreateTrigger(_crcEndTrigger);
    CScriptManager::Get().CreateTrigger(_crcInterruptTrigger);
    CScriptManager::Get().CreateTrigger(_crcKillTrigger);
    CScriptManager::Get().CreateTrigger(_crcPauseTrigger);
    if (!_bWaitForIdle)
        _IdleWaitTimer = -1.0f;
    return true;
}

void CActivateCinematic::OnActivate(bool Activated) {
    Setup();
    CreateScriptAction(this, crcOnKill, CScriptManager::Get().CreateTrigger(_crcKillTrigger), 0.0f);
    CreateScriptAction(this, crcOnCache, CScriptManager::Get().CreateTrigger(_crcTriggerGuy), 0.0f);
    if (!_bUseTriggerList || bFlood)
        OnDelay();
    else
        CreateScriptAction(this, crcOnDelay, SetupTriggerFromParsed(_lTriggerList, _lBooleanList, nullptr), 0.0f);
}

void CActivateCinematic::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CScript::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE:
        SavePtr(pStream, _pCursorBox);
        break;
    case LSP_LINK_LOAD:
        _pCursorBox = static_cast<CBoxTrigger *>(LoadPtr(pStream));
        if (_pCursorBox)
            _pCursorBox->AddPassiveRef();
        break;
    case LSP_SAVE:
        pStream->WriteBit(_bCursorBoxActive);
        pStream->WriteBits(_uniqueID, 32);
        break;
    case LSP_LOAD:
        _bCursorBoxActive = pStream->ReadBit();
        if (_bCursorBoxActive && _pCursorBox)
            MovementCursor().AddCinemaTrigger(_pCursorBox, _CID);
        _uniqueID = pStream->ReadBits(32);
        if (!_bWaitForIdle)
            _IdleWaitTimer = -1.0f;
        break;
    default:
        break;
    }
}

bool CActivateCinematic::OnDeactivateBoxTrigger() {
    if (!_pCursorBox)
        return false;
    KillScriptAction(this, crcOnPlay, true);
    _bCursorBoxActive = false;
    MovementCursor().RemoveCinemaTrigger(_pCursorBox);
    CreateScriptAction(this, crcOnActivateBoxTrigger, SetupTriggerFromParsed(_lTriggerList, _lBooleanList, nullptr),
            0.0f);
    _pCursorBox->RemPassiveRef();
    _pCursorBox = nullptr;
    return false;
}

ZeroMsgHandlerResult CActivateCinematic::HandleMsg(MActionSetupFailed &Msg, const ZeroMsgInfo &) {
    if (Msg._CID != _CID)
        return PROCESSED_MSGRES;
    KillScriptAction(this, crcOnPlay, true);
    CAITeam *pTeam = CAIManager::Get().GetTeamByCRC(Msg._Team, false);
    const auto soldierOf = [](CCore *pCore) { return pCore &&
            pCore->_pActor ? pCore->_pActor->GetSoldierPtr() : nullptr; };
    CAISoldier *pSoldier = nullptr;
    if (Msg._BuddyTeam < BUDDY_TEAM_0) {
        pSoldier = soldierOf(pTeam->_pLeaderAI);
    } else {
        pSoldier = soldierOf(pTeam->_pBuddyTeams[Msg._BuddyTeam]->_pLeaderAI);
        if (!pSoldier && Msg._BuddyTeam == BUDDY_TEAM_1) {
            pSoldier = pTeam->FindSoldierByStartingRole(CAISoldier::ROLE_GRENADIER, false);
            if (!pSoldier || !pSoldier->_pCore)
                pSoldier = pTeam->FindSoldierByStartingRole(CAISoldier::ROLE_RIFLEMAN, false);
        } else if (!pSoldier) {
            pSoldier = pTeam->GetLeader();
        }
    }
    _pCacheCore = pSoldier ? pSoldier->_pCore : nullptr;
    OnPlay();
    return PROCESSED_MSGRES;
}

int CActivateCinematic::GetCID() {
    return ++s_MaxCID;
}

bool CActivateCinematic::OnKill() {
    KillAllScriptActions(this);
    if (CCinematic *pCinematic = CCinematicManager::Get().FindPlayingOrQueuedCinematic(_uniqueID, nullptr))
        pCinematic->Kill();
    CreateScriptAction(this, crcOnCinemaKilled, CCinematicKilledTrigger::CreateTrigger(_uniqueID), 0.0f);
    CreateScriptAction(this, crcOnCinemaEnded, CCinematicTrigger::CreateTrigger(_uniqueID), 0.0f);
    return false;
}

bool CActivateCinematic::OnPause() {
    CManualTrigger::SetManualTrigger(_crcPauseTrigger, true, CRC());
    return false;
}

bool CActivateCinematic::OnCache() {
    // The trigger has just fired: its core is the trigger guy, until it is false again.
    CExpression *pExp = CScriptManager::Get()._pLastExpression;
    _pCacheCore = pExp->GetCore();
    CTrigger tGuy(pExp);
    CreateScriptAction(this, crcOnExitTrigger, !tGuy, 0.0f);
    return false;
}

bool CActivateCinematic::OnExitTrigger() {
    CreateScriptAction(this, crcOnCache, CScriptManager::Get().CreateTrigger(_crcTriggerGuy), 0.0f);
    return false;
}

bool CActivateCinematic::OnDelay() {
    if (_fTimeDelay != 0.0f)
        CreateScriptAction(this, crcOnActivateBoxTrigger, CTimerTrigger::CreateTrigger(_fTimeDelay, false, true, false),
                0.0f);
    else
        OnActivateBoxTrigger();
    return false;
}

bool CActivateCinematic::OnActivateBoxTrigger() {
    if (!_bCursorBox) {
        OnPlay();
        return false;
    }
    const CTrigger tBox = CScriptManager::Get().CreateTrigger(_crcCursorBox);
    _pCursorBox = static_cast<CBoxTrigger *>(tBox.GetExpression());
    if (!_pCursorBox)
        return false;
    _pCursorBox->AddPassiveRef();
    _bCursorBoxActive = true;
    MovementCursor().AddCinemaTrigger(_pCursorBox, _CID);
    if (_bUseTriggerList) {
        CTrigger tActivate = SetupTriggerFromParsed(_lTriggerList, _lBooleanList, nullptr);
        if (tActivate.IsCreated())
            CreateScriptAction(this, crcOnDeactivateBoxTrigger, !tActivate, 0.0f);
    }
    return false;
}

int CActivateCinematic::StartCinematic(CIncidentalCinematicSetup *pSetup) {
    if (_bIdleCinematic)
        return CCinematicManager::Get().StartIdleCinematic(pSetup, _fMinIdleDelay, _fMaxIdleDelay,
                static_cast<CinemaIdleChooser>(_idleChooser), -1);
    return CCinematicManager::Get().StartIncidentalCinematic(pSetup);
}

bool CActivateCinematic::OnPlay() {
    if (_bCursorBox) {
        _bCursorBoxActive = false;
        MovementCursor().RemoveCinemaTrigger(_pCursorBox);
    }
    if (!GetRoot())
        return false;
    KillScriptAction(this, crcOnKill, true);
    CreateScriptAction(this, crcOnKill, CScriptManager::Get().CreateTrigger(_crcKillTrigger), 0.0f);
    bool bUseBravoCinematic = false;
    if (_bBravoCinematic && _pRoot->_LastRootTeam)
        bUseBravoCinematic = _pRoot->_LastRootTeam->GetRoot()->IsAlpha();
    KillScriptAction(this, crcOnPlay, true);
    if (CScriptManager::Get()._IHateWaiting > 0) {
        CScriptManager::Get()._IHateWaiting--;
        CManualTrigger::SetManualTrigger(_crcInterruptTrigger, true, CRC());
        OnCinemaEnded();
        return false;
    }
    CIncidentalCinematicSetup *pSetup = new CIncidentalCinematicSetup(_pRoot, _crcCinematic, _bCinematicMode,
            !_bCommonCinematic, _bWaitForPlayerOnTeam, _bWaitForPlayerOnRoot, _bForceCameraToRoot, _bRestrictOrders,
            _bInterruptOnOrder, _bPriority, _bLowPriority, _bInterruptVO, _bNoThreatTrigger, _IdleWaitTimer,
            _bAllowBoredom, _bLateKill ? 5 : 0, _bLoadInstant);
    if (bUseBravoCinematic)
        pSetup->_cinematicCRC = _crcBravoCinematic;
    _uniqueID = StartCinematic(pSetup);
    CreateScriptAction(this, crcOnCinemaEnded, CCinematicTrigger::CreateTrigger(_uniqueID), 0.0f);
    CreateScriptAction(this, crcOnCinemaKilled, CCinematicKilledTrigger::CreateTrigger(_uniqueID), 0.0f);
    CreateScriptAction(this, crcOnPause, CCinematicPausedTrigger::CreateTrigger(_uniqueID), 0.0f);
    if (_bKillOnThreat)
        CreateScriptAction(this, crcOnKill, CThreatTrigger::CreateTrigger(_pRoot), 0.0f);
    return false;
}

bool CActivateCinematic::GetRoot() {
    if (_bCursorBox)
        KillScriptAction(this, crcOnDeactivateBoxTrigger, true);
    CCore *pRoot = nullptr;
    if (_bUseTriggerGuy) {
        CTrigger tGuy = CScriptManager::Get().CreateTrigger(_crcTriggerGuy);
        if (tGuy && tGuy.Evaluate())
            if (CCore *pCore = tGuy.GetCore())
                _pCacheCore = pCore;
        pRoot = _pCacheCore;
    } else {
        pRoot = CSpawnManager::Get().GetCore(_crcRootSoldier);
        if (!pRoot) {
            CRC crcGroup;
            if (_crcRootSoldier == CRC("ALPHA"))
                crcGroup = CFactionManager::Get().GetUSAlpha();
            else if (_crcRootSoldier == CRC("BRAVO"))
                crcGroup = CFactionManager::Get().GetUSBravo();
            else if (_crcRootSoldier == CRC("CHARLIE"))
                crcGroup = CFactionManager::Get().GetUSCharlie();
            else
                pRoot = FindWildcard(_crcRootSoldier);
            if (crcGroup.GetCRC()) {
                CGroup *pGroup = CGroupManager::Get().GetGroup(crcGroup);
                if (!pGroup)
                    return false;
                if (pGroup->GetTeam() && pGroup->GetTeam()->GetRoot()->GetLeader())
                    pRoot = pGroup->GetTeam()->GetRoot()->GetLeader()->_pCore;
                else if (pGroup->_memberList.GetFirst())
                    pRoot = pGroup->_memberList.GetFirst()->info;
            }
        }
    }
    if (!pRoot)
        return false;
    _pRoot = pRoot;
    return true;
}

bool CActivateCinematic::OnCinemaKilled() {
    CManualTrigger::SetManualTrigger(_crcInterruptTrigger, true, CRC());
    return false;
}

bool CActivateCinematic::OnCinemaEnded() {
    KillAllScriptActions(this);
    CManualTrigger::SetManualTrigger(_crcEndTrigger, true, CRC());
    CTrigger tActivate = SetupTriggerFromParsed(_lTriggerList, _lBooleanList, nullptr);
    if (!tActivate.IsCreated() || (!_bReactivate && !_bTimedReactivate))
        return false;
    CreateScriptAction(this, crcOnCache, CScriptManager::Get().CreateTrigger(_crcTriggerGuy), 0.0f);
    if (_bReactivate) {
        CreateScriptAction(this, crcOnWaitForReactivate, !tActivate, 0.0f);
    } else if (_bTimedReactivate) {
        CTrigger tTimed = CTimerTrigger::CreateTrigger(_fTimeToReactivate, false, true, false);
        CreateScriptAction(this, crcOnPlay, tActivate && tTimed, 0.0f);
    }
    return false;
}

bool CActivateCinematic::OnLoadSaveAfter() {
    return false;
}

bool CActivateCinematic::OnWaitForReactivate() {
    CreateScriptAction(this, _fTimeDelay == 0.0f ? crcOnPlay : crcOnDelay,
            SetupTriggerFromParsed(_lTriggerList, _lBooleanList, nullptr), 0.0f);
    return false;
}

void CActivateCinematic::ParseLine(const char *token, char *buf) {
    if (!str::CompareNoCase("crcRootSoldier", token)) {
        _crcRootSoldier = GetCRC(buf);
    } else if (!str::CompareNoCase("cinematicCRC", token)) {
        _crcCinematic = GetCRC(buf);
    } else if (!str::CompareNoCase("bBravoCinematic", token)) {
        _bBravoCinematic = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("crcBravoCinematic", token)) {
        _crcBravoCinematic = GetCRC(buf);
    } else if (!str::CompareNoCase("bCinematicMode", token)) {
        _bCinematicMode = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("bAllowBoredom", token)) {
        _bAllowBoredom = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("bUseTriggerGuy", token)) {
        _bUseTriggerGuy = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("bLoadSaveAfter", token)) {
        _bLoadSaveAfter = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("TriggerGuy", token)) {
        _crcTriggerGuy = GetCRC(buf);
    } else if (!str::CompareNoCase("bEventCinematic", token)) {
        _bCommonCinematic = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("tEndTrigger", token)) {
        _crcEndTrigger = GetCRC(buf);
    } else if (!str::CompareNoCase("tInterruptTrigger", token)) {
        _crcInterruptTrigger = GetCRC(buf);
    } else if (!str::CompareNoCase("UseTriggerList", token)) {
        _bUseTriggerList = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("Trigger", token)) {
        ParseTriggerItem(buf, _lTriggerList, _lBooleanList);
    } else if (!str::CompareNoCase("Reactivate", token)) {
        _bReactivate = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("TimedReactivate", token)) {
        _bTimedReactivate = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("ReactivateTime", token)) {
        _fTimeToReactivate = GetFloat(buf);
    } else if (!str::CompareNoCase("KillTrigger", token)) {
        _crcKillTrigger = GetCRC(buf);
    } else if (!str::CompareNoCase("PauseTrigger", token)) {
        _crcPauseTrigger = GetCRC(buf);
    } else if (!str::CompareNoCase("fTimeDelay", token)) {
        _fTimeDelay = GetFloat(buf);
    } else if (!str::CompareNoCase("bCursorBox", token)) {
        _bCursorBox = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("CursorBox", token)) {
        _crcCursorBox = GetCRC(buf);
    } else if (!str::CompareNoCase("bWaitForIdle", token)) {
        _bWaitForIdle = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("IdleWaitTimer", token)) {
        _IdleWaitTimer = GetFloat(buf);
    } else if (!str::CompareNoCase("bWaitForPlayerOnTeam", token)) {
        _bWaitForPlayerOnTeam = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("bWaitForPlayerOnRoot", token)) {
        _bWaitForPlayerOnRoot = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("bForceCameraToRoot", token)) {
        _bForceCameraToRoot = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("bIdleCinematic", token)) {
        _bIdleCinematic = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("IdleDelayMin", token)) {
        _fMinIdleDelay = GetFloat(buf);
    } else if (!str::CompareNoCase("IdleDelayMax", token)) {
        _fMaxIdleDelay = GetFloat(buf);
    } else if (!str::CompareNoCase("IdleChoosing", token)) {
        switch (GetCRC(buf).GetCRC()) {
        case 0x8778d95a: _idleChooser = IDLE_CHOOSE_RANDOM_WITH_REPEATS; break;
        case 0x2318c27a: _idleChooser = IDLE_CHOOSE_RANDOM_NO_REPEATS; break;
        case 0x7ac30587: _idleChooser = IDLE_CHOOSE_SEQUENTIAL; break;
        case 0x3357b779: _idleChooser = IDLE_CHOOSE_RANDOM_BOOKEND_START; break;
        case 0xd242fe55: _idleChooser = IDLE_CHOOSE_RANDOM_BOOKEND_END; break;
        case 0x493ffc99: _idleChooser = IDLE_CHOOSE_RANDOM_BOOKEND_BOTH; break;
        }
    } else if (!str::CompareNoCase("bRestrictOrders", token)) {
        _bRestrictOrders = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("bInterruptOnOrder", token)) {
        _bInterruptOnOrder = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("bInterruptVO", token)) {
        _bInterruptVO = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("bPriority", token)) {
        _bPriority = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("bLowPriority", token)) {
        _bLowPriority = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("bNoThreatTrigger", token)) {
        _bNoThreatTrigger = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("bKillOnThreat", token)) {
        _bKillOnThreat = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("bLateKill", token)) {
        _bLateKill = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("bLoadInstant", token)) {
        _bLoadInstant = GetInt(buf) == 1;
    }
    if (_bReactivate)
        _bTimedReactivate = false;
}

CScriptAction *CActivateCinematic::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

void CActivateCinematic::Cleanup() {
    s_MaxCID = 0x20000;
}

}  // namespace fswth
