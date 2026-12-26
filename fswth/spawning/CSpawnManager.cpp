#include "fswth/spawning/CSpawnManager.h"

#include "engine/once.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAISquad.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/vo/CAIVOManager.h"
#include "fswth/ai/vo/CAIVOSubscriber.h"
#include "fswth/hud/dpadguide/CHUDDPad.h"
#include "fswth/hud/hud_indicators/HUDRadar.h"
#include "fswth/hud/hud_misc/HUDFacade.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/loadsave/LoadSaveList.h"
#include "fswth/main/Constants.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/objects/CObjectiveManager.h"
#include "fswth/objects/props/CProp.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/unported.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CMultiplayerGameManager.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/behaviors/CReplacements.h"
#include "fswth/script/gameplayobjects/CContainerObject.h"
#include "fswth/script/gameplayobjects/CFlagObject.h"
#include "fswth/script/gameplayobjects/CSoldierStorage.h"
#include "fswth/script/triggers/CBoxTrigger.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCivilianCore.h"
#include "fswth/spawning/cores/CSoldierCore.h"
#include "fswth/spawning/cores/CVehicleCore.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

namespace {

// A count below zero has no end; one that has an end stops at none left.
void ChangeCount(int &iCount, int iDelta) {
    if (iCount < 0)
        return;
    iCount += iDelta;
    if (iCount < 0)
        iCount = 0;
}

CCampaign &GetCurrentCampaign() {
    return CCampaignManager::_pCampaignManager->GetCampaign(CSettings::_pSettings->_currentCampaign);
}

template <typename T>
T GetRandomItem(const ZeroList<T> &list) {
    unsigned int index = CRandomManager::Get()._aiRand.GetRand(list.count);
    auto *pNode = list.first;
    while (pNode && index-- > 0)
        pNode = pNode->next;
    return pNode->info;
}

CLocator GetSpawnStart(CCore *pCore, const ZeroVector3 &vPosition) {
    return CLocator(vPosition, pCore->GetSpawnDirection(), CRC("SpawnStart"));
}

}  // namespace

CSpawnManager *CSpawnManager::s_pThis;
CRC CSpawnEncounter::crcSwitchOn = RegisterScriptAction<CSpawnEncounter>(&CSpawnEncounter::SwitchOn,
        CRC("CSpawnEncounter::SwitchOn"));
CRC CSpawnEncounter::crcSwitchOff = RegisterScriptAction<CSpawnEncounter>(&CSpawnEncounter::SwitchOff,
        CRC("CSpawnEncounter::SwitchOff"));
CSpawnManager::SpawnDisplaySettings CSpawnManager::_disp;

bool EncounterSort(CSpawnEncounter *const &a, CSpawnEncounter *const &b) {
    return b->_iPriority < a->_iPriority;
}

CSpawnManager &CSpawnManager::Get() {
    return fsw::Once([]() -> auto & {
        static CSpawnManager singleton;
        return singleton;
    });
}

CSpawnManager::CSpawnManager() {
    ClearData();
    s_pThis = this;
}

CSpawnManager::~CSpawnManager() {
    ClearData();
}

void CSpawnManager::ClearData() {
    _encounterList.DeleteAll();
    _preactivateList.RemoveAll();
    _presetNodeList.RemoveAll();
    ClearActorList();
    _coreActivationQueue.RemoveAll();
    _CoreList.DeleteAll();
    _CoresByName.clear();
    _DespawnList.RemoveAll();
    _KillList.RemoveAll();
    _fMaxEntityCost = 16.0f;
    _fRespawnDelay = 0.0f;
    _CubbyRubbles.ReleaseAll();
    _CubbyRubbleLocators.RemoveAll();
    _replacementTracker.ClearData();
    _SpawnNodeList.RemoveAll();
    _disp._bOn = false;
    _disp._bNodes = true;
    _disp._bStats = true;
    _disp._cSelectedEncounter = 0;
    _disp._bQueue = false;
    _disp._bActiveCores = true;
    _disp._bSwitches = true;
    _disp._bTickets = true;
    _iSoldiersReplaced = 0;
    _repNetPacket.ClearData();
}

void CSpawnManager::SetSpawnCountLimit(int iNewLimit) {
    _fMaxEntityCost = iNewLimit;
}

void CSpawnManager::Shutdown() {
    ClearData();
}

void CSpawnManager::SetupReplacementPacket() {
    _replacementTracker.LoadData();
    _replacementTracker.LoadDataIntoPacket(_repNetPacket);
}

void CSpawnManager::SaveReplacementData() {
    if (!CCampaignManager::_pCampaignManager->IsVSMultiplayer())
        _replacementTracker.SaveData();
}

void CSpawnManager::ClearActorList() {
    for (auto it = _aiActorList.GetHead(); it; it++)
        (*it)->_pCore->DestroyEntity();
    _aiActorList.RemoveAll();
}

void CSpawnManager::EndgameAutoHeal() {
    // The original only looks up the soldier of each actor.
}

void CSpawnManager::AddSpawnNode(CPath *pPath) {
    if (pPath->_kLocatorList.GetCount() > 0)
        _SpawnNodeList.Append(CSpawnNode(pPath));
}

CSpawnNode *CSpawnManager::GetSpawnNode(CRC crcSpawnNode) {
    return FindSpawnNode(crcSpawnNode);
}

bool CSpawnManager::BelowMultiplayerSpawnLimit(CCore *pCore) {
    if (GetCurrentCampaign()._bMultiplayer) {
        CPlayer *const pPlayer = pCore->_pControllingPlayer;
        CFaction *const pFaction = CFactionManager::Get().GetFaction(pCore->_cFaction);
        if (pPlayer && pFaction && !pFaction->_bUseSquadInterface)
            return GetCharacterCountByPlayer(pPlayer) < 4;
    }
    return true;
}

int CSpawnManager::GetCharacterCountByPlayer(CPlayer *pPlayer) {
    if (!pPlayer)
        return 0;
    int iCount = 0;
    for (auto *pNode = pPlayer->_controlledCoreList.first; pNode; pNode = pNode->next) {
        CCore *const pCore = pNode->info;
        if (!pCore->_pActor)
            continue;
        if (pCore->_eType == CCore::CT_VEHICLE &&
                pCore->_pActor->GetVehiclePtr()->GetVehicle()->_eVehicleState == VEHICLE_STATE_DEAD)
            continue;
        iCount++;
    }
    return iCount;
}

void CSpawnManager::InitializeActiveCharacters() {
    for (auto *pNode = _CoreList.first; pNode; pNode = pNode->next) {
        CCore *const pCore = pNode->info;
        if ((pCore->_eType == CCore::CT_CIVILIAN || pCore->_eType == CCore::CT_SOLDIER) && pCore->_bStartsActive)
            SpawnCore(pCore);
    }
}

void CSpawnManager::SpawnCore(CCore *pCore) {
    CLocator spawnPos = GetSpawnStart(pCore, pCore->GetSpawnPosition());
    SpawnCore(pCore, &spawnPos, &spawnPos, false, false);
}

void CSpawnManager::SpawnCore(CCore *pCore, const ZeroVector3 &vSpawnLocation) {
    CLocator spawnPos = GetSpawnStart(pCore, vSpawnLocation);
    SpawnCore(pCore, &spawnPos, &spawnPos, false, false);
}

void CSpawnManager::SpawnCore(CCore *pCore, CLocator *pStart, CLocator *pEnd, bool bReplacement, bool bPlayVO) {
    if (pCore->_coreState == CCore::CSTATE_ACTIVE)
        return;
    if (!BelowMultiplayerSpawnLimit(pCore)) {
        pCore->_coreState = CCore::CSTATE_INACTIVE;
        return;
    }
    pCore->_coreState = CCore::CSTATE_ACTIVE;
    pCore->SetSpawnPosition(pStart->_position);
    CAIActor *const pActor = pCore->CreateEntity();
    _aiActorList.Append(pActor);
    pCore->_pScript->SetActive(true);
    pActor->GetSoldierPtr()->_pSoldier->SetInitialPosition(pStart->_position);
    if (CAISoldier *const pSoldier = pCore->GetAISoldier()) {
        pSoldier->UpdateCaches(true);
        if (CGroupMemberScript *const pScript = pCore->GetGroupMemberScript())
            pScript->BeginSpawn(pStart, pEnd, bReplacement, bPlayVO);
        if (bReplacement)
            HUDFacade::SoldierSpawned(pCore, true);
        pCore->_coreStats._iTimesSpawned++;
    }
}

void CSpawnManager::SpawnReplacementCore(CCore *pCore, CLocator *pStart, CLocator *pEnd) {
    SpawnCore(pCore, pStart, pEnd, true, false);
}

void CSpawnManager::InitializeSpawnPools() {
    for (auto *pNode = _encounterList.first; pNode; pNode = pNode->next) {
        CSpawnEncounter *const pEncounter = pNode->info;
        CGroupDefinition *const pGroup = CGroupManager::Get().GetGroupDefinition(pEncounter->_cGroupName);
        if (!pGroup)
            continue;
        pEncounter->_characterList.RemoveAll();
        for (auto *pCore = pGroup->_coreList.first; pCore; pCore = pCore->next)
            pEncounter->_characterList.Append(pCore->info);
    }
}

void CSpawnManager::LoadReplacementData() {
    if (CPlayerManager::Get()._PlayerList.GetCount() > 1 &&
            !CCampaignManager::_pCampaignManager->IsVSMultiplayer()) {
        _replacementTracker.LoadDataFromPacket(_repNetPacket);
        return;
    }
    _replacementTracker.LoadData();
    _replacementTracker.LoadDataIntoPacket(_repNetPacket);
}

void CSpawnManager::InitializeEncounterParentSlots() {
    for (auto *pNode = _encounterList.first; pNode; pNode = pNode->next) {
        CSpawnEncounter *const pEncounter = pNode->info;
        CCore *const pCore = pEncounter->_characterList.count > 0 ? pEncounter->_characterList.first->info : nullptr;
        if (!pCore)
            continue;
        if (CSlot *const pSlot = CFactionManager::Get().GetSlot(pCore))
            pEncounter->_pParentSlot = pSlot;
    }
}

