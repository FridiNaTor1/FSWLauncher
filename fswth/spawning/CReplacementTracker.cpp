#include "fswth/spawning/CReplacementTracker.h"

#include "engine/platform/log.h"
#include "engine/platform/whole_file.h"
#include "fswth/ai/CAIActor.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

namespace {

constexpr int REPLACEMENT_SAVE_VERSION = 4;
constexpr uint32_t REPLACEMENT_SAVE_SIZE = 0xc00;

// "MT_Saved01" to "MT_Saved08"
CRC GetSavedTriggerName(int i) {
    const char digit[2] = {static_cast<char>('1' + i), 0};
    return CRC(CalcLowerCRC(digit, CRC("MT_Saved0").GetCRC()));
}

CCampaign &GetCurrentCampaign() {
    return CCampaignManager::_pCampaignManager->GetCampaign(CSettings::_pSettings->_currentCampaign);
}

}  // namespace

CReplacementTracker::CReplacementTracker() {
    _levelData._cLevelName = CRC();
    _savedTriggers[0] = nullptr;
    _savedTriggers[1] = nullptr;
    _savedTriggers[2] = nullptr;
    _savedTriggers[3] = nullptr;
    _savedTriggers[4] = nullptr;
    _savedTriggers[5] = nullptr;
    _savedTriggers[6] = nullptr;
    _savedTriggers[7] = nullptr;
    // Unset in the original
    _bLevelFound = false;
}

CReplacementTracker::~CReplacementTracker() {
    ClearData();
}

void CReplacementTracker::ClearData() {
    _levelData.ClearData();
    _bLevelFound = false;
    _bUnread = false;
    for (CExpression *&pTrigger : _savedTriggers) {
        if (pTrigger) {
            pTrigger->RemPassiveRef();
            pTrigger = nullptr;
        }
    }
    _failedReplacements.RemoveAll();
}

void CReplacementTracker::RemoveFailedReplacementsFromDeadList() {
    ZeroList<CRC> &deadList = _levelData._deadCoreList;
    for (auto *pNode = _failedReplacements.GetFirst(); pNode; pNode = pNode->next) {
        for (auto deadIter = deadList.GetHead(); deadIter; ++deadIter) {
            if (pNode->info->_cCoreName == *deadIter) {
                deadIter = deadList.Remove(deadIter);
                if (!deadIter)
                    break;
            }
        }
    }
}

void CReplacementTracker::RecordFailedReplacement(CCore *pCore) {
    if (pCore)
        _failedReplacements.Append(pCore);
}

void CReplacementTracker::RecordReplacement(CCore *pOriginal, CCore *pReplacement) {
    if (!pOriginal || !pReplacement)
        return;
    for (auto *pNode = _levelData._replacementActions.GetFirst(); pNode; pNode = pNode->next) {
        if (pNode->info._cReplacementCore == pOriginal->_cCoreName) {
            pNode->info._cReplacementCore = pReplacement->_cCoreName;
            return;
        }
    }
    CReplacementAction repAction;
    repAction._cOriginalCore = pOriginal->_cCoreName;
    repAction._cReplacementCore = pReplacement->_cCoreName;
    _levelData._replacementActions.Append(repAction);
}

void CReplacementTracker::InitializeCores() {
    CSpawnManager &spawnManager = CSpawnManager::Get();
    for (auto *pNode = _levelData._deadCoreList.GetFirst(); pNode; pNode = pNode->next) {
        CCore *pCore = spawnManager.GetCore(pNode->info);
        if (!pCore)
            continue;
        if (pCore->_pActor) {
            pCore->SetSpawnPosition(pCore->_pActor->GetFeetPos());
            spawnManager.DespawnCore(pCore);
        }
        pCore->_bDiedPreviousLevel = true;
    }
    for (auto *pNode = _levelData._replacementActions.GetFirst(); pNode; pNode = pNode->next) {
        CCore *pOriginal = spawnManager.GetCore(pNode->info._cOriginalCore);
        CCore *pReplacement = spawnManager.GetCore(pNode->info._cReplacementCore);
        if (!pOriginal || !pReplacement || !pOriginal->_pCurrentGroup)
            continue;
        pReplacement->ReplacementCoreCopy(pOriginal);
        const ZeroVector3 vSpawnPos = pOriginal->GetSpawnPosition();
        CGroup *pOriginalGroup = pOriginal->_pCurrentGroup;
        CGroupDefinition *pDefinition = CGroupManager::Get().GetGroupDefinition(pOriginalGroup->_crcGroupName);
        pDefinition->AddCore(pReplacement);
        pDefinition->RemoveCore(pOriginal);
        pOriginal->DetachFromGroup();
        pReplacement->AttachToGroup(pOriginalGroup);
        CLocator spawnLoc(vSpawnPos, pReplacement->GetSpawnDirection(), CRC("SpawnStart"));
        spawnManager.SpawnCore(pReplacement, &spawnLoc, &spawnLoc, true, false);
    }
    CPlayerManager::Get().UpdateAllControlLists();
}

