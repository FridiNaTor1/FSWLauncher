#include "fswth/script/gameplayobjects/CKOH_Hill.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/main/Constants.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/CBoxTrigger.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

CKOH_HillData::CKOH_HillData() {
    _cHillArea = CRC();
    _cHillCenter = CRC();
    _fHillRadius = 0.0f;
    _cFactionControlMessage = CRC();
    _cGlobalControlMessage = CRC();
    _cCapturedTrigger = CRC();
    _controlCondition = CC_EXCLUDE;
}

void CKOH_HillData::ClearData() {
    _cHillArea = CRC();
    _cHillCenter = CRC();
    _fHillRadius = 0.0f;
    _cFactionControlMessage = CRC();
    _cGlobalControlMessage = CRC();
    _cCapturedTrigger = CRC();
    _controlCondition = CC_EXCLUDE;
}

CKOH_Hill::CKOH_Hill() {
    _pHillArea = nullptr;
    CKOH_Hill::ClearData();
}

CKOH_Hill::CKOH_Hill(int iID) : CPhysicalObject(iID) {
    _pHillArea = nullptr;
    CKOH_Hill::ClearData();
}

void CKOH_Hill::ClearData() {
    CPhysicalObject::ClearData();
    _data.ClearData();
    _objectType = HILL;
    _cControllingFaction = CRC();
    _pLocator = nullptr;
    _pControlGroupDef = nullptr;
    if (_pHillArea) {
        _pHillArea->RemPassiveRef();
        _pHillArea = nullptr;
    }
    _factionControlDataList.RemoveAll();
    for (auto *pNode = CFactionManager::Get()._factionList.GetFirst(); pNode; pNode = pNode->next) {
        CKOH_FactionControlData factionControlData;
        factionControlData._cFactionName = pNode->info->_crcFactionName;
        _factionControlDataList.Append(factionControlData);
    }
}

void CKOH_Hill::SetData(const CKOH_HillData &data) {
    ClearData();
    _data = data;
    _pLocator = CScriptManager::Get().GetLocator(_data._cHillCenter);
    const CTrigger tTempHillArea = CScriptManager::Get().CreateTrigger(_data._cHillArea);
    _pHillArea = static_cast<CBoxTrigger *>(tTempHillArea.GetExpression());
    if (_pHillArea)
        _pHillArea->AddPassiveRef();
    _pControlGroupDef = CGroupManager::Get().GetGroupDefinition(_data._cControlGroup);
}

CKOH_Hill::~CKOH_Hill() {
    if (_pHillArea)
        _pHillArea->RemPassiveRef();
}

void CKOH_Hill::Update(float fElapsedTime) {
    CPhysicalObject::Update(fElapsedTime);
    if (!_bActive)
        return;
    _cControllingFaction = CRC();
    for (auto *pNode = _factionControlDataList.GetFirst(); pNode; pNode = pNode->next)
        pNode->info._iSoldiersPresent = 0;
    bool bNoThreats = true;
    for (auto *pNode = CSpawnManager::Get()._aiActorList.GetFirst();
            pNode && bNoThreats && _cControllingFaction != NO_FACTION; pNode = pNode->next) {
        CAIActor *pActor = pNode->info;
        CCore *pCore = pActor->_pCore;
        if (pActor->IsOut() || !CoreInControlGroup(pCore) || !PositionInControlArea(pActor->GetFeetPos()))
            continue;
        if (_cControllingFaction == 0)
            _cControllingFaction = pCore->_cFaction;
        switch (_data._controlCondition) {
        case CKOH_HillData::CC_EXCLUDE:
            if (_cControllingFaction != pCore->_cFaction)
                _cControllingFaction = NO_FACTION;
            break;
        case CKOH_HillData::CC_OUTNUMBER:
            if (CKOH_FactionControlData *pData = GetFactionControlData(pCore->_cFaction))
                ++pData->_iSoldiersPresent;
            break;
        case CKOH_HillData::CC_NOTHREATS:
            if (_cControllingFaction != pCore->_cFaction)
                _cControllingFaction = NO_FACTION;
            if (_cControllingFaction != NO_FACTION && pActor->_ThreatTracker.ChooseThreat())
                bNoThreats = false;
            break;
        }
    }
    if (_data._controlCondition == CKOH_HillData::CC_EXCLUDE) {
        // the original counts heads for the condition that has none counted (it means CC_OUTNUMBER): a hill of this kind
        // is nobody's
        int iMost = 0;
        bool bTie = false;
        for (auto *pNode = _factionControlDataList.GetFirst(); pNode; pNode = pNode->next) {
            const int iPresent = pNode->info._iSoldiersPresent;
            if (iPresent <= 0)
                continue;
            if (iPresent == iMost) {
                bTie = true;
            } else if (iPresent > iMost) {
                iMost = iPresent;
                bTie = false;
            }
        }
        _cControllingFaction = iMost > 0 && !bTie ? CRC() : NO_FACTION;
    }
    CKOH_FactionControlData *pData = GetFactionControlData(_cControllingFaction);
    if (pData)
        pData->_fControlTime += fElapsedTime;
    else
        _cControllingFaction = NO_FACTION;
    CManualTrigger::SetManualTrigger(_data._cCapturedTrigger, pData != nullptr, CRC());
}

bool CKOH_Hill::CoreInControlGroup(CCore *pCore) {
    return pCore && (!_pControlGroupDef || _pControlGroupDef->ContainsCore(pCore));
}

bool CKOH_Hill::PositionInControlArea(const ZeroVector3 &vPos) {
    if (_pLocator)
        return CAISoldier::CloseToPoint(vPos, _pLocator->_position, _data._fHillRadius);
    return _pHillArea && _pHillArea->PointInside(vPos, nullptr) && _pHillArea->GetHeightDiff(vPos) <= 1.5f;
}

CKOH_FactionControlData *CKOH_Hill::GetFactionControlData(CRC cFaction) {
    for (auto *pNode = _factionControlDataList.GetFirst(); pNode; pNode = pNode->next)
        if (pNode->info._cFactionName == cFaction)
            return &pNode->info;
    return nullptr;
}

void CKOH_Hill::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CPhysicalObject::LoadSave(pStream, pass);
}

CRC CKOH_Hill::GetControllingFaction() {
    return _cControllingFaction;  // inlined
}

CKOH_FactionControlData::CKOH_FactionControlData() {
    ClearData();  // inlined
}

void CKOH_FactionControlData::ClearData() {
    _cFactionName = CRC();  // inlined
    _fControlTime = 0.0f;
    _iSoldiersPresent = 0;
}

}  // namespace fswth