void CSpawnManager::UpdateSpawnNodes(float fElapsedTime) {
    for (auto *pNode = _SpawnNodeList.first; pNode; pNode = pNode->next)
        if (pNode->info._eStatus != CSpawnNode::DESTROYED)
            pNode->info.Update(fElapsedTime);
}

void CSpawnManager::UpdateCoreDeactivations(float fElapsedTime) {
    // As in the original, the one after a removed core waits for the next frame.
    auto despawned = _DespawnList.GetHead();
    while (despawned) {
        CCore *const pCore = *despawned;
        if (pCore->_pActor->IsBusy()) {
            pCore->_pActor->KillActions(true, nullptr, false, false, AER_ABORTED);
        } else {
            _aiActorList.Remove(pCore->_pActor);
            pCore->DestroyEntity();
            despawned = _DespawnList.Remove(despawned);
            if (!despawned)
                break;
        }
        despawned++;
    }
    auto killed = _KillList.GetHead();
    while (killed) {
        CCore *const pCore = *killed;
        pCore->UpdateSpawnDelayCounter(fElapsedTime);
        CHuman *const pHuman = pCore->GetHuman();
        if (pHuman && !(pHuman->_Flags & ZeroObject::FLAG_HIDDEN))
            pHuman->SetHidden(true);
        if (pCore->_fSpawnDelayCounter <= 0.0f) {
            if (pCore->_pActor->IsBusy()) {
                pCore->_pActor->KillActions(true, nullptr, false, false, AER_ABORTED);
            } else {
                pCore->_iNumberOfDeaths++;
                _aiActorList.Remove(pCore->_pActor);
                pCore->DestroyEntity();
                killed = _KillList.Remove(killed);
                if (!killed)
                    break;
            }
        }
        killed++;
    }
}

void CSpawnManager::Update(float fElapsedTime, bool bForceUpdate) {
    UpdateSpawnNodes(fElapsedTime);
    UpdateCoreDeactivations(fElapsedTime);
    UpdateActiveEncounters(fElapsedTime, bForceUpdate);
    SpawnEntities(fElapsedTime);
    const float fQueueCost = GetActivationQueueCost();
    const float fOverCost = fQueueCost - GetAvailableEntityCost();
    if (fOverCost > 0.0f)
        RequestDespawns(static_cast<int>(fOverCost + 0.5f));
    if (!bForceUpdate)
        CFactionManager::Get().Update(fElapsedTime);
}

bool CSpawnManager::ForceUpdate() {
    const float fTotalCost = GetAvailableEntityCost();
    UpdateSpawnNodes(0.0f);
    UpdateCoreDeactivations(0.0f);
    UpdateActiveEncounters(0.0f, true);
    SpawnEntities(0.0f);
    const float fQueueCost = GetActivationQueueCost();
    const float fOverCost = fQueueCost - GetAvailableEntityCost();
    if (fOverCost > 0.0f)
        RequestDespawns(static_cast<int>(fOverCost + 0.5f));
    return fTotalCost != 0.0f && GetAvailableEntityCost() < fTotalCost;
}

void CSpawnManager::AddEncounter(CRC crcEncounterName, CRC cGroupName, bool bInfinite, ZeroList<CRC> &nodeList, int iPriority, int iMaxValue, int iMinValue, float fDelay, bool bAutoSpawnOff, CRC cOnOffTrigger, int iPoolSize, CRC cPoolAtZeroTrig) {
    CSpawnEncounter *const pEncounter = CreateEncounter(iPriority);
    if (!pEncounter)
        return;
    pEncounter->_encounterName = crcEncounterName;
    pEncounter->_cGroupName = cGroupName;
    pEncounter->_bInfinite = bInfinite;
    pEncounter->_iMaxValue = iMaxValue;
    pEncounter->_iMinValue = iMinValue;
    pEncounter->_bAutoSpawnOff = bAutoSpawnOff;
    pEncounter->_fDelay = fDelay;
    pEncounter->_cOnOffTrigger = cOnOffTrigger;
    pEncounter->_iPoolSize = iPoolSize;
    pEncounter->_cPoolAtZeroTrig = cPoolAtZeroTrig;
    CopyCharacterNames(pEncounter->_spawnNodeList, nodeList);
    for (auto *pName = nodeList.first; pName; pName = pName->next)
        if (CSpawnNode *const pNode = FindSpawnNode(pName->info))
            pNode->_bUsed = true;
}

void CSpawnManager::UpdateActiveEncounters(float fElapsedTime, bool bForceUpdate) {
    const bool bCanSpawnOverMin = CanSpawnOverMin(bForceUpdate);
    const float fAvailableEntityCost = GetAvailableEntityCost();
    bool bCharacterSpawned = false;
    for (auto iter = _encounterList.GetHead(); iter; iter++) {
        CSpawnEncounter *const pEncounter = *iter;
        pEncounter->Update(fElapsedTime);
        if (!pEncounter->CanSpawn(bForceUpdate) || bCharacterSpawned)
            continue;
        const bool bRoom = GetActivationQueueCost() < fAvailableEntityCost;
        const int iValue = pEncounter->GetCurrentSpawnValue();
        if (iValue >= pEncounter->_iMinValue && !(iValue < pEncounter->_iMaxValue && bRoom && bCanSpawnOverMin))
            continue;
        CCore *const pCore = pEncounter->SelectNextCharacter(iValue);
        int iDestPoint;
        if (!pCore || !pEncounter->PickSpawnNode(pCore, iDestPoint))
            continue;
        QueueSoldier(pCore);
        pEncounter->CoreIsSpawning(pCore);
        bCharacterSpawned = true;
    }
}

CSpawnEncounter *CSpawnManager::CreateEncounter(int iPriority) {
    CSpawnEncounter *const pNewEncounter = new CSpawnEncounter;
    pNewEncounter->_iPriority = iPriority;
    _encounterList.InsertSortedFunc(pNewEncounter, EncounterSort);
    return pNewEncounter;
}

CSpawnEncounter *CSpawnManager::FindEncounter(CRC crcName) {
    for (auto iter = _encounterList.GetHead(); iter; iter++)
        if ((*iter)->_encounterName == crcName)
            return *iter;
    return nullptr;
}

void CSpawnManager::DeleteEncounter(CRC crcName) {
    for (auto iter = _encounterList.GetHead(); iter; iter++) {
        if ((*iter)->_encounterName == crcName) {
            delete *iter;
            _encounterList.Remove(iter);
            return;
        }
    }
}

void CSpawnManager::CopyCharacterNames(ZeroList<CRC> &destList, ZeroList<CRC> &sourceList) {
    destList.RemoveAll();
    AddCharacterNames(destList, sourceList);
}

void CSpawnManager::AddCharacterNames(ZeroList<CRC> &destList, ZeroList<CRC> &sourceList) {
    for (auto iter = sourceList.GetHead(); iter; iter++)
        destList.Append(*iter);
}

void CSpawnManager::ActivateEncounter(CRC crcEncounterName) {
    CSpawnEncounter *const pEncounter = FindEncounter(crcEncounterName);
    if (!pEncounter)
        return;
    KillAllScriptActions(pEncounter);
    pEncounter->_bActive = true;
    if (pEncounter->_cOnOffTrigger == CRC("<None>")) {
        pEncounter->_bOnSwitchValue = true;
        pEncounter->_bUseOnSwitch = false;
        return;
    }
    if (!pEncounter->_tOnSwitch._pExp)
        pEncounter->_tOnSwitch = CScriptManager::Get().CreateTrigger(pEncounter->_cOnOffTrigger);
    pEncounter->_bUseOnSwitch = true;
    CreateScriptAction(pEncounter, CSpawnEncounter::crcSwitchOn, CCondition(pEncounter->_tOnSwitch), 0.0f);
}

void CSpawnManager::DeactivateEncounter(CRC crcEncounterName) {
    CSpawnEncounter *const pEncounter = FindEncounter(crcEncounterName);
    if (!pEncounter)
        return;
    pEncounter->_bActive = false;
    DequeueSoldiers(pEncounter->_encounterName);
    for (auto *pNode = _aiActorList.first; pNode; pNode = pNode->next) {
        CCore *const pCore = pNode->info->_pCore;
        if (pCore->_cEncounterName == crcEncounterName)
            if (CGroupMemberScript *const pScript = pCore->GetGroupMemberScript())
                pScript->BeginDespawn();
    }
}

CSpawnNode *CSpawnManager::FindNearestDespawnNode(const ZeroVector3 &vPosition, CRC cFaction) {
    CSpawnNode *pNearest = nullptr;
    float fLastDistance = 0.0f;
    for (auto *pNode = _SpawnNodeList.first; pNode; pNode = pNode->next) {
        CSpawnNode &node = pNode->info;
        const float fDiffLength = (node.GetStartLocator()->_position - vPosition).GetLength();
        if ((!pNearest || fLastDistance > fDiffLength) && node._bUsed && node.FactionCanSpawnHere(cFaction)) {
            pNearest = &node;
            fLastDistance = fDiffLength;
        }
    }
    return pNearest;
}

CLocator *CSpawnManager::FindNearestSpawnLocator(const ZeroVector3 &vPosition) {
    CLocator *pNearest = nullptr;
    float fLastDistance = 0.0f;
    for (auto *pNode = _SpawnNodeList.first; pNode; pNode = pNode->next) {
        CSpawnNode &node = pNode->info;
        const float fDiffLength = (node.GetStartLocator()->_position - vPosition).GetLength();
        if ((!pNearest || fLastDistance > fDiffLength) && node._bUsed) {
            pNearest = node.GetStartLocator();
            fLastDistance = fDiffLength;
        }
    }
    return pNearest;
}