void CReplacementTracker::RecordDeath(CCore *pCore) {
    if (!pCore || pCore->_eType != CCore::CT_SOLDIER)
        return;
    if (pCore->_cFaction != CFactionManager::Get().GetSinglePlayerFaction()->_crcFactionName)
        return;
    if (!_levelData._deadCoreList.Find(pCore->_cCoreName))
        _levelData._deadCoreList.Append(pCore->_cCoreName);
}

void CReplacementTracker::CreateTriggers() {
    for (int i = 0; i < 8; i++) {
        const CRC cName = GetSavedTriggerName(i);
        CTrigger temp = CScriptManager::Get().CreateTrigger(cName);
        CExpression *pTrigger = temp._pExp;
        if (!pTrigger)
            pTrigger = CManualTrigger::FindTrigger(cName);
        if (!pTrigger) {
            temp = CManualTrigger::CreateTrigger(false, true, cName);
            pTrigger = temp._pExp;
        }
        _savedTriggers[i] = pTrigger;
        if (pTrigger)
            pTrigger->AddPassiveRef();
    }
}

void CReplacementTracker::InitializeTriggers() {
    for (int i = 0; i < 8; i++)
        CManualTrigger::SetManualTrigger(GetSavedTriggerName(i), (_levelData._triggerValues & (1 << i)) != 0, CRC(0));
}

void CReplacementTracker::Initialize() {
    if (!_savedTriggers[0])
        CreateTriggers();
    InitializeTriggers();
    InitializeCores();
}

void CReplacementTracker::LoadData() {
    _levelData.ClearData();
    _levelData._cLevelName = CSettings::_pSettings->_currentLevel;
    CCampaign &campaign = GetCurrentCampaign();
    // The data of the level before this one is the start of this one's
    CRC cPreviousLevel(0);
    for (int i = 0; i < campaign._LevelCount; i++) {
        if (campaign._Levels[i].displayName == _levelData._cLevelName) {
            if (i > 0)
                cPreviousLevel = campaign._Levels[i - 1].displayName;
            break;
        }
    }
    CBitStream stream(REPLACEMENT_SAVE_SIZE);
    const fsw::FileRead read = CProfileManager::_pProfileManager->ReadReplacementSave(&stream);
    _bLevelFound = false;
    _bUnread = read == fsw::FileRead::Failed;
    if (read != fsw::FileRead::Whole)
        return;
    stream.ReadI32();  // the version
    const int iNumLevels = static_cast<int>(stream.ReadI32());
    CLevelReplacementData tempData;
    bool bPreviousFound = false;
    for (int i = 0; i < iNumLevels && !bPreviousFound; i++) {
        tempData.LoadData(&stream);
        if (tempData._cLevelName == cPreviousLevel) {
            _levelData._deadCoreList = tempData._deadCoreList;
            _levelData._replacementActions = tempData._replacementActions;
            _levelData._triggerValues = tempData._triggerValues;
            bPreviousFound = true;
        }
        if (tempData._cLevelName == _levelData._cLevelName)
            _bLevelFound = true;
    }
}

