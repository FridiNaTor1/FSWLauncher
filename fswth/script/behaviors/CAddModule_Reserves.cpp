#include "fswth/script/behaviors/CAddModule_Reserves.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/spawning/CSpawnManager.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CAddModule_Reserves> g_CAddModule_Reserves("[CAddModule_ReservesDescriptor]");
CRC CAddModule_Reserves::_cOnStart = RegisterScriptAction<CAddModule_Reserves>(&CAddModule_Reserves::OnStart,
        CRC("CAddModule_Reserves::OnStart"));

CAddModule_Reserves::CAddModule_Reserves() {
    _cFaction = CRC();
    _cReservesUseOrder = CRC();
    _cFodderGroup = CRC();
    _bGainReserveOnKill = false;
    _iInitialReserves = 0;
}

bool CAddModule_Reserves::Setup() {
    return true;
}

void CAddModule_Reserves::OnActivate(bool bActivated) {
    const TDifficulty difficulty = CRulesManager::Get()._Difficulty;
    if ((!_bEasy && difficulty == DIFFICULTY_EASY) ||
            (!_bHard && (difficulty == DIFFICULTY_HARD || difficulty == DIFFICULTY_IRON)))
        return;
    if (bActivated)
        OnStart();
}

bool CAddModule_Reserves::OnStart() {
    if (CFaction *pFaction = CFactionManager::Get().GetFaction(_cFaction)) {
        pFaction->_bReserveOnKill = _bGainReserveOnKill;
        pFaction->_iReserves = _iInitialReserves < 0 ? -1 : _iInitialReserves;
        if (_cReservesUseOrder == CRC("last"))
            pFaction->_reserveSpawning = CFaction::RS_LAST;
        else if (_cReservesUseOrder == CRC("never"))
            pFaction->_reserveSpawning = CFaction::RS_NEVER;
        else if (_cReservesUseOrder == CRC("first"))
            pFaction->_reserveSpawning = CFaction::RS_FIRST;
    }
    for (auto *pNode = _recruitmentNodes.GetFirst(); pNode; pNode = pNode->next) {
        CSpawnNode *pSpawnNode = CSpawnManager::Get().FindSpawnNode(pNode->info);
        pSpawnNode->_cFodderGroup = _cFodderGroup;
        pSpawnNode->_cFodderFaction = _cFaction;
    }
    return false;
}

void CAddModule_Reserves::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Faction", sToken))
        _cFaction = GetCRC(buf);
    else if (!str::CompareNoCase("ReservesSpawning", sToken))
        _cReservesUseOrder = GetCRC(buf);
    else if (!str::CompareNoCase("FodderGroup", sToken))
        _cFodderGroup = GetCRC(buf);
    else if (!str::CompareNoCase("ReservesOnKill", sToken))
        _bGainReserveOnKill = GetInt(buf) == 1;
    else if (!str::CompareNoCase("InitialReserves", sToken))
        _iInitialReserves = GetInt(buf);
    else if (!str::CompareNoCase("GenericString", sToken))
        _recruitmentNodes.Append(GetCRC(buf));
}

CScriptAction *CAddModule_Reserves::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CAddModule_Reserves::GetDebugName() const {
    return "CAddModule_Reserves";
}

}  // namespace fswth