CGroupMemberScript *CSpawnManager::FindGroupMemberScript(CRC crcName) {
    CEntityScript *const pScript = CEntityScript::FindEntityScriptByID(CHumanScript::FindEntityIDByCRC(crcName));
    return pScript ? static_cast<CHumanScript *>(pScript)->GetGroupMemberScript() : nullptr;
}

int CSpawnManager::GetEncounterActiveCharacterCount(CRC crcEncounterName) {
    int iCount = 0;
    for (auto *pNode = _aiActorList.first; pNode; pNode = pNode->next)
        if (pNode->info->_pCore->_cEncounterName == crcEncounterName)
            iCount++;
    return iCount;
}

bool CSpawnManager::CanSpawnOverMin(bool bForceUpdate) {
    for (auto iter = _encounterList.GetHead(); iter; iter++)
        if ((*iter)->CanSpawn(bForceUpdate) && !Get().IsEncounterAtMinLevel(*iter))
            return false;
    return true;
}

bool CSpawnManager::IsEncounterAtMinLevel(CSpawnEncounter *pEncounter) {
    return pEncounter->GetCurrentSpawnValue() >= pEncounter->_iMinValue ||
            !pEncounter->SelectNextCharacter(static_cast<int>(_fMaxEntityCost));
}

int CSpawnManager::GetDespawningCharacterCount() {
    int iCount = 0;
    for (auto *pNode = _aiActorList.first; pNode; pNode = pNode->next) {
        CGroupMemberScript *const pScript = FindGroupMemberScript(pNode->info->_Label);
        if (pScript && pScript->IsActive() && pScript->IsDespawning())
            iCount++;
    }
    return iCount;
}

void CSpawnManager::RequestDespawns(int iDespawns) {
    ZeroList<CAIActor *> despawnableActorList;
    int iLowestPriority = 0;
    if (iDespawns < 1)
        return;
    for (auto *pNode = _aiActorList.first; pNode; pNode = pNode->next) {
        CCore *const pCore = pNode->info->_pCore;
        if (!pCore || pCore->_coreState != CCore::CSTATE_ACTIVE)
            continue;
        CSpawnEncounter *const pEncounter = FindEncounter(pCore->_cEncounterName);
        if (!pEncounter)
            continue;
        if (iLowestPriority < pEncounter->_iPriority)
            iLowestPriority = pEncounter->_iPriority;
        if (pEncounter->GetCurrentSpawnValue() - pCore->_iSpawnValue >= pEncounter->_iMinValue &&
                !pCore->GetGroupMemberScript()->IsDespawning())
            despawnableActorList.Append(pNode->info);
    }
    if (iLowestPriority == 0)
        return;
    for (auto iter = despawnableActorList.GetHead(); iter && iDespawns > 0; iter++) {
        CCore *const pCore = (*iter)->_pCore;
        CSpawnEncounter *const pEncounter = FindEncounter(pCore->_cEncounterName);
        if (!pEncounter || pEncounter->_iPriority < iLowestPriority)
            continue;
        CGroupMemberScript *const pScript = pCore->GetGroupMemberScript();
        if (!pScript->IsPreDespawning()) {
            pScript->BeginDespawn();
            iDespawns--;
        }
    }
}

void CSpawnManager::QueueSoldier(CCore *pCore) {
    _coreActivationQueue.Append(pCore);
    pCore->ResetSpawnDelayCounter();
    pCore->_coreState = CCore::CSTATE_QUEUED;
}

void CSpawnManager::SpawnEntities(float fElapsedTime) {
    auto iter = _coreActivationQueue.GetHead();
    while (iter && GetAvailableEntityCost() > 0.0f) {
        auto deleteIter = iter;
        iter++;
        CCore *const pCore = *deleteIter;
        if (GetAvailableEntityCost() < 1.0f)
            continue;
        pCore->UpdateSpawnDelayCounter(fElapsedTime);
        if (pCore->_fSpawnDelayCounter > 0.0f)
            continue;
        CSpawnEncounter *const pEncounter = FindEncounter(pCore->_cEncounterName);
        if (!pEncounter)
            return;
        int iDestPoint = CCore::RANDOM_SPAWN_DESTINATION;
        CSpawnNode *const pNode = pEncounter->PickSpawnNode(pCore, iDestPoint);
        _coreActivationQueue.Remove(deleteIter);
        if (pNode) {
            CLocator *const pStart = pNode->GetStartLocator();
            SpawnCore(pCore, pStart, pNode->GetOpenEndLocator(pCore, iDestPoint), false, false);
        } else {
            pCore->_coreState = CCore::CSTATE_INACTIVE;
            pEncounter->CoreIsDespawning(pCore);
        }
    }
}

void CSpawnManager::DequeueSoldiers(CRC crcEncounterName) {
    CSpawnEncounter *const pEncounter = FindEncounter(crcEncounterName);
    auto iter = _coreActivationQueue.GetHead();
    while (iter) {
        auto deleteIter = iter;
        iter++;
        CCore *const pCore = *deleteIter;
        if (pCore->_cEncounterName != crcEncounterName)
            continue;
        if (pEncounter)
            pEncounter->CoreIsDespawning(pCore);
        pCore->_coreState = CCore::CSTATE_INACTIVE;
        _coreActivationQueue.Remove(deleteIter);
    }
}

void CSpawnManager::PreactivateEncounter(CRC crcEncounterName) {
    _preactivateList.Append(crcEncounterName);
}

void CSpawnManager::PresetNodeOwner(CRC cNodeName, CRC cOwnerName) {
    CNodeOwnerPreset nodePreset;
    nodePreset._cNode = cNodeName;
    nodePreset._cOwner = cOwnerName;
    _presetNodeList.Append(nodePreset);
}

void CSpawnManager::ActivateInitialEncounters() {
    for (auto *pNode = _preactivateList.first; pNode; pNode = pNode->next)
        ActivateEncounter(pNode->info);
}

void CSpawnManager::PresetInitialNodes() {
    for (auto *pPreset = _presetNodeList.first; pPreset; pPreset = pPreset->next)
        if (CSpawnNode *const pNode = FindSpawnNode(pPreset->info._cNode))
            pNode->SetOwnerFaction(pPreset->info._cOwner);
}

int CSpawnManager::GetActiveCharacterCount() {
    return _aiActorList.count;
}

bool CSpawnManager::SpawnFrom(CSpawnEncounter *pEncounter, int iSpawnDestination) {
    CCore *const pCore = pEncounter->SelectNextCharacter(pEncounter->GetCurrentSpawnValue());
    if (!pCore)
        return false;
    CSpawnNode *const pNode = pEncounter->GetRandomSpawnNode(pCore);
    if (!pNode || !pNode->CoreCanSpawnHere(pCore) || !pEncounter->MP_CanSpawn())
        return false;
    CLocator *const pStart = pNode->GetStartLocator();
    SpawnCore(pCore, pStart, pNode->GetOpenEndLocator(pCore, iSpawnDestination), false, true);
    pEncounter->CoreIsSpawning(pCore);
    return true;
}

bool CSpawnManager::SpawnFrom(CSpawnEncounter *pEncounter, CCore *pCore, CSpawnNode *pNode, int iDestinationID) {
    if (!pCore || !pNode || !pEncounter || pNode->_eStatus != CSpawnNode::ACTIVE ||
            pCore->_coreState != CCore::CSTATE_INACTIVE || !pEncounter->MP_CanSpawn() ||
            !pNode->CoreCanSpawnHere(pCore))
        return false;
    CLocator *const pStart = pNode->GetStartLocator();
    SpawnCore(pCore, pStart, pNode->GetOpenEndLocator(pCore, iDestinationID), false, true);
    pEncounter->CoreIsSpawning(pCore);
    return true;
}

CGroupMemberScript *CSpawnManager::GetNearestDownAndScreaming(const ZeroVector3 &vPosition) {
    CGroupMemberScript *pClosest = nullptr;
    float fClosestDist = 1e8f;
    for (auto *pNode = _aiActorList.first; pNode; pNode = pNode->next) {
        CAISoldier *const pSoldier = pNode->info->GetSoldierPtr();
        if (!pSoldier || pSoldier->_pSoldier->_DmgState != DMG_IMMOBILE || pSoldier->_bSecure)
            continue;
        const float fDistSq = (vPosition - pSoldier->_Pos).GetLengthSq();
        CGroupMemberScript *const pScript = pSoldier->_pCore->GetGroupMemberScript();
        if ((fClosestDist > fDistSq || !pClosest) && pScript) {
            pClosest = pScript;
            fClosestDist = fDistSq;
        }
    }
    return pClosest;
}

void CSpawnManager::ExplosionNotify(const ZeroVector3 &vPos, CCore *pShooter) {
    CAICell *const pCell = CAICellmap::Get().GetCell(vPos, nullptr, 2.0f);
    if (pCell && (pCell->_Flags & AICell::CUBBYSPAWN))
        ExplosionNotify(pCell, pShooter);
}

void CSpawnManager::ExplosionNotify(CAICell *pCell, CCore *pShooter) {
    bool bDestroyed = false;
    for (auto it = Get()._SpawnNodeList.GetHead(); it; it++) {
        CSpawnNode &node = *it;
        if (node._bDestructible && node._eStatus != CSpawnNode::DESTROYED &&
                pCell->ContainsPoint(&node.GetStartLocator()->_position, false, nullptr, false, 2.0f)) {
            node.DestroyNode();
            bDestroyed = true;
        }
    }
    if (!bDestroyed)
        return;
    if (pShooter && pShooter->_pActor && pShooter->_pActor->GetSoldierPtr()) {
        MVOMacroEvent vo;
        vo._Type = VOMACROEVENT_DESTROYCUBBYSPAWN;
        vo._pSoldier = pShooter;
        SendMsg(vo, CAIVOManager::Get().GetID(), CAIManager::Get().GetID());
    }
    ZeroObject *const pLocator = FindCubbyRubbleLocator(pCell->GetPos());
    if (!pLocator)
        return;
    ZeroObject *pCubbyRubble = new ZeroObject(CRC(CalcLowerCRC("CubbyRubble", pLocator->id.crc)));
    LoadMesh(pCubbyRubble, pLocator->id, true);
    _CubbyRubbles.Append(pCubbyRubble);
    if (pCubbyRubble->GetChild()) {
        pCubbyRubble->SetLocalMatrix(pLocator->_WorldMtx);
        pCubbyRubble->UpdateWorldMatrix(true);
        CSceneManager::Get().AddSceneObject(pCubbyRubble, 6);
    }
}

