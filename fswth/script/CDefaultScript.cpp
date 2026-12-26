#include "fswth/script/CDefaultScript.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/cinematics/eventcinematics/CKillCam.h"
#include "fswth/effects/xbeffects/MovieEffect.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/input/InputSysRumble.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/loadsave/LoadSaveList.h"
#include "fswth/main/MissionHandler.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/runtime/local_players.h"
#include "fswth/script/CHumanScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/behaviors/scriptbehaviors/CActivatePopup.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/script/triggers/CTimerTrigger.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

[[maybe_unused]] static const CRC s_acrcTags[13] = {CRC(0x2d73be4a), CRC(0x20309893), CRC(0x24f18524),
        CRC(0x3ab6d521), CRC(0x3e77c896), CRC(0x3334ee4f), CRC(0x37f5f3f8), CRC(0xfba4e45), CRC(0xb7b53f2),
        CRC(0xbf9557e8), CRC(0xbb544a5f), CRC(0xb6176c86), CRC(0xb2d67131)};
CDefaultScript *CDefaultScript::singleton;
bool g_bMissionFailedAndMessageBoxPending;
CRC crcMissionSuccess("script.generic.mission_success");
[[maybe_unused]] static CRC crcOnLose = RegisterScriptAction<CDefaultScript>(&CDefaultScript::OnLose,
        CRC("CDefaultScript::OnLose"));
[[maybe_unused]] static CRC crcOnOuttro = RegisterScriptAction<CDefaultScript>(&CDefaultScript::OnOuttro,
        CRC("CDefaultScript::OnOuttro"));
[[maybe_unused]] static CRC crcOnStop = RegisterScriptAction<CDefaultScript>(&CDefaultScript::OnStop,
        CRC("CDefaultScript::OnStop"));
[[maybe_unused]] static CRC crcOnReturnControl = RegisterScriptAction<CDefaultScript>(&CDefaultScript::OnReturnControl, CRC("CDefaultScript::OnReturnControl"));
[[maybe_unused]] static CRC crcOnNeedAid = RegisterScriptAction<CDefaultScript>(&CDefaultScript::OnNeedAid,
        CRC("CDefaultScript::OnNeedAid"));

CDefaultScript &CDefaultScript::Get() {
    if (!singleton)
        singleton = new CDefaultScript;
    return *singleton;
}

CDefaultScript::CDefaultScript() {
    _bUseCinematic = false;
    _cCinematic = CRC("E_DefaultEndGame");
    _cText = CRC("MISSION FAILURE: Too many US Soldier casualties!");
    _fDelay = 10.0f;
    _pDownedSoldier = nullptr;
    _nNumMenDown = 0;
    _bGameHasBeenSaved = false;
    _crcFailureSound = CRC();
    _bWon = false;
    // Unset in the original until OnActivate
    _MaxDown = 0;
    _MaxDead = 0;
}

CDefaultScript::~CDefaultScript() {
    singleton = nullptr;
}

bool CDefaultScript::Setup() {
    _nNumMenDown = 0;
    return true;
}

void CDefaultScript::OnActivate(bool Activated) {
    Setup();
    _bGameHasBeenSaved = false;
    _MaxDown = 3;
    _MaxDead = 2;
}

CLoadSave::TSaveLoadError CDefaultScript::IsReadyToSave() {
    return _pDownedSoldier ? eFailure : eSuccess;
}

void CDefaultScript::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    _bGameHasBeenSaved = true;
    CScript::LoadSave(pStream, pass);
    if (pass == LSP_LINK_SAVE) {
        CLoadSave::SavePtr(pStream, _pDownedSoldier);
    } else if (pass == LSP_LINK_LOAD) {
        _pDownedSoldier = static_cast<CAISoldier *>(CLoadSave::LoadPtr(pStream));
    } else if (pass == LSP_SAVE) {
        pStream->WriteI8(_AttackerList.GetCount());
        for (auto *pNode = _AttackerList.GetFirst(); pNode; pNode = pNode->next) {
            const Attacker &attacker = pNode->info;
            pStream->WriteCRC(attacker._cName);
            pStream->WriteBit(attacker._bUseCinematic);
            pStream->WriteCRC(attacker._cCinematic);
            pStream->WriteCRC(attacker._cText);
            pStream->WriteF32(attacker._fDelay);
        }
    } else if (pass == LSP_LOAD) {
        for (int n = pStream->ReadBits(8); n > 0; n--) {
            Attacker attacker;
            attacker._cName = pStream->ReadCRC();
            attacker._bUseCinematic = pStream->ReadBit();
            attacker._cCinematic = pStream->ReadCRC();
            attacker._cText = pStream->ReadCRC();
            attacker._fDelay = pStream->ReadF32();
            _AttackerList.Append(attacker);
        }
        // Two values that nothing writes; nothing sets _pDownedSoldier either (and the game does save with a man down)
        if (_pDownedSoldier) {
            pStream->ReadBits(32);
            pStream->ReadBits(32);
        }
        Setup();
    }
}