void CReplacementTracker::SaveData() {
    RemoveFailedReplacementsFromDeadList();
    if (!_levelData._cLevelName.GetCRC())
        return;
    _levelData._triggerValues = 0;
    for (int i = 0; i < 8; i++) {
        bool bTrigValue = false;
        CManualTrigger::GetManualTrigger(GetSavedTriggerName(i), bTrigValue);
        if (bTrigValue)
            _levelData._triggerValues |= static_cast<unsigned char>(1 << i);
    }
    CBitStream oldData(REPLACEMENT_SAVE_SIZE), newData(REPLACEMENT_SAVE_SIZE);
    const fsw::FileRead read = CProfileManager::_pProfileManager->ReadReplacementSave(&oldData);
    if (read == fsw::FileRead::Failed) {  // the other missions' would be gone
        fsw::log::print("this mission's replacements are not kept: the file can't be read now");
        return;
    }
    const bool bSaved = read == fsw::FileRead::Whole;
    int iVersion = 0;
    if (bSaved)
        iVersion = static_cast<int>(oldData.ReadI32());
    newData.WriteI32(REPLACEMENT_SAVE_VERSION);
    const int iNumLevels = static_cast<int>(oldData.ReadI32());
    if (bSaved && iVersion == REPLACEMENT_SAVE_VERSION) {
        if (_bUnread) {
            const uint32_t lLevels = oldData.TellBit();
            CLevelReplacementData level;
            for (int i = 0; i < iNumLevels && !_bLevelFound; i++) {
                level.LoadData(&oldData);
                _bLevelFound = level._cLevelName == _levelData._cLevelName;
            }
            oldData.SeekBit(lLevels);
        }
        newData.WriteI32(_bLevelFound ? iNumLevels : iNumLevels + 1);
        for (int i = 0; i < iNumLevels; i++) {
            CLevelReplacementData oldLevelData;
            oldLevelData.LoadData(&oldData);
            if (_bLevelFound && oldLevelData._cLevelName == _levelData._cLevelName)
                _levelData.SaveData(&newData);
            else
                oldLevelData.SaveData(&newData);
        }
        if (!_bLevelFound)
            _levelData.SaveData(&newData);
    } else {
        newData.WriteI32(1);
        _levelData.SaveData(&newData);
    }
    CProfileManager::_pProfileManager->SaveReplacementSave(&newData);
}

void CLevelReplacementData::LoadData(CBitStream *pStream) {
    ClearData();
    _cLevelName = pStream->ReadCRC();
    const int iNumActions = static_cast<int>(pStream->ReadI32());
    const int iNumDead = static_cast<int>(pStream->ReadI32());
    for (int i = 0; i < iNumActions; i++) {
        CReplacementAction action;
        action._cOriginalCore = pStream->ReadCRC();
        action._cReplacementCore = pStream->ReadCRC();
        _replacementActions.Append(action);
    }
    for (int i = 0; i < iNumDead; i++)
        _deadCoreList.Append(pStream->ReadCRC());
    _triggerValues = pStream->ReadI8();
}

void CLevelReplacementData::SaveData(CBitStream *pStream) {
    pStream->WriteCRC(_cLevelName);
    pStream->WriteI32(_replacementActions.GetCount());
    pStream->WriteI32(_deadCoreList.GetCount());
    for (auto *pNode = _replacementActions.GetFirst(); pNode; pNode = pNode->next) {
        pStream->WriteCRC(pNode->info._cOriginalCore);
        pStream->WriteCRC(pNode->info._cReplacementCore);
    }
    for (auto *pNode = _deadCoreList.GetFirst(); pNode; pNode = pNode->next)
        pStream->WriteCRC(pNode->info);
    pStream->WriteI8(_triggerValues);
}

void CReplacementTracker::GetFinalDeadCoreList(ZeroList<CRC> &deadCoreList) {
    deadCoreList.RemoveAll();
    CCampaign &campaign = GetCurrentCampaign();
    if (campaign._LevelCount < 1)
        return;
    const CamLevel &level = campaign._Levels[campaign._LevelCount - 1];
    CBitStream stream(REPLACEMENT_SAVE_SIZE);
    const bool bSaved = CProfileManager::_pProfileManager->GetReplacementSave(&stream);
    _bLevelFound = false;
    if (!bSaved)
        return;
    stream.ReadI32();  // the version
    const int iNumLevels = static_cast<int>(stream.ReadI32());
    CLevelReplacementData tempData;
    for (int i = 0; i < iNumLevels; i++) {
        tempData.LoadData(&stream);
        if (tempData._cLevelName == level.displayName) {
            for (auto *pNode = tempData._deadCoreList.GetFirst(); pNode; pNode = pNode->next)
                deadCoreList.Append(pNode->info);
            break;
        }
    }
}