ZeroObject *CSpawnManager::FindCubbyRubbleLocator(const ZeroVector3 &vPos) {
    ZeroObject *pClosest = nullptr;
    float fClosest = 9.9999996e35f;
    for (auto *pNode = _CubbyRubbleLocators.first; pNode; pNode = pNode->next) {
        const ZeroVector4 &vLocator = pNode->info->_WorldMtx.posit___;
        const float d = Distance(ZeroVector3(vLocator.x, vLocator.y, vLocator.z), vPos);
        if (d < fClosest && d <= 5.0f) {
            pClosest = pNode->info;
            fClosest = d;
        }
    }
    return pClosest;
}

void CSpawnManager::GetAllSpawnEncounterNames(ZeroList<CRC> &spawnEncounters) {
    for (auto *pNode = _encounterList.first; pNode; pNode = pNode->next)
        spawnEncounters.Append(pNode->info->_encounterName);
}

CCore *CSpawnManager::ReplaceSoldier(CCore *pOriginalCore, CLocator *pStart, CLocator *pEnd) {
    CCore *pReplacement = nullptr;
    // Moves the replacement into the group of the original and lets him in
    const auto replace = [&](CGroupDefinition *pReplacementDef) {
        pReplacement->ReplacementCoreCopy(pOriginalCore);
        CGroup *const pOriginalGroup = pOriginalCore->_pCurrentGroup;
        CGroupDefinition *const pOriginalDef = CGroupManager::Get().GetGroupDefinition(pOriginalGroup->_crcGroupName);
        pOriginalDef->AddCore(pReplacement);
        pOriginalDef->RemoveCore(pOriginalCore);
        if (pReplacementDef) {
            pReplacementDef->RemoveCore(pReplacement);
            pReplacementDef->AddCore(pOriginalCore);
        }
        pOriginalCore->DetachFromGroup();
        pReplacement->AttachToGroup(pOriginalGroup);
        CPlayerManager::Get().UpdateAllControlLists();
        CLocator spawnPos = GetSpawnStart(pReplacement, pReplacement->GetSpawnPosition());
        if (!pStart || !pEnd)
            pStart = pEnd = &spawnPos;
        SpawnCore(pReplacement, pStart, pEnd, true, false);
        _replacementTracker.RecordReplacement(pOriginalCore, pReplacement);
    };
    if (GetCurrentCampaign()._bMultiplayer) {
        CFaction *const pFaction = CFactionManager::Get().GetFaction(pOriginalCore->_cFaction);
        if (!pFaction || pFaction->_iReserves == 0)
            return nullptr;
        pFaction->ChangeReserveCount(-1);
        CReplacements *const pReplacements = CReplacements::FindReplacements(pOriginalCore->_cFaction);
        if (pReplacements && !pReplacements->_bActivated)
            return nullptr;
        CGroupDefinition *const pReplacementDef = CGroupManager::Get().GetGroupDefinition(
                pReplacements ? pReplacements->_cGroup : CRC("Replacements"));
        if (pReplacementDef) {
            for (auto *pNode = pReplacementDef->_coreList.first; pNode; pNode = pNode->next) {
                if (pNode->info->_coreState != CCore::CSTATE_INACTIVE)
                    continue;
                pReplacement = pNode->info;
                replace(pReplacementDef);
                return pReplacement;
            }
        }
    } else if (_iSoldiersReplaced < 2) {
        // A chapter names ten men for each place in the two fire teams.
        CFaction *const pFaction = CFactionManager::Get().GetFaction(pOriginalCore->_cFaction);
        const CRC cGroup = pFaction ? pOriginalCore->_pCurrentGroup->_crcGroupName : CRC();
        const int iRole = static_cast<CSoldierCore *>(pOriginalCore)->_iRole;
        if (pFaction && (cGroup == pFaction->_alphaGroup || cGroup == pFaction->_bravoGroup) &&
                iRole >= CAISoldier::ROLE_RIFLEMAN && iRole <= CAISoldier::ROLE_TEAMLEADER) {
            const int index = CAISoldier::ROLE_TEAMLEADER - iRole +
                    (cGroup == pFaction->_alphaGroup ? CamChapter::RI_ATL : CamChapter::RI_BTL);
            const CamChapter &chapter = GetCurrentCampaign().GetChapterFromLevel(CSettings::_pSettings->_currentLevel);
            for (const CRC &cName : chapter.replacements[index]) {
                CCore *const pCore = GetCore(cName);
                if (!pCore || pCore->_iNumberOfDeaths != 0 || pCore->_coreState != CCore::CSTATE_INACTIVE ||
                        pCore->_bDiedPreviousLevel)
                    continue;
                pReplacement = pCore;
                replace(nullptr);
                _iSoldiersReplaced++;
                return pReplacement;
            }
        }
    }
    _replacementTracker.RecordFailedReplacement(pOriginalCore);
    return nullptr;
}

void CSpawnManager::AddCore(CCore *pCore) {
    _CoreList.Append(pCore);
    _CoresByName.try_emplace(pCore->_cCoreName.crc, pCore);  // (the first of a name)
}

void CSpawnManager::AddSoldierCore(WLDSoldier *pWLDSoldier) {
    CSoldierCore *const pCore = new CSoldierCore;
    pCore->InitializeData(pWLDSoldier);
    AddCore(pCore);
}

void CSpawnManager::AddCivilianCore(WLDCivilian *pWLDCivilian) {
    CCivilianCore *const pCore = new CCivilianCore;
    pCore->InitializeData(pWLDCivilian);
    AddCore(pCore);
}

void CSpawnManager::AddVehicleCore(WLDVehicle *pVehicle) {
    CVehicleCore *const pCore = new CVehicleCore;
    pCore->InitializeData(pVehicle);
    AddCore(pCore);
}

CCore *CSpawnManager::GetCore(CRC cCoreName) {
    if (CCore *const pCore = CScript::FindWildcard(cCoreName))
        return pCore;
    const auto it = _CoresByName.find(cCoreName.crc);
    return it != _CoresByName.end() ? it->second : nullptr;
}

void CSpawnManager::GetCoreListByFaction(ZeroList<CCore *> &coreList, CRC cFactionName) {
    coreList.RemoveAll();
    if (CAISquad *const pSquad = CAIManager::Get().GetSquad(cFactionName))
        pSquad->GetCoreList(coreList);
}

int CSpawnManager::GetCoreListByFaction(CCore **lplpOutList, int bufSize, CRC cFactionName) {
    CAISquad *const pSquad = CAIManager::Get().GetSquad(cFactionName);
    return pSquad ? pSquad->GetCoreList(lplpOutList, bufSize) : 0;
}

void CSpawnManager::GetCoreList(ZeroList<CCore *> &coreList) {
    for (auto *pNode = _CoreList.first; pNode; pNode = pNode->next)
        coreList.Append(pNode->info);
}

float CSpawnManager::GetMaxEntityCost() {
    return _fMaxEntityCost;
}

float CSpawnManager::GetActiveEntityCost() {
    float fCost = 0.0f;
    for (auto *pNode = _aiActorList.first; pNode; pNode = pNode->next) {
        const CCore::CoreType eType = pNode->info->_pCore->_eType;
        if (eType == CCore::CT_CIVILIAN || eType == CCore::CT_SOLDIER)
            fCost += 1.0f;
    }
    return fCost;
}

float CSpawnManager::GetAvailableEntityCost() {
    return _fMaxEntityCost - GetActiveEntityCost();
}

float CSpawnManager::GetActivationQueueCost() {
    float fCost = 0.0f;
    for (auto *pNode = _coreActivationQueue.first; pNode; pNode = pNode->next)
        if (pNode->info->_eType == CCore::CT_CIVILIAN || pNode->info->_eType == CCore::CT_SOLDIER)
            fCost += 1.0f;
    return fCost;
}

void CSpawnManager::DespawnCore(CCore *pCore) {
    if (!pCore || !pCore->_pActor || _DespawnList.Find(pCore) || _KillList.Find(pCore))
        return;
    _DespawnList.Append(pCore);
    if (CGroupMemberScript *const pScript = pCore->GetGroupMemberScript())
        pScript->InstantDespawn();
    if (pCore->GetAISoldier()) {
        KillAllScriptActions(pCore->GetHumanScript());
        HUDFacade::CoreIncapacitated(pCore, true);
        local_players::ForEach([&] { CHUDDPad::Get().RemoveIndividual(pCore); });
    }
    if (pCore->_eType == CCore::CT_SOLDIER)
        if (CSpawnEncounter *const pEncounter = FindEncounter(pCore->_cEncounterName))
            pEncounter->CoreIsDespawning(pCore);
}

void CSpawnManager::KillCore(CCore *pCore, bool bUseDeathDelay) {
    if (!pCore || !pCore->_pActor)
        return;
    if (!_DespawnList.Find(pCore) && !_KillList.Find(pCore)) {
        _KillList.Append(pCore);
        if (CAISoldier *const pSoldier = pCore->GetAISoldier()) {
            pSoldier->_pSoldier->DeActivate();
            pCore->_fSpawnDelayCounter = bUseDeathDelay ? _fRespawnDelay : 0.0f;
            KillAllScriptActions(pCore->GetHumanScript());
            HUDFacade::CoreIncapacitated(pCore, false);
            local_players::ForEach([&] { CHUDDPad::Get().RemoveIndividual(pCore); });
        }
    }
    _replacementTracker.RecordDeath(pCore);
}

void CSpawnManager::DespawnAll() {
    for (auto *pNode = _CoreList.first; pNode; pNode = pNode->next)
        if (pNode->info->GetAISoldier())
            DespawnCore(pNode->info);
}

