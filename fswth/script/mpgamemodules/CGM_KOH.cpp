#include "fswth/script/mpgamemodules/CGM_KOH.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CMultiplayerGameManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/gameplayobjects/CKOH_Hill.h"

namespace fswth {

CGM_KOH::CGM_KOH() {
    _bGameOver = false;
    _moduleType = KOH;
    _data._winCondition = CGM_KOHSetup::WC_ONEHILL;
}

CGM_KOH::CGM_KOH(CMultiplayerGameManager *pManager) : CMPGameModule(pManager) {
    _bGameOver = false;
    _moduleType = KOH;
    _data._winCondition = CGM_KOHSetup::WC_ONEHILL;
}

CGM_KOH::~CGM_KOH() {}

void CGM_KOH::SetData(const CGM_KOHSetup &setup) {
    _data._winCondition = setup._winCondition;
    _data._fWinTime = setup._fWinTime;
    _data._cMsgTime = setup._cMsgTime;
    _data._cCompletedTrigger = setup._cCompletedTrigger;
    _data._cMsgKey = setup._cMsgKey;
    _data._cMsgHighlight = setup._cMsgHighlight;
    _data._cMsgTrigger = setup._cMsgTrigger;
    _data._bResetTimerOnFail = setup._bResetTimerOnFail;
    _data._bSetVictoryTrigger = setup._bSetVictoryTrigger;
    _data._bPauseGameplayTimers = setup._bPauseGameplayTimers;
}

void CGM_KOH::Reset() {
    _bGameOver = false;
}

void CGM_KOH::Update(float fElapsedTime) {
    UpdateWinCondition(fElapsedTime);
}

void CGM_KOH::UpdateWinCondition(float fElapsedTime) {
    if (_bGameOver)
        return;
    int iActiveHills = 0;
    ResetVictoryHillsControlled();
    for (auto *pNode = CScriptManager::Get()._pMPGameManager->_baseObjectList.GetFirst(); pNode; pNode = pNode->next) {
        if (!pNode->info->_bActive || pNode->info->_objectType != CBaseObject::HILL)
            continue;
        ++iActiveHills;
        if (auto *pData = GetFactionVictoryData(static_cast<CKOH_Hill *>(pNode->info)->_cControllingFaction))
            ++pData->_iHillsControlled;
    }
    int iMost = 0;
    bool bTie = false;
    for (auto *pNode = _victoryData.GetFirst(); pNode; pNode = pNode->next) {
        const int iHills = pNode->info._iHillsControlled;
        if (iHills > iMost) {
            iMost = iHills;
            bTie = false;
        } else if (iHills == iMost && iMost > 0) {
            bTie = true;
        }
    }
    if (_data._winCondition == CGM_KOHSetup::WC_MOSTHILLS && (bTie || iMost == 0)) {
        ResetVictoryTimers();
        return;
    }
    for (auto *pNode = _victoryData.GetFirst(); pNode; pNode = pNode->next) {
        const int iHills = pNode->info._iHillsControlled;
        bool bInControl = false;
        switch (_data._winCondition) {
        case CGM_KOHSetup::WC_ONEHILL:
            bInControl = iHills >= 1;
            break;
        case CGM_KOHSetup::WC_ALLHILLS:
            bInControl = iHills == iActiveHills;
            break;
        case CGM_KOHSetup::WC_MOSTHILLS:
            bInControl = iHills == iMost;
            break;
        }
        if (bInControl)
            pNode->info._fControlTime += fElapsedTime;
        else if (_data._bResetTimerOnFail)
            pNode->info._fControlTime = 0.0f;
    }
}

CGM_KOH::CFactionVictoryData *CGM_KOH::GetFactionVictoryData(CRC cFaction) {
    for (auto *pNode = _victoryData.GetFirst(); pNode; pNode = pNode->next)
        if (pNode->info._cFaction == cFaction)
            return &pNode->info;
    return nullptr;
}

void CGM_KOH::ResetVictoryHillsControlled() {
    for (auto *pNode = _victoryData.GetFirst(); pNode; pNode = pNode->next)
        pNode->info._iHillsControlled = 0;
}

void CGM_KOH::ResetVictoryTimers() {
    for (auto *pNode = _victoryData.GetFirst(); pNode; pNode = pNode->next)
        pNode->info._fControlTime = 0.0f;
}

void CGM_KOH::Render(ZeroCamera *pCamera) {}

CGM_KOH::CFactionVictoryData::CFactionVictoryData() {
    _fControlTime = 0.0f;  // inlined
    _iHillsControlled = 0;
}

CGM_KOHSetup::CGM_KOHSetup() {
    _winCondition = WC_MOSTHILLS;  // inlined
    _fWinTime = 0.0f;
    _cMsgTime = 0.0f;
    _bResetTimerOnFail = false;
    _bSetVictoryTrigger = false;
    _bPauseGameplayTimers = false;
}

}  // namespace fswth
