#include "fswth/script/behaviors/scriptbehaviors/CCreateStatusTrigger.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CSoldierCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CCreateStatusTrigger> g_CCreateStatusTrigger("[CCreateStatusTriggerDescriptor]");
CRC crcOnUpdate = RegisterScriptAction<CCreateStatusTrigger>(&CCreateStatusTrigger::OnUpdate,
        CRC("CCreateStatusTrigger::OnUpdate"));

CCreateStatusTrigger::CCreateStatusTrigger() {
    _bCarrying = false;
    _bIncapacitated = false;
    _bWillReplace = false;
    _crcTriggerName = CRC();
    _crcSoldier = CRC();
    _pLastUnitCore = nullptr;
    // Unset in the original
    _LastState = 0;
}

void CCreateStatusTrigger::OnActivate(bool active) {
    _tManualTrigger = CScriptManager::Get().CreateTrigger(_crcTriggerName);
    if (!_tManualTrigger.IsCreated())
        return;
    _LastState = -1;
    _pLastUnitCore = CSpawnManager::Get().GetCore(_crcSoldier);
    CreateScriptAction(this, crcOnUpdate, CManualTrigger::GetTrueTrigger(), 0.0f);
}

void CCreateStatusTrigger::SetFalse() {
    if (_LastState == 0)
        return;
    CManualTrigger::SetManualTrigger(_crcTriggerName, false, CRC());
    _LastState = 0;
}

void CCreateStatusTrigger::SetTrue() {
    if (_LastState == 1)
        return;
    CManualTrigger::SetManualTrigger(_crcTriggerName, true, CRC());
    _LastState = 1;
}

bool CCreateStatusTrigger::OnUpdate() {
    if (CCore *pCore = CSpawnManager::Get().GetCore(_crcSoldier))
        _pLastUnitCore = pCore;
    CCore *pCore = _pLastUnitCore;
    CAISoldier *pSoldier = nullptr;
    if (pCore && pCore->_eType == CCore::CT_SOLDIER && pCore->_pActor)
        pSoldier = pCore->_pActor->GetSoldierPtr();
    if (!pSoldier) {
        if (_bIncapacitated)
            SetTrue();
        else
            SetFalse();
        return true;
    }
    bool bState = true;
    if (_bCarrying) {
        const CSoldier *pBody = pSoldier->_pSoldier->GetSoldier();
        bState = pBody && pBody->_pCarriedBody;
    }
    if (bState && _bIncapacitated)
        bState = pSoldier->IsOut();
    if (bState && _bWillReplace && pSoldier->IsOut()) {
        // No replacement comes when too many are down, or when somebody of a lower role waits for one too.
        if (const CGroupDefinition *pDef = CGroupManager::Get().GetGroupDefinition(_crcWatch)) {
            const CCore *pBefore = nullptr;
            int lost = 0;
            for (auto *node = pDef->_coreList.GetFirst(); node; node = node->next) {
                CCore *pOther = node->info;
                if (pOther->_pActor && pOther->_pActor->IsOut()) {
                    if (pOther->_eType == CCore::CT_SOLDIER &&
                            static_cast<CSoldierCore *>(pOther)->_iRole < static_cast<CSoldierCore *>(pCore)->_iRole)
                        pBefore = pOther;
                    lost++;
                }
                lost += pOther->_iNumberOfDeaths;
            }
            if (lost > 3 || (lost > 2 && pBefore))
                bState = false;
        }
    }
    if (bState)
        SetTrue();
    else
        SetFalse();
    return true;
}

void CCreateStatusTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CScript::LoadSave(pStream, pass);
    if (pass == LSP_SAVE) {
        SavePtr(pStream, _pLastUnitCore);
        pStream->WriteBits(_LastState, 32);
    } else if (pass == LSP_LOAD) {
        _pLastUnitCore = static_cast<CCore *>(LoadPtr(pStream));
        _LastState = pStream->ReadBits(32);
    }
}

void CCreateStatusTrigger::ParseLine(const char *sToken, char *buf) {
    if (!str::CompareNoCase("crcSoldier", sToken))
        _crcSoldier = GetCRC(buf);
    else if (!str::CompareNoCase("ManualTrigger", sToken))
        _crcTriggerName = GetCRC(buf);
    else if (!str::CompareNoCase("bCarrying", sToken))
        _bCarrying = GetInt(buf) != 0;
    else if (!str::CompareNoCase("bIncapacitated", sToken))
        _bIncapacitated = GetInt(buf) != 0;
    else if (!str::CompareNoCase("bWillBeReplaced", sToken))
        _bWillReplace = GetInt(buf) != 0;
    else if (!str::CompareNoCase("Watch", sToken))
        _crcWatch = GetCRC(buf);
}

CScriptAction *CCreateStatusTrigger::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CCreateStatusTrigger::GetDebugName() const {
    return "CCreateStatusTrigger";
}

}  // namespace fswth