void CSpawnManager::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    LoadSave_PtrList(_aiActorList, pStream, pass);
    if (pass == LSP_TYPE_SAVE) {
        pStream->WriteF32(_fMaxEntityCost);
        pStream->WriteI8(_iSoldiersReplaced);
    } else if (pass == LSP_TYPE_LOAD) {
        _fMaxEntityCost = pStream->ReadF32();
        _iSoldiersReplaced = static_cast<signed char>(pStream->ReadI8());
    }
    if (pass == LSP_TYPE_SAVE || pass == LSP_TYPE_LOAD)
        for (auto *pNode = _CoreList.first; pNode; pNode = pNode->next)
            pNode->info->LoadSave(pStream, pass);
    for (auto *pNode = _SpawnNodeList.first; pNode; pNode = pNode->next)
        pNode->info.LoadSave(pStream, pass);
    for (ZeroList<CCore *> *pList : {&_DespawnList, &_KillList, &_coreActivationQueue}) {
        if (pass == LSP_LINK_SAVE) {
            pStream->WriteI32(pList->GetCount());
            for (auto it = pList->GetHead(); it; it++)
                pStream->WriteCRC((*it)->_cCoreName);
        } else if (pass == LSP_LINK_LOAD) {
            for (int count = pStream->ReadI32(); count > 0; count--)
                pList->Append(GetCore(pStream->ReadCRC()));
        }
    }
    _replacementTracker.LoadSave(pStream, pass);
}

void CSpawnEncounter::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CScript::LoadSave(pStream, pass);
    if (pass == LSP_SAVE) {
        pStream->WriteI32(_iPoolSize);
        pStream->WriteI32(_iMaxValue);
        pStream->WriteF32(_fSpawnCounter);
        pStream->WriteBit(_bActive);
        pStream->WriteBit(_bOnSwitchValue);
    } else if (pass == LSP_LOAD) {
        _iPoolSize = pStream->ReadI32();
        _iMaxValue = pStream->ReadI32();
        _fSpawnCounter = pStream->ReadF32();
        _bActive = pStream->ReadBit();
        _bOnSwitchValue = pStream->ReadBit();
    }
}

void CSpawnNode::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    bool *const flags[] = {&_bUsed, &_bDestructible, &_bCASEVAC, &_bCapturable, &_bCubbyHole, &_bScoreZone,
            &_bManualDespawn, &_bDespawnOnScore, &_bAlwaysOnMap};
    switch (pass) {
    case LSP_TYPE_SAVE:
        pStream->WriteI32(_eStatus);
        pStream->WriteF32(_fUpdateCounter);
        pStream->WriteCRC(_cOwnerFaction);
        pStream->WriteCRC(_cFodderGroup);
        pStream->WriteCRC(_cFodderFaction);
        pStream->WriteI32(_iAttritionAmount);
        pStream->WriteF32(_fAttritionDelay);
        pStream->WriteF32(_fAttritionDelayCounter);
        pStream->WriteI32(_iChangeOnCap);
        pStream->WriteI32(_iChangeOnLoss);
        pStream->WriteI32(_iInitialReserves);
        pStream->WriteI32(_iCurrentInternalReserves);
        pStream->WriteCRC(_cScoreObjectiveMsg);
        pStream->WriteCRC(_cNodeDestroyedTrigger);
        pStream->WriteCRC(_cNodeCapturedTrigger);
        for (const bool *pFlag : flags)
            pStream->WriteBit(*pFlag);
        break;
    case LSP_TYPE_LOAD:
        _eStatus = static_cast<SpawnNodeStatus>(pStream->ReadI32());
        _fUpdateCounter = pStream->ReadF32();
        _cOwnerFaction = pStream->ReadCRC();
        _cFodderGroup = pStream->ReadCRC();
        _cFodderFaction = pStream->ReadCRC();
        _iAttritionAmount = pStream->ReadI32();
        _fAttritionDelay = pStream->ReadF32();
        _fAttritionDelayCounter = pStream->ReadF32();
        _iChangeOnCap = pStream->ReadI32();
        _iChangeOnLoss = pStream->ReadI32();
        _iInitialReserves = pStream->ReadI32();
        _iCurrentInternalReserves = pStream->ReadI32();
        _cScoreObjectiveMsg = pStream->ReadCRC();
        _cNodeDestroyedTrigger = pStream->ReadCRC();
        _cNodeCapturedTrigger = pStream->ReadCRC();
        for (bool *pFlag : flags)
            *pFlag = pStream->ReadBit();
        break;
    case LSP_LINK_SAVE:
        CLoadSave::SavePtr(pStream, _pCaptureArea);
        pStream->WriteCRC(_pCaptureGroupDef ? _pCaptureGroupDef->_crcGroupName : CRC());
        pStream->WriteCRC(_pZoneObjective ? _pZoneObjective->GetObjectiveID() : CRC());
        pStream->WriteCRC(_pPath ? _pPath->_crcName : CRC());
        pStream->WriteCRC(_pOwnershipProp ? _pOwnershipProp->id : CRC());
        break;
    case LSP_LINK_LOAD: {
        _pCaptureArea = static_cast<CBoxTrigger *>(CLoadSave::LoadPtr(pStream));
        if (_pCaptureArea)
            _pCaptureArea->AddPassiveRef();
        const CRC cGroup = pStream->ReadCRC(), cObjective = pStream->ReadCRC();
        const CRC cPath = pStream->ReadCRC(), cProp = pStream->ReadCRC();
        _pCaptureGroupDef = CGroupManager::Get().GetGroupDefinition(cGroup);
        _pZoneObjective = static_cast<CScoreZoneObjective *>(CObjectiveManager::Get().GetObjective(cObjective));
        _pPath = CScriptManager::Get().GetPath(cPath);
        _pOwnershipProp = CPropManager::Get().FindProp(cProp);
        break;
    }
    case LSP_LOAD:
        if (_bDestructible)
            SetDestructible(_bDestructible);
        break;
    default:
        break;
    }
}

void CSpawnEncounter::CoreIsSpawning(CCore *pCore) {
    if (!pCore)
        return;
    pCore->_cEncounterName = _encounterName;
    ResetSpawnCounter();
    ChangeSpawnPoolSize(-1);
    if (!_pParentSlot)
        return;
    CFaction *const pFaction = CFactionManager::Get().GetFaction(_pParentSlot);
    if (pFaction && (pFaction->_reserveSpawning == CFaction::RS_FIRST ? pFaction->_iReserves >= 1
                            : pFaction->_reserveSpawning == CFaction::RS_LAST && _pParentSlot->_iSpawnTickets == 0))
        pFaction->ChangeReserveCount(-1);
    else
        _pParentSlot->ChangeTicketCount(-1);
}

void CSpawnEncounter::CoreIsDespawning(CCore *pCore) {
    if (!pCore)
        return;
    ChangeSpawnPoolSize(1);
    if (_pParentSlot)
        ChangeCount(_pParentSlot->_iSpawnTickets, 1);
}

CSpawnNode *CSpawnManager::FindSpawnNode(CRC cSpawnNode) {
    for (auto *pNode = _SpawnNodeList.first; pNode; pNode = pNode->next)
        if (pNode->info._pPath->_crcName == cSpawnNode)
            return &pNode->info;
    return nullptr;
}

CSpawnEncounter::~CSpawnEncounter() {}

CCore *CSpawnEncounter::SelectNextCharacter(int iCurrentValue) {
    const int iMinPriority = GetMinPriority();
    const int iRoom = _iMaxValue - iCurrentValue;
    if (iRoom <= 0)
        return nullptr;
    ZeroList<CCore *> tempList;
    for (auto iter = _characterList.GetHead(); iter; iter++) {
        CCore *const pCore = *iter;
        if ((pCore->_iNumberOfDeaths == 0 || _bInfinite) && pCore->_coreState == CCore::CSTATE_INACTIVE &&
                pCore->_iSpawnPriority == iMinPriority && pCore->_iSpawnValue <= iRoom)
            tempList.Append(pCore);
    }
    return tempList.GetCount() > 0 ? GetRandomItem(tempList) : nullptr;
}

int CSpawnEncounter::GetMinPriority() {
    int iMinPriority = 1000000;
    for (auto *pNode = _characterList.first; pNode; pNode = pNode->next) {
        const CCore *const pCore = pNode->info;
        if ((pCore->_iNumberOfDeaths == 0 || _bInfinite) && pCore->_coreState == CCore::CSTATE_INACTIVE &&
                pCore->_iSpawnPriority < iMinPriority)
            iMinPriority = pCore->_iSpawnPriority;
    }
    return iMinPriority;
}

CSpawnNode *CSpawnEncounter::GetRandomSpawnNode(CRC cFaction) {
    ZeroList<CSpawnNode *> availableSpawnNodes;
    for (auto *pName = _spawnNodeList.first; pName; pName = pName->next) {
        CSpawnNode *const pNode = CSpawnManager::Get().FindSpawnNode(pName->info);
        if (pNode->FactionCanSpawnHere(cFaction))
            availableSpawnNodes.Append(pNode);
    }
    return availableSpawnNodes.GetCount() > 0 ? GetRandomItem(availableSpawnNodes) : nullptr;
}

CSpawnNode *CSpawnEncounter::GetRandomSpawnNode(CCore *pCore) {
    if (!pCore)
        return nullptr;
    ZeroList<CSpawnNode *> availableSpawnNodes;
    for (auto *pName = _spawnNodeList.first; pName; pName = pName->next) {
        CSpawnNode *const pNode = CSpawnManager::Get().FindSpawnNode(pName->info);
        if (pNode->CoreCanSpawnHere(pCore))
            availableSpawnNodes.Append(pNode);
    }
    return availableSpawnNodes.GetCount() > 0 ? GetRandomItem(availableSpawnNodes) : nullptr;
}

void CSpawnEncounter::RemoveCharacterFromPool(CRC) {}

void CSpawnEncounter::AddCharacterToPool(CRC cCharacterName) {
    if (CCore *const pCore = CSpawnManager::Get().GetCore(cCharacterName))
        _characterList.Append(pCore);
}