bool CDefaultScript::OnOuttro() {
    OnStop();
    return false;
}

void CDefaultScript::Win() {
    CScriptManager::Get()._bGameSuccess = true;
    KillAllScriptActions(this);
}

void CDefaultScript::Win(const char *sNextLevel) {
    Win();
    _bWon = true;
    _cNextLevel = CRC(sNextLevel);
    const CTrigger tStopDelay = CTimerTrigger::CreateTrigger(5.0f, false, true, false);
    CreateScriptAction(this, crcOnOuttro, tStopDelay, 0.0f);
}

void CDefaultScript::EndGame(CRC cWinCinematic, CRC cLoseCinematic, int Priority, float fDelay, CCore *pVictim, const ZeroList<CRC> &WinnerList, CRC cNextLevel, bool bSepia) {
    if (CScriptManager::Get()._bGameOver)
        return;
    CScriptManager::Get()._bGameOver = true;
    CCinematicManager &cinematics = CCinematicManager::Get();
    cinematics.SetCineractiveMode(true);
    local_players::ForEach([] { g_HUDStateMachine->SetDefaultState(); });
    if (bSepia)
        cinematics.EnableSepia();
    else
        XBMovieEffect::Get()._IsEnabled = false;
    if (WinnerList.GetCount() > 0) {
        const CRC winner = WinnerList.GetFirst()->info;
        CScoreManager::s_pMe->_cWinningFaction = winner;
        CScoreManager::s_pMe->_fGameEndTime = ZeroTime::GetSimTime()._fCurrentTime;
        if (CFaction *pFaction = CFactionManager::Get().GetFaction(winner))
            CManualTrigger::SetManualTrigger(pFaction->_cVictoryTrig, true, CRC());
    }
    // Only the kill camera needs the delay
    if (cinematics._KillCam->_DeadGuys.GetCount() < 1 && cinematics._KillCam->_pPairsToAdd.GetCount() < 1)
        fDelay = 0.0f;
    _fDelay = fDelay;
    _cNextLevel = cNextLevel;
    CreateScriptAction(this, crcOnOuttro, CManualTrigger::GetTrueTrigger(), _fDelay);
    if (!CCampaignManager::Get().IsVSMultiplayer() &&
            CFactionManager::Get()._crcSinglePlayerFaction == CScoreManager::s_pMe->_cWinningFaction)
        CSpawnManager::Get().SaveReplacementData();
}

bool CDefaultScript::OnLose() {
    if (CScriptManager::Get()._bGameOver)
        return false;
    _cNextLevel = CRC();
    CScriptManager::Get()._bGameOver = true;
    CCinematicManager::Get().SetCineractiveMode(true);
    KillAllScriptActions(this);
    if (_crcFailureSound.NotEmpty() && !_bUseCinematic)
        PlaySound(_crcFailureSound);
    const EntityID id = _tLoseTrigger ? _tLoseTrigger.GetEntity() : EntityID();
    if (id.IsValid()) {
        // Who shot the last man decides what is shown
        const auto *pScript = static_cast<CHumanScript *>(CEntityScript::FindEntityScriptByID(id));
        const CCore *pAttacker = static_cast<CAISoldier *>(pScript->_pActor)->_pShooterQueue;
        CAISoldier *pSoldier = pAttacker && pAttacker->_pActor ? pAttacker->_pActor->GetSoldierPtr() : nullptr;
        if (pSoldier)
            if (const Attacker *pInfo = FindAttacker(pSoldier->_Label)) {
                _bUseCinematic = pInfo->_bUseCinematic;
                _cCinematic = pInfo->_cCinematic;
                _cText = pInfo->_cText;
                _fDelay = pInfo->_fDelay;
            }
    }
    // The original also looks up the team leader of alpha and makes a timer for OnStop here, and drops both.
    return false;
}