void CReplacementTracker::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_LINK_SAVE) {
        pStream->WriteCRC(_levelData._cLevelName);
        pStream->WriteI32(_levelData._deadCoreList.GetCount());
        pStream->WriteI32(_levelData._replacementActions.GetCount());
        for (auto *pNode = _levelData._deadCoreList.GetFirst(); pNode; pNode = pNode->next)
            pStream->WriteCRC(pNode->info);
        for (auto *pNode = _levelData._replacementActions.GetFirst(); pNode; pNode = pNode->next) {
            pStream->WriteCRC(pNode->info._cOriginalCore);
            pStream->WriteCRC(pNode->info._cReplacementCore);
        }
        pStream->WriteI8(_levelData._triggerValues);
        pStream->WriteBit(_bLevelFound);
        for (CExpression *pTrigger : _savedTriggers)
            CLoadSave::SavePtr(pStream, pTrigger);
    } else if (pass == LSP_LINK_LOAD) {
        _levelData.ClearData();
        _levelData._cLevelName = pStream->ReadCRC();
        const int iDeadSize = static_cast<int>(pStream->ReadI32());
        const int iReplacementSize = static_cast<int>(pStream->ReadI32());
        for (int i = 0; i < iDeadSize; i++)
            _levelData._deadCoreList.Append(pStream->ReadCRC());
        for (int i = 0; i < iReplacementSize; i++) {
            CReplacementAction repAction;
            repAction._cOriginalCore = pStream->ReadCRC();
            repAction._cReplacementCore = pStream->ReadCRC();
            _levelData._replacementActions.Append(repAction);
        }
        _levelData._triggerValues = pStream->ReadI8();
        _bLevelFound = pStream->ReadBit();
        for (CExpression *&pTrigger : _savedTriggers) {
            pTrigger = static_cast<CExpression *>(CLoadSave::LoadPtr(pStream));
            if (pTrigger)
                pTrigger->AddPassiveRef();
        }
    }
}

CReplacementNetworkPacket::CReplacementNetworkPacket() {
    ClearData();
}

void CReplacementNetworkPacket::ClearData() {
    for (CReplacementAction &action : _pRepActionList) {
        action._cOriginalCore = 0;
        action._cReplacementCore = 0;
    }
    for (CRC &cDead : _pDeadList)
        cDead = 0;
    _triggerValues = 0;
    _cLevelName = 0;
}

void CReplacementTracker::LoadDataIntoPacket(CReplacementNetworkPacket &packet) {
    CSpawnManager &spawnManager = CSpawnManager::Get();
    packet._cLevelName = _levelData._cLevelName;
    packet._triggerValues = _levelData._triggerValues;
    int iCount = 0;
    for (auto *pNode = _levelData._replacementActions.GetFirst(); pNode && iCount < 10; pNode = pNode->next) {
        const CReplacementAction &action = pNode->info;
        if (action._cOriginalCore.GetCRC() && action._cReplacementCore.GetCRC() &&
                spawnManager.GetCore(action._cOriginalCore) && spawnManager.GetCore(action._cReplacementCore))
            packet._pRepActionList[iCount++] = action;
    }
    iCount = 0;
    for (auto *pNode = _levelData._deadCoreList.GetFirst(); pNode && iCount < 26; pNode = pNode->next) {
        if (pNode->info.GetCRC() && spawnManager.GetCore(pNode->info))
            packet._pDeadList[iCount++] = pNode->info;
    }
}

void CReplacementTracker::LoadDataFromPacket(const CReplacementNetworkPacket &packet) {
    ClearData();
    _levelData._cLevelName = packet._cLevelName;
    _levelData._triggerValues = packet._triggerValues;
    for (const CReplacementAction &action : packet._pRepActionList) {
        if (action._cOriginalCore.GetCRC() && action._cReplacementCore.GetCRC())
            _levelData._replacementActions.Append(action);
    }
    for (const CRC &cDead : packet._pDeadList) {
        if (cDead.GetCRC())
            _levelData._deadCoreList.Append(cDead);
    }
}

CLevelReplacementData::CLevelReplacementData() {
    _cLevelName = 0;
    _triggerValues = 0;  // unset in the original
}

void CLevelReplacementData::ClearData() {
    _cLevelName = 0;
    _replacementActions.RemoveAll();
    _deadCoreList.RemoveAll();
    _triggerValues = 0;
}

}  // namespace fswth