void CSpawnEncounter::SetMax(int iMax) {
    _iMaxValue = iMax;
    if (_iMinValue > iMax)
        _iMinValue = iMax;
}

int CSpawnEncounter::GetSlotTicketCount() {
    return _pParentSlot ? _pParentSlot->_iSpawnTickets : -1;
}

int CSpawnEncounter::GetFactionReserves() {
    CFaction *const pFaction = _pParentSlot ? CFactionManager::Get().GetFaction(_pParentSlot) : nullptr;
    return pFaction ? pFaction->_iReserves : 0;
}

bool CSpawnEncounter::CanSpawn(bool bForceUpdate) {
    if (bForceUpdate)
        return _bActive && !_bUseOnSwitch && (_iPoolSize == -1 || _iPoolSize > 0);
    return !_bAutoSpawnOff && MP_CanSpawn();
}

bool CSpawnEncounter::MP_CanSpawn() {
    const int iTickets = GetSlotTicketCount();
    CFaction *const pFaction = _pParentSlot ? CFactionManager::Get().GetFaction(_pParentSlot) : nullptr;
    const bool bReserves = pFaction && pFaction->ReservesAvailableForSpawning();
    return _bActive && _bOnSwitchValue && _fSpawnCounter <= 0.0f && (_iPoolSize == -1 || _iPoolSize > 0) &&
            (iTickets == -1 || iTickets > 0 || bReserves);
}

void CSpawnEncounter::GetSpawnableCoreList(ZeroList<CCore *> &coreList) {
    const int iMinPriority = GetMinPriority();
    const int iRoom = _iMaxValue - GetCurrentSpawnValue();
    if (iRoom <= 0)
        return;
    for (auto *pNode = _characterList.first; pNode; pNode = pNode->next) {
        CCore *const pCore = pNode->info;
        if ((pCore->_iNumberOfDeaths == 0 || _bInfinite) && pCore->_coreState == CCore::CSTATE_INACTIVE &&
                pCore->_iSpawnPriority == iMinPriority && pCore->_iSpawnValue <= iRoom)
            coreList.Append(pCore);
    }
}

CSpawnNode *CSpawnEncounter::PickSpawnNode(CCore *pCore, int &iDestPointOut) {
    if (!pCore)
        return nullptr;
    iDestPointOut = pCore->_iSpawnDestinationNode;
    if (pCore->_cSpawnNodePathName != CRC("Random")) {
        CSpawnNode *const pNode = CSpawnManager::Get().FindSpawnNode(pCore->_cSpawnNodePathName);
        if (pNode->CoreCanSpawnHere(pCore))
            return pNode;
        if (pCore->_bSpawnNodeMandatory)
            return nullptr;
    }
    CSpawnNode *const pNode = GetRandomSpawnNode(pCore);
    iDestPointOut = CCore::RANDOM_SPAWN_DESTINATION;
    return pNode;
}

int CSpawnEncounter::GetCurrentSpawnValue() {
    int iValue = 0;
    for (auto *pNode = _characterList.first; pNode; pNode = pNode->next)
        if (pNode->info->_coreState != CCore::CSTATE_INACTIVE)
            iValue += pNode->info->_iSpawnValue;
    return iValue;
}

void CSpawnEncounter::Update(float fElapsedTime) {
    _fSpawnCounter -= fElapsedTime;
    UpdatePoolZeroTrigger();
}

void CSpawnEncounter::ResetSpawnCounter() {
    _fSpawnCounter = _fDelay;
}

void CSpawnEncounter::AddSpawnNode(CRC cNode) {
    if (!_spawnNodeList.Find(cNode))
        _spawnNodeList.Append(cNode);
    if (CSpawnNode *const pNode = CSpawnManager::Get().FindSpawnNode(cNode))
        pNode->_bUsed = true;
}

void CSpawnEncounter::RemoveSpawnNode(CRC cNode) {
    _spawnNodeList.Remove(cNode);
}

bool CSpawnEncounter::SwitchOn() {
    _bOnSwitchValue = true;
    CreateScriptAction(this, crcSwitchOff, !_tOnSwitch, 0.0f);
    return false;
}

bool CSpawnEncounter::SwitchOff() {
    _bOnSwitchValue = false;
    CreateScriptAction(this, crcSwitchOn, CCondition(_tOnSwitch), 0.0f);
    return false;
}

void CSpawnEncounter::ChangeSpawnPoolSize(int iDelta) {
    ChangeCount(_iPoolSize, iDelta);
}

void CSpawnEncounter::UpdatePoolZeroTrigger() {
    CManualTrigger::SetManualTrigger(_cPoolAtZeroTrig, _iPoolSize == 0, CRC());
}

void CSpawnEncounter::SetSpawnPoolSize(int iNewSize) {
    _iPoolSize = iNewSize < 0 ? -1 : iNewSize;
}

CSpawnNode::CSpawnNode() : CSpawnNode(nullptr) {

}

CSpawnNode::CSpawnNode(CPath *pPath) : _pPath(pPath), _cOwnerFaction(ANY_FACTION), _pCaptureArea(nullptr), _pZoneObjective(nullptr) {
    ClearData();
}

CSpawnNode::~CSpawnNode() {
    ClearData();
}

void CSpawnNode::ClearData() {
    _eStatus = ACTIVE;
    _fUpdateCounter = 0.0f;
    _cFodderGroup = 0;
    _cFodderFaction = 0;
    _iAttritionAmount = 0;
    _fAttritionDelay = 0.0f;
    _fAttritionDelayCounter = 0.0f;
    _iChangeOnCap = 0;
    _iChangeOnLoss = 0;
    _iInitialReserves = 0;
    _iCurrentInternalReserves = 0;
    _pCaptureGroupDef = nullptr;
    _pOwnershipProp = nullptr;
    _cScoreObjectiveMsg = 0;
    _cNodeDestroyedTrigger = 0;
    _cNodeCapturedTrigger = 0;
    _bUsed = false;
    _bDestructible = false;
    _bCASEVAC = false;
    _bCapturable = false;
    _bCubbyHole = false;
    _bScoreZone = false;
    _bManualDespawn = false;
    _bDespawnOnScore = true;
    _bAlwaysOnMap = false;
    if (_pZoneObjective) {
        CObjectiveManager::Get().RemoveObjective(_pZoneObjective);
        delete _pZoneObjective;
        _pZoneObjective = nullptr;
    }
    if (_pCaptureArea) {
        _pCaptureArea->RemPassiveRef();
        _pCaptureArea = nullptr;
    }
}

void CSpawnNode::SetCaptureArea(CRC cBoxTrigName) {
    if (cBoxTrigName == CRC() || cBoxTrigName == NO_VALUE)
        return;
    CTrigger tTempCapArea = CScriptManager::Get().CreateTrigger(cBoxTrigName);
    if (_pCaptureArea)
        _pCaptureArea->RemPassiveRef();
    _pCaptureArea = static_cast<CBoxTrigger *>(tTempCapArea._pExp);
    _pCaptureArea->AddPassiveRef();
}

void CSpawnNode::SetCaptureGroup(CRC cGroupDefName) {
    _pCaptureGroupDef = CGroupManager::Get().GetGroupDefinition(cGroupDefName);
}

void CSpawnNode::Update(float fElapsedTime) {
    _fUpdateCounter -= fElapsedTime;
    if (_fUpdateCounter <= 0.0f) {
        _fUpdateCounter = 1.0f;
        if (!_bCapturable)
            UpdateAttrition(1.0f);
    }
}

void CSpawnNode::UpdateAttrition(float fElapsedTime) {
    // Only the others stand in the area: the faction behind it loses reserves
    if (!_iAttritionAmount || !_pCaptureArea)
        return;
    bool bFriendlyFound = false, bOtherFound = false;
    for (auto *pNode = CSpawnManager::Get()._aiActorList.first; pNode; pNode = pNode->next) {
        CAIActor *const pActor = pNode->info;
        if (pActor->IsOut() || !_pCaptureArea->PointInside(pActor->GetWorldPos(), nullptr))
            continue;
        (pActor->_pCore->_cFaction == _cFodderFaction ? bFriendlyFound : bOtherFound) = true;
    }
    if (bFriendlyFound || !bOtherFound)
        return;
    _fAttritionDelayCounter -= fElapsedTime;
    if (_fAttritionDelayCounter > 0.0f)
        return;
    _fAttritionDelayCounter = _fAttritionDelay;
    CFaction *const pFaction = CFactionManager::Get().GetFaction(_cFodderFaction);
    if (pFaction && pFaction->_iReserves > -1)
        pFaction->_iReserves = std::max(pFaction->_iReserves - _iAttritionAmount, 0);
}

void CSpawnNode::CapturedByFaction(CRC cNewFaction) {
    if (cNewFaction == _cOwnerFaction)
        return;
    CFaction *const pOldFaction = CFactionManager::Get().GetFaction(_cOwnerFaction);
    CFaction *const pNewFaction = CFactionManager::Get().GetFaction(cNewFaction);
    if (pOldFaction) {
        int iChange = _iChangeOnLoss;
        if (pOldFaction->_iReserves != -1 && pOldFaction->_iReserves < iChange)
            iChange = pOldFaction->_iReserves;
        pOldFaction->ChangeReserveCount(-iChange);
        ChangeInternalReserves(iChange);
    }
    if (pNewFaction) {
        int iChange = _iChangeOnCap;
        if (_iCurrentInternalReserves != -1 && _iCurrentInternalReserves < iChange)
            iChange = _iCurrentInternalReserves;
        pNewFaction->ChangeReserveCount(iChange);
        ChangeInternalReserves(-iChange);
    }
    SetOwnerFaction(cNewFaction);
    if (_cNodeCapturedTrigger != CRC())
        CManualTrigger::SetManualTrigger(_cNodeCapturedTrigger, true, CRC());
}