void CDefaultScript::KillLose() {
    KillScriptAction(this, crcOnLose, true);
}

bool CDefaultScript::OnStop() {
    MissionHandler &mission = MissionHandler::Get();
    if (!mission._bPaused) {
        mission._bPaused = true;
        CSoundEngine::_pInstance->Pause(CSoundEngine::CATEGORY_EFFECTS);
        CSoundEngine::_pInstance->Pause(CSoundEngine::CATEGORY_SPEECH);
        CReplayManager::Get()._bPaused = true;
        local_players::ForEach([] { g_InputSysRumbleManager->KillRumble(); });
    }
    CScoreManager::s_pMe->_bWantDisplay = true;
    CSettings::_pSettings->_bLevelFinished = true;
    CActivatePopup::pCurrent = nullptr;
    return false;
}

bool CDefaultScript::OnReturnControl() {
    OnIntro();
    return false;
}

bool CDefaultScript::OnNeedAid() {
    const ZeroList<EntityID> &men = _tManDownTrigger.GetEntityList();
    for (auto *pNode = men.GetFirst(); pNode; pNode = pNode->next) {
        auto *pScript = static_cast<CHumanScript *>(CEntityScript::FindEntityScriptByID(pNode->info));
        const bool bDead = pScript->_pActor ? pScript->_pActor->IsDead() : pScript->_bDead;
        if (!bDead) {
            if (!_DownedList.Find(pNode->info)) {
                _DownedList.Append(pNode->info);
                pScript->NeedAid();
            }
        } else if (!_DeadList.Find(pNode->info)) {
            _DownedList.Append(pNode->info);
            _DeadList.Append(pNode->info);
        }
    }
    ZeroList<CCore *> kPeople;
    CAIManager::Get().GetHumanTargetList(kPeople);
    int nWaiting = 0;
    for (auto *pNode = kPeople.GetFirst(); pNode; pNode = pNode->next) {
        CAISoldier *pSoldier = pNode->info->_pActor ? pNode->info->_pActor->GetSoldierPtr() : nullptr;
        if (pSoldier && pSoldier->_bRejoinTeam)
            nWaiting++;
    }
    if (_MaxDown < _DownedList.GetCount() + nWaiting)
        OnLose();
    return false;
}

void CDefaultScript::Treated(CHumanScript *pScript) {
    _DownedList.Remove(pScript->_ID);
    KillScriptAction(this, crcOnNeedAid, true);
}

void CDefaultScript::NoAid(CHumanScript *pScript) {
    _DeadList.Append(pScript->_ID);
    if (_MaxDead < _DeadList.GetCount())
        OnLose();
}

CScriptAction *CDefaultScript::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

void CDefaultScript::AddAttacker(const CDefaultScript::Attacker &attacker) {
    _AttackerList.Append(attacker);  // inlined
}

void CDefaultScript::SetEndGameInfo(bool bUseCinematic, CRC cCinematic, CRC cText, float fDelay) {
    _bUseCinematic = bUseCinematic;
    _cCinematic = cCinematic;
    _cText = cText;
    _fDelay = fDelay;  // inlined
}

void CDefaultScript::GetEndGameInfo(bool &bUseCinematic, CRC &cCinematic, CRC &cText, float &fDelay) {
    bUseCinematic = _bUseCinematic;
    cCinematic = _cCinematic;
    cText = _cText;
    fDelay = _fDelay;  // inlined
}

bool CDefaultScript::HasGameBeenSaved() {
    return _bGameHasBeenSaved;  // inlined
}

bool CDefaultScript::OnIntro() {
    return false;
}

void CDefaultScript::KillNoAid() {}

const CDefaultScript::Attacker *CDefaultScript::FindAttacker(const CRC cName) {
    for (auto *pNode = _AttackerList.GetFirst(); pNode; pNode = pNode->next)
        if (pNode->info._cName == cName)
            return &pNode->info;
    return nullptr;
}

void CDefaultScript::RemoveAttacker(const CRC cName) {
    // The original goes on from the entry it has just freed.
    for (auto *pNode = _AttackerList.GetFirst(); pNode;) {
        auto *pNext = pNode->next;
        if (pNode->info._cName == cName)
            _AttackerList.Remove(pNode);
        pNode = pNext;
    }
}

const char *CDefaultScript::GetDebugName() const {
    return "CDefaultScript";
}

}  // namespace fswth