bool CSpawnNode::CoreDespawningHere(CCore *pCore) {
    if (_bScoreZone) {
        auto *const pFlag = static_cast<CFlagObject *>(pCore->_pStorage->GetObject(CBaseObject::FLAG));
        if (!pFlag)
            return true;
        pFlag->SetCaptured();
        CScoreManager::s_pMe->RecordObjectCaptured(pCore);
        CMultiplayerGameManager *const pGameManager = CScriptManager::Get()._pMPGameManager;
        std::strcpy(pGameManager->_szPublicMessage, "Score!");
        pGameManager->_fMessageDisplayCounter = 3.0f;
        return _bDespawnOnScore;
    }
    CFaction *const pFaction = CFactionManager::Get().GetFaction(_cFodderFaction);
    CGroupDefinition *const pGroup = CGroupManager::Get().GetGroupDefinition(_cFodderGroup);
    if (pFaction && pGroup && pGroup->ContainsCore(pCore))
        pFaction->ChangeReserveCount(1);
    return true;
}

bool CSpawnNode::CoreCanDespawnHere(CCore *pCore) {
    return pCore && FactionCanSpawnHere(pCore->_cFaction);
}

bool CSpawnNode::CoreCanScoreHere(CCore *pCore) {
    return pCore && _bScoreZone && pCore->_pStorage->GetObjectCount(CBaseObject::FLAG) != 0 &&
            FactionCanSpawnHere(pCore->_cFaction);
}

void CSpawnNode::ChangeInternalReserves(int iDelta) {
    if (_iCurrentInternalReserves < 0)
        _iCurrentInternalReserves = -1;
    ChangeCount(_iCurrentInternalReserves, iDelta);
}

CLocator *CSpawnNode::GetStartLocator() {
    return _pPath->GetLocator(0);
}

CLocator *CSpawnNode::GetEndLocator(int iNode) {
    // The first point is where they come in and the last one the way out; those between are places to go to.
    const int iCount = _pPath->_kLocatorList.GetCount();
    if (iCount == 1)
        return _pPath->GetLocator(0);
    if (iCount < 4)
        return _pPath->GetLocator(1);
    if (iNode == CCore::RANDOM_SPAWN_DESTINATION)
        return _pPath->GetLocator(CRandomManager::Get()._aiRand.GetRand(iCount - 2) + 1);
    if (iNode >= iCount - 1)
        iNode = iCount - 2;
    return _pPath->GetLocator(iNode < 1 ? 1 : iNode);
}

CLocator *CSpawnNode::GetOpenEndLocator(CCore *pCore, int iNode) {
    CGroupMemberScript *const pScript = pCore ? pCore->GetGroupMemberScript() : nullptr;
    const int iCount = _pPath->_kLocatorList.GetCount();
    if (!pScript || iNode >= 0 || iCount < 4)
        return GetEndLocator(iNode);
    ZeroList<CLocator *> locatorList;
    for (int i = 1; i < iCount - 1; i++)
        if (pScript->PositionClear(_pPath->GetLocator(i)->_position))
            locatorList.Append(_pPath->GetLocator(i));
    return locatorList.GetCount() > 0 ? GetRandomItem(locatorList) : GetEndLocator(iNode);
}

void CSpawnManager::InitializeCores() {
    for (auto *pNode = _CoreList.first; pNode; pNode = pNode->next)
        pNode->info->Initialize();
}

CRC CSpawnNode::GetName() {
    return _pPath->_crcName;
}

void CSpawnNode::SetOwnerFaction(CRC cFaction) {
    static const ZeroColor NO_FACTION_COLOR(0x32, 0x32, 0x32, 0xff);
    static const ZeroColor ANY_FACTION_COLOR(0xe6, 0xe6, 0xe6, 0xff);
    _cOwnerFaction = cFaction;
    if (!_pOwnershipProp)
        return;
    if (cFaction == ANY_FACTION) {
        _pOwnershipProp->_kMaterialPaint = ANY_FACTION_COLOR;
    } else if (cFaction == NO_FACTION) {
        _pOwnershipProp->_kMaterialPaint = NO_FACTION_COLOR;
    } else {
        CFaction *const pFaction = CFactionManager::Get().GetFaction(cFaction);
        _pOwnershipProp->_kMaterialPaint =
                pFaction ? ZeroColor(static_cast<uint32_t>(pFaction->_Color) | 0xff000000) : NO_FACTION_COLOR;
    }
}

CRC CSpawnNode::GetOwnerFaction() {
    return _cOwnerFaction;
}

bool CSpawnNode::FactionCanSpawnHere(CRC cSpawningFaction) {
    return _eStatus == ACTIVE && _cOwnerFaction != NO_FACTION &&
            (_cOwnerFaction == ANY_FACTION || _cOwnerFaction == cSpawningFaction);
}

bool CSpawnNode::CoreCanSpawnHere(CCore *pCore) {
    if (!pCore || !FactionCanSpawnHere(pCore->_cFaction))
        return false;
    // Not where an enemy of the core is close
    for (auto *pNode = CSpawnManager::Get()._aiActorList.first; pNode; pNode = pNode->next) {
        CAIActor *const pActor = pNode->info;
        if (!pActor->IsOut() &&
                CAISoldier::CloseToPoint(pActor->GetFeetPos(), GetStartLocator()->_position, GetDeactivationRadius()) &&
                pActor->IsHostileTo(static_cast<int>(pCore->GetSide())))
            return false;
    }
    return true;
}

CSpawnNode::SpawnNodeStatus CSpawnNode::GetStatus() {
    return _eStatus;
}

float CSpawnNode::GetDeactivationRadius() {
    const int iCount = _pPath->_kLocatorList.GetCount();
    if (iCount < 3)
        return 0.0f;
    return Distance(_pPath->GetLocator(0)->_position, _pPath->GetLocator(iCount - 1)->_position);
}

void CSpawnNode::DestroyNode() {
    if (!_bDestructible)
        return;
    _eStatus = DESTROYED;
    if (_cNodeDestroyedTrigger != CRC() && _cNodeDestroyedTrigger != NO_VALUE)
        CManualTrigger::SetManualTrigger(_cNodeDestroyedTrigger, true, CRC());
    if (_pOwnershipProp)
        _pOwnershipProp->SetHidden(true);
}

void CSpawnNode::SetDestructible(bool bDestructible) {
    _bDestructible = bDestructible;
    CAICell *const pCell = CAICellmap::Get().GetCell(GetStartLocator()->_position, nullptr, 2.0f);
    if (!pCell)
        return;
    if (bDestructible)
        pCell->_Flags |= AICell::CUBBYSPAWN;
    else
        pCell->_Flags &= ~AICell::CUBBYSPAWN;
}

bool CSpawnNode::IsDestructible() {
    return _bDestructible;
}

void CSpawnNode::SetCubbyHole(bool bCubbyHole) {
    _bCubbyHole = bCubbyHole;
    CAICell *const pCell = CAICellmap::Get().GetCell(GetStartLocator()->_position, nullptr, 2.0f);
    if (!pCell)
        return;
    for (int i = 0; i < pCell->GetEdgeCount(); i++) {
        CAICellEdge *const pEdge = pCell->GetEdge(static_cast<unsigned char>(i));
        if (!pEdge->_pOtherCell || !((pEdge->_typeBits & 0x15) || pEdge->_typeBits == 0))
            continue;
        CAICellEdge *const pOtherEdge = pEdge->_pOtherCell->GetEdge(pEdge->_OtherEdgeIndex);
        if (bCubbyHole) {
            pOtherEdge->_typeBits |= 8;
            pOtherEdge->_BlockedGroup = CRC("GRP_CubbyholeBlocked");
        } else {
            pOtherEdge->_typeBits &= ~8;
            pOtherEdge->_BlockedGroup = 0;
        }
    }
}

void CSpawnNode::SetScoreZoneObjectiveData(bool bShowObjective, CRC cObjectiveMsg, bool bDespawnOnScore) {
    _cScoreObjectiveMsg = cObjectiveMsg;
    _bDespawnOnScore = bDespawnOnScore;
    if (bShowObjective && !_pZoneObjective) {
        _pZoneObjective = new CScoreZoneObjective;
        _pZoneObjective->_bActive = true;
        _pZoneObjective->_vPos = GetStartLocator()->_position;
        _pZoneObjective->_cDesc = _cScoreObjectiveMsg;
        _pZoneObjective->_cShortDesc = _cScoreObjectiveMsg;
        CObjectiveManager::Get()._ObjectiveList.Append(_pZoneObjective);
    } else if (!bShowObjective && _pZoneObjective) {
        CObjectiveManager::Get().RemoveObjective(_pZoneObjective);
        delete _pZoneObjective;
        _pZoneObjective = nullptr;
    }
}

void CSpawnNode::SetOwnershipProp(CRC cProp) {
    _pOwnershipProp = CPropManager::Get().FindProp(cProp);
    SetOwnerFaction(_cOwnerFaction);
}

ZeroList<CSpawnMapNode *> &CSpawnMapData::GetSpawnNodeList(CPlayer *pPlayer) {
    UpdateNodeList(pPlayer);
    return _spawnNodeList;
}

CSpawnMapData::~CSpawnMapData() {
    _spawnNodeList.DeleteAll();
}

void CSpawnMapData::Cleanup() {
    _spawnNodeList.DeleteAll();
}

void CSpawnMapData::GetCharacterList(CSpawnMapNode *pMapNode, ZeroList<CSpawnMapCharacter> &listOut) {
    if (!pMapNode)
        return;
    for (auto encIter = pMapNode->_encounterList.GetHead(); encIter; encIter++) {
        ZeroList<CCore *> coreList;
        (*encIter)->GetSpawnableCoreList(coreList);
        for (auto *pNode = coreList.first; pNode; pNode = pNode->next)
            if (!CoreInCharacterList(pNode->info, listOut))
                listOut.Append(CSpawnMapCharacter{pNode->info, *encIter});
    }
}

void CSpawnMapData::SpawnCore(CSpawnMapCharacter *pMapCharacter, CSpawnMapNode *pMapNode) {
    CSpawnManager::Get().SpawnFrom(pMapCharacter->_pSpawnEncounter, pMapCharacter->_pCore, pMapNode->_pSpawnNode,
            CCore::RANDOM_SPAWN_DESTINATION);
}

void CSpawnMapData::UpdateNodeList(CPlayer *pPlayer) {
    if (!pPlayer)
        return;
    _spawnNodeList.DeleteAll();
    for (auto *pNode = CSpawnManager::Get()._encounterList.first; pNode; pNode = pNode->next) {
        CSpawnEncounter *const pEnc = pNode->info;
        ZeroList<CCore *> coreList;
        pEnc->GetSpawnableCoreList(coreList);
        if (!pEnc->MP_CanSpawn() || !pEnc->_pParentSlot ||
                !PlayerOwnsSlot(pPlayer, pEnc->_pParentSlot->_crcSlotName) || coreList.GetCount() <= 0)
            continue;
        for (auto *pName = pEnc->_spawnNodeList.first; pName; pName = pName->next) {
            CSpawnNode *const pSpawnNode = CSpawnManager::Get().FindSpawnNode(pName->info);
            if (!pSpawnNode->FactionCanSpawnHere(pPlayer->_cFactionName))
                continue;
            CSpawnMapNode *pMapNode = FindMapNode(pSpawnNode);
            if (!pMapNode) {
                pMapNode = new CSpawnMapNode;
                pMapNode->_pSpawnNode = pSpawnNode;
                _spawnNodeList.Append(pMapNode);
            }
            pMapNode->_encounterList.Append(pEnc);
        }
    }
    for (auto *pNode = CSpawnManager::Get()._SpawnNodeList.first; pNode; pNode = pNode->next) {
        if (!pNode->info._bAlwaysOnMap || FindMapNode(&pNode->info))
            continue;
        CSpawnMapNode *const pNewNode = new CSpawnMapNode;
        pNewNode->_pSpawnNode = &pNode->info;
        _spawnNodeList.Append(pNewNode);
    }
}

bool CSpawnMapData::PlayerOwnsSlot(CPlayer *pPlayer, CRC cSlot) {
    for (auto *pNode = pPlayer->_slotList.first; pNode; pNode = pNode->next)
        if (pNode->info->_crcSlotName == cSlot)
            return true;
    return false;
}

CSpawnMapNode *CSpawnMapData::FindMapNode(CSpawnNode *pNode) {
    for (auto *pMapNode = _spawnNodeList.first; pMapNode; pMapNode = pMapNode->next)
        if (pMapNode->info->_pSpawnNode == pNode)
            return pMapNode->info;
    return nullptr;
}

bool CSpawnMapData::CoreInCharacterList(CCore *pCore, ZeroList<CSpawnMapCharacter> &charList) {
    if (pCore)
        for (auto *pNode = charList.first; pNode; pNode = pNode->next)
            if (pNode->info._pCore == pCore)
                return true;
    return false;
}

void CSpawnManager::GetFinalDeadCoreList(ZeroList<CRC> &deadCoreList) {
    _replacementTracker.GetFinalDeadCoreList(deadCoreList);
}

CPath *CSpawnNode::GetPath() const {
    return _pPath;  // inlined
}

bool CSpawnNode::IsDestroyed() {
    return _eStatus == DESTROYED;  // inlined
}

void CSpawnNode::SetStatus(CSpawnNode::SpawnNodeStatus value) {
    _eStatus = value;  // inlined
}

bool CSpawnNode::IsUsed() {
    return _bUsed;  // inlined
}

void CSpawnNode::SetUsed(bool value) {
    _bUsed = value;  // inlined
}

void CSpawnNode::SetCASEVAC(bool value) {
    _bCASEVAC = value;  // inlined
}

bool CSpawnNode::IsCASEVAC() {
    return _bCASEVAC;  // inlined
}

void CSpawnNode::SetCapturable(bool value) {
    _bCapturable = value;  // inlined
}

bool CSpawnNode::IsCapturable() {
    return _bCapturable;  // inlined
}

bool CSpawnNode::IsCubbyHole() {
    return _bCubbyHole;  // inlined
}

void CSpawnNode::SetScoreZone(bool value) {
    _bScoreZone = value;  // inlined
}

bool CSpawnNode::IsScoreZone() {
    return _bScoreZone;  // inlined
}

void CSpawnNode::SetFodderGroup(CRC value) {
    _cFodderGroup = value;  // inlined
}

CRC CSpawnNode::GetFodderGroup() {
    return _cFodderGroup;  // inlined
}

void CSpawnNode::SetFodderFaction(CRC value) {
    _cFodderFaction = value;  // inlined
}

CRC CSpawnNode::GetFodderFaction() {
    return _cFodderFaction;  // inlined
}

void CSpawnNode::SetManualDespawn(bool value) {
    _bManualDespawn = value;  // inlined
}

bool CSpawnNode::IsManualDespawn() {
    return _bManualDespawn;  // inlined
}

void CSpawnNode::SetAlwaysOnMap(bool value) {
    _bAlwaysOnMap = value;  // inlined
}

bool CSpawnNode::GetAlwaysOnMap() {
    return _bAlwaysOnMap;  // inlined
}

void CSpawnNode::SetAttritionAmount(int value) {
    _iAttritionAmount = value;  // inlined
}

int CSpawnNode::GetAttritionAmount() {
    return _iAttritionAmount;  // inlined
}

void CSpawnNode::SetChangeOnCap(int value) {
    _iChangeOnCap = value;  // inlined
}

int CSpawnNode::GetChangeOnCap() {
    return _iChangeOnCap;  // inlined
}

void CSpawnNode::SetChangeOnLoss(int value) {
    _iChangeOnLoss = value;  // inlined
}

int CSpawnNode::GetChangeOnLoss() {
    return _iChangeOnLoss;  // inlined
}

void CSpawnNode::SetInitialReserves(int value) {
    _iInitialReserves = value;  // inlined
    _iCurrentInternalReserves = value;
}

int CSpawnNode::GetInitialReserves() {
    return _iInitialReserves;  // inlined
}

void CSpawnNode::SetAttritionDelay(float value) {
    _fAttritionDelay = value;  // inlined
    _fAttritionDelayCounter = value;
}

float CSpawnNode::GetAttritionDelay() {
    return _fAttritionDelay;  // inlined
}

int CSpawnNode::GetInternalReserves() {
    return _iCurrentInternalReserves;  // inlined
}

void CSpawnNode::SetDestroyedTrigger(CRC value) {
    _cNodeDestroyedTrigger = value;  // inlined
}

void CSpawnNode::SetCapturedTrigger(CRC value) {
    _cNodeCapturedTrigger = value;  // inlined
}

CRC CSpawnNode::GetCapturedTrigger() {
    return _cNodeCapturedTrigger;  // inlined
}

bool CSpawnNode::DespawnOnScore() {
    return _bDespawnOnScore;  // inlined
}

CScriptAction *CSpawnEncounter::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

ZeroList<CRC> &CSpawnEncounter::GetSpawnNodeList() {
    return _spawnNodeList;  // inlined
}

ZeroList<CCore *> &CSpawnEncounter::GetCharacterList() {
    return _characterList;  // inlined
}

int CSpawnEncounter::GetPriority() {
    return _iPriority;  // inlined
}

CRC CSpawnEncounter::GetName() {
    return _encounterName;  // inlined
}

CRC CSpawnEncounter::GetGroupName() {
    return _cGroupName;  // inlined
}

void CSpawnEncounter::SetLocalPlayerSpawn(bool value) {
    _bLocalPlayerSpawn = value;  // inlined
}

bool CSpawnEncounter::IsLocalPlayerSpawn() const {
    return _bLocalPlayerSpawn;  // inlined
}

int CSpawnEncounter::GetSpawnPoolSize() {
    return _iPoolSize;  // inlined
}

void CSpawnEncounter::SetParentSlot(CSlot *value) {
    _pParentSlot = value;  // inlined
}

CSlot *CSpawnEncounter::GetParentSlot() {
    return _pParentSlot;  // inlined
}

const char *CSpawnEncounter::GetDebugName() const {
    return "CSpawnEncounter";
}

ZeroList<CSpawnNode> &CSpawnManager::GetSpawnNodeList() {
    return _SpawnNodeList;
}

CReplacementTracker &CSpawnManager::GetReplacementTracker() {
    return _replacementTracker;  // inlined
}

CReplacementNetworkPacket &CSpawnManager::GetReplacementPacket() {
    return _repNetPacket;  // inlined
}

void CSpawnManager::SetRespawnDelay(float value) {
    _fRespawnDelay = value;  // inlined
}

ZeroList<CSpawnEncounter *> &CSpawnManager::GetSpawnEncounterList() {
    return _encounterList;  // inlined
}

const ZeroList<CCore *> &CSpawnManager::GetCoreList() {
    return _CoreList;
}

void CSpawnManager::AddCubbyRubbleLocator(ZeroObject *pLocator) {
    _CubbyRubbleLocators.Append(pLocator);  // inlined
}

void CSpawnManager::MarkCubbyCells() {}

int CSpawnManager::GetSoldiersReplaced() {
    return _iSoldiersReplaced;  // inlined
}

ZeroList<CAIActor *> &CSpawnManager::GetAIActorList() {
    return _aiActorList;  // inlined
}

CSpawnMapData::CSpawnMapData() {

}

CSpawnEncounter::CSpawnEncounter() {
    _pParentSlot = nullptr;
    _cPoolAtZeroTrig = CRC();
    _iPoolSize = -1;
    _encounterName = CRC();
    _cGroupName = CRC();
    _bLocalPlayerSpawn = false;
    _iPriority = 0;
    _iMaxValue = 0;
    _iMinValue = 0;
    _bActive = false;
    _bInfinite = false;
    _bAutoSpawnOff = false;
    _bUseOnSwitch = false;
    _bOnSwitchValue = false;
    _fDelay = 0.0f;
    _fSpawnCounter = 0.0f;
}

}  // namespace fswth
