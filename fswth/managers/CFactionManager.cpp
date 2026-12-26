#include "fswth/managers/CFactionManager.h"

#include "engine/once.h"
#include "fswth/ai/CAIActor.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/main/Constants.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CSoldierCore.h"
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

// A member of the group is on its feet or can be helped up
bool HasLivingMember(CRC cGroup) {
    CGroupDefinition *pDefinition = CGroupManager::Get().GetGroupDefinition(cGroup);
    if (!pDefinition)
        return false;
    for (auto *pNode = pDefinition->_coreList.GetFirst(); pNode; pNode = pNode->next) {
        CAIActor *pActor = pNode->info->_pActor;
        if (!pActor || pActor->IsOut())
            continue;
        CAISoldier *pSoldier = pActor->GetSoldierPtr();
        if (!pSoldier || pSoldier->_pSoldier->_DmgState != DMG_IMMOBILE)
            return true;
    }
    return false;
}

}  // namespace

static const float UPDATE_DELAY = 1.0f;

CFaction::CFaction() {
    _cDisplayName = 0;
    _crcFactionName = 0;
    _bUseSquadInterface = false;
    _bMoveHotDefault = false;
    _alphaGroup = 0;
    _bravoGroup = 0;
    _charlieGroup = 0;
    _deltaGroup = 0;
    _crcNativeKey = 0;
    _cEliminatedTrig = 0;
    _cVictoryTrig = 0;
    _Color = 0xffffff;
    _reserveSpawning = RS_NEVER;
    _bReserveOnKill = false;
    _iReserves = 0;
    _iAttritionAmount = 0;
    _fAttritionDelay = 0.0f;
    _fAttritionCounter = 0.0f;
}

int CFaction::GetReserveCount() {
    return _iReserves;
}

void CFaction::SetReserveCount(int iNewCount) {
    _iReserves = iNewCount < 0 ? -1 : iNewCount;
}

void CFaction::ChangeReserveCount(int iDelta) {
    ChangeCount(_iReserves, iDelta);
}

void CFaction::SetAttritionAmount(int iAmount) {
    _iAttritionAmount = iAmount;
}

void CFaction::SetAttritionDelay(float fDelay) {
    _fAttritionDelay = fDelay;
    _fAttritionCounter = fDelay;
}

void CFaction::UpdateAttrition(float fElapsedTime) {
    if (_fAttritionDelay == 0.0f || _iAttritionAmount == 0)
        return;
    _fAttritionCounter -= fElapsedTime;
    if (_fAttritionCounter <= 0.0f) {
        _fAttritionCounter = _fAttritionDelay;
        ChangeReserveCount(-_iAttritionAmount);
    }
}

bool CFaction::ReservesAvailableForSpawning() {
    return _reserveSpawning != RS_NEVER && _iReserves != 0;
}

CSlot::CSlot() {
    _crcSlotName = CRC("Invalid");
    _cNoSpawnsTrig = 0;  // unset in the original, like the next one
    _cNoTicketsTrig = 0;
    _bRequired = false;
    _bConvertFromSpawnEncounters = false;
    _bAvailable = true;
    _bNoSpawns = false;
    _bNoActiveCharacters = false;
    _iSpawnTickets = -1;
}

int CSlot::GetTicketCount() {
    return _iSpawnTickets;
}

void CSlot::SetTicketCount(int iNewCount) {
    _iSpawnTickets = iNewCount < 0 ? -1 : iNewCount;
}

void CSlot::ChangeTicketCount(int iDelta) {
    ChangeCount(_iSpawnTickets, iDelta);
}

CFactionManager &CFactionManager::Get() {
    return fsw::Once([]() -> auto & {
        static CFactionManager me;
        return me;
    });
}

CFactionManager::CFactionManager() {
    _slotList.count = 0;
    _slotList.last = nullptr;
    _slotList.first = nullptr;
    _factionList.count = 0;
    _factionList.last = nullptr;
    _factionList.first = nullptr;
    _fUpdateCounter = 1.0f;
}

void CFactionManager::Cleanup() {
    _slotList.DeleteAll();
    _factionList.DeleteAll();
    _fUpdateCounter = UPDATE_DELAY;
}

void CFactionManager::AddSlot(CRC crcSlotName, ZeroList<CRC> &GroupNames, bool bRequired, bool bSpawnEncounters, CRC noSpawnsTrig, CRC noTicketsTrig, int iTickets) {
    if (GetSlot(crcSlotName))
        return;
    CSlot *slot = new CSlot;
    slot->_crcSlotName = crcSlotName;
    slot->_bRequired = bRequired;
    slot->_cNoSpawnsTrig = noSpawnsTrig;
    slot->_cNoTicketsTrig = noTicketsTrig;
    slot->SetTicketCount(iTickets);
    CSpawnManager::Get().CopyCharacterNames(slot->_GroupNames, GroupNames);
    slot->_bConvertFromSpawnEncounters = bSpawnEncounters;
    _slotList.Append(slot);
}

void CFactionManager::ConvertSlots() {
    // Slots that name spawn encounters get the groups of these
    for (auto *pSlot = _slotList.GetFirst(); pSlot; pSlot = pSlot->next) {
        CSlot *slot = pSlot->info;
        if (!slot->_bConvertFromSpawnEncounters)
            continue;
        ZeroList<CRC> GroupNames;
        for (auto *pName = slot->_GroupNames.GetFirst(); pName; pName = pName->next) {
            if (CSpawnEncounter *pEncounter = CSpawnManager::Get().FindEncounter(pName->info))
                GroupNames.Append(pEncounter->_cGroupName);
        }
        CSpawnManager::Get().CopyCharacterNames(slot->_GroupNames, GroupNames);
    }
}

void CFactionManager::AddFaction(CRC crcFactionName, ZeroList<CRC> &slotNames, bool bUseSquadInterface, int color, CRC alpha, CRC bravo, CRC charlie, CRC delta, CRC native, CRC eliminatedTrig, CRC victoryTrig, CRC cDisplayName) {
    if (GetFaction(crcFactionName))
        return;
    CFaction *newFaction = new CFaction;
    CSpawnManager::Get().CopyCharacterNames(newFaction->_slotNames, slotNames);
    newFaction->_cDisplayName = cDisplayName;
    newFaction->_crcFactionName = crcFactionName;
    newFaction->_Color = color;
    newFaction->_bUseSquadInterface = bUseSquadInterface;
    newFaction->_cEliminatedTrig = eliminatedTrig;
    newFaction->_cVictoryTrig = victoryTrig;
    if (bUseSquadInterface) {
        newFaction->_alphaGroup = alpha;
        newFaction->_bravoGroup = bravo;
        newFaction->_charlieGroup = charlie;
        newFaction->_deltaGroup = delta;
        newFaction->_crcNativeKey = native;
    }
    _factionList.Append(newFaction);
    CScoreManager::s_pMe->AddFaction(crcFactionName);
}

void CFactionManager::AddSlot(CRC crcSlotName, int GroupCount, CRC *pGroupNames, bool bRequired, CRC noSpawnsTrig, CRC noTicketsTrig, int iTickets) {
    if (GetSlot(crcSlotName))
        return;
    CSlot *slot = new CSlot;
    slot->_crcSlotName = crcSlotName;
    for (int i = 0; i < GroupCount; i++)
        slot->_GroupNames.Append(pGroupNames[i]);
    slot->_bRequired = bRequired;
    slot->_cNoSpawnsTrig = noSpawnsTrig;
    slot->_cNoTicketsTrig = noTicketsTrig;
    slot->SetTicketCount(iTickets);
    slot->_bConvertFromSpawnEncounters = false;
    _slotList.Append(slot);
}

void CFactionManager::AddFaction(CRC crcFactionName, int SlotCount, CRC *pSlotNames, bool bUseSquadInterface, int color, CRC alpha, CRC bravo, CRC charlie, CRC delta, CRC native, CRC eliminatedTrig, CRC victoryTrig, CRC cDisplayName) {
    if (GetFaction(crcFactionName))
        return;
    CFaction *faction = new CFaction;
    faction->_cDisplayName = cDisplayName;
    faction->_crcFactionName = crcFactionName;
    faction->_Color = color;
    faction->_bMoveHotDefault = true;
    for (int i = 0; i < SlotCount; i++)
        faction->_slotNames.Append(pSlotNames[i]);
    faction->_bUseSquadInterface = bUseSquadInterface;
    faction->_cEliminatedTrig = eliminatedTrig;
    faction->_cVictoryTrig = victoryTrig;
    if (bUseSquadInterface) {
        faction->_alphaGroup = alpha;
        faction->_bravoGroup = bravo;
        faction->_charlieGroup = charlie;
        faction->_deltaGroup = delta;
        faction->_crcNativeKey = native;
    }
    _factionList.Append(faction);
    CScoreManager::s_pMe->AddFaction(crcFactionName);
}

CRC CFactionManager::GetFactionCRC(CAIActor *pActor) {
    return pActor ? pActor->_pCore->_cFaction : CRC(0);
}

CFaction *CFactionManager::GetFaction(CRC crcFaction) {
    for (auto iter = _factionList.GetHead(); iter; ++iter) {
        if ((*iter)->_crcFactionName == crcFaction)
            return *iter;
    }
    return nullptr;
}

CFaction *CFactionManager::GetFaction(CSlot *pSlot) {
    if (!pSlot)
        return nullptr;
    for (auto iter = _factionList.GetHead(); iter; ++iter) {
        for (auto *pName = (*iter)->_slotNames.GetFirst(); pName; pName = pName->next) {
            if (pSlot->_crcSlotName == pName->info)
                return *iter;
        }
    }
    return nullptr;
}

CFaction *CFactionManager::GetFaction(CAIActor *pActor) {
    return GetFaction(GetFactionCRC(pActor));
}

CFaction *CFactionManager::GetFaction(CAITeam *pTeam) {
    if (!pTeam || !pTeam->_pLeaderAI || !pTeam->_pLeaderAI->_pActor)
        return nullptr;
    CAISoldier *pLeader = pTeam->_pLeaderAI->_pActor->GetSoldierPtr();
    return pLeader ? GetFaction(pLeader->_pCore->_cFaction) : nullptr;
}

CFaction *CFactionManager::GetSinglePlayerFaction() {
    CFaction *pFaction = GetFaction(_crcSinglePlayerFaction);
    return pFaction ? pFaction : GetFaction(CRC("FirstFaction"));
}

CFaction *CFactionManager::GetLocalPlayerFaction() {
    CFaction *pFaction = GetFaction(CPlayerManager::Get().GetLocalPlayer()->_cFactionName);
    return pFaction ? pFaction : GetFaction(CRC("FirstFaction"));
}

CRC CFactionManager::GetLocalPlayerFactionCRC() {
    return GetLocalPlayerFaction()->_crcFactionName;
}

CFaction *CFactionManager::GetViewedFaction() {
    CCore *pViewed = CHUDCmd::Get()._pViewedCore;
    if (!pViewed || !pViewed->_pActor)
        return nullptr;
    return GetFaction(pViewed->_pActor->_pCore->_cFaction);
}

CSlot *CFactionManager::GetSlot(CRC crcSlot) {
    for (auto iter = _slotList.GetHead(); iter; ++iter) {
        if ((*iter)->_crcSlotName == crcSlot)
            return *iter;
    }
    return nullptr;
}

CSlot *CFactionManager::GetSlot(CCore *pCore) {
    if (!pCore)
        return nullptr;
    for (auto iter = _slotList.GetHead(); iter; ++iter) {
        for (auto *pName = (*iter)->_GroupNames.GetFirst(); pName; pName = pName->next) {
            if (CGroupDefinition *pDefinition = CGroupManager::Get().GetGroupDefinition(pName->info)) {
                if (pDefinition->ContainsCore(pCore))
                    return *iter;
            }
        }
    }
    return nullptr;
}

void CFactionManager::PutSoldiersInFactions() {
    ConvertSlots();
    for (auto factIter = _factionList.GetHead(); factIter; ++factIter) {
        CFaction *pFaction = *factIter;
        for (auto slotIter = pFaction->_slotNames.GetHead(); slotIter; ++slotIter) {
            CSlot *pSlot = GetSlot(*slotIter);
            if (!pSlot)
                continue;
            for (auto groupIter = pSlot->_GroupNames.GetHead(); groupIter; ++groupIter) {
                CGroupDefinition *pDefinition = CGroupManager::Get().GetGroupDefinition(*groupIter);
                if (!pDefinition)
                    continue;
                for (auto memberIter = pDefinition->_coreList.GetHead(); memberIter; ++memberIter) {
                    if (*memberIter)
                        (*memberIter)->_cFaction = pFaction->_crcFactionName;
                }
            }
        }
    }
}

void CFactionManager::CreateDefaults() {
    ZeroList<CRC> emptyList;
    AddFaction(CRC("Default"), emptyList, false, 0xffffff, 0, 0, 0, 0, 0, 0, 0, 0);
    AddFaction(SPECTATOR_FACTION, emptyList, false, 0xffffff, 0, 0, 0, 0, 0, 0, 0, 0);

    const CRC cFirstFaction("FirstFaction"), cAlpha("Alpha"), cBravo("Bravo");
    if (CUIPlayerManager::Get().GetLocalPlayer()._factionName != cFirstFaction ||
            GetFaction(cFirstFaction))
        return;

    // The level says nothing about factions: everybody is in one, the player's side in two fire teams
    bool bUseSquadInterface = false;
    CGroupManager &groupManager = CGroupManager::Get();
    CGroupDefinition *pGroupDef = groupManager.CreateGroupDefinition(CRC("FirstGroup"));
    pGroupDef->_bFireteam = false;
    CGroupDefinition *pAlphaGroupDef = groupManager.CreateGroupDefinition(cAlpha);
    pAlphaGroupDef->_bFireteam = true;
    CGroupDefinition *pBravoGroupDef = groupManager.CreateGroupDefinition(cBravo);
    pBravoGroupDef->_bFireteam = true;
    for (auto i = CSpawnManager::Get()._CoreList.GetHead(); i; ++i) {
        CCore *pCore = *i;
        if (pCore->_eType != CCore::CT_SOLDIER)
            continue;
        CGroupDefinition *pDefinition = pGroupDef;
        if (pCore->GetSide() == 0) {
            const int iTeam = static_cast<CSoldierCore *>(pCore)->_iFlags & 0xff;
            if (iTeam == 0 && pAlphaGroupDef->_coreList.GetCount() < 4)
                pDefinition = pAlphaGroupDef;
            else if (iTeam == 1 && pBravoGroupDef->_coreList.GetCount() < 4)
                pDefinition = pBravoGroupDef;
            if (pDefinition != pGroupDef)
                bUseSquadInterface = true;
        }
        pDefinition->AddCore(pCore);
    }
    ZeroList<CRC> groupNames;
    if (bUseSquadInterface) {
        groupNames.Append(cAlpha);
        groupNames.Append(cBravo);
    } else {
        groupNames.Append(CRC("FirstGroup"));
    }
    AddSlot(CRC("FirstSlot"), groupNames, true, false, 0, 0, 0);
    ZeroList<CRC> slotNames;
    slotNames.Append(CRC("FirstSlot"));
    AddFaction(cFirstFaction, slotNames, false, 0xffffff, 0, 0, 0, 0, 0, 0, 0, 0);
    if (CFaction *pFaction = GetFaction(cFirstFaction)) {
        pFaction->_bUseSquadInterface = bUseSquadInterface;
        pFaction->_alphaGroup = bUseSquadInterface ? cAlpha : CRC(0);
        pFaction->_bravoGroup = bUseSquadInterface ? cBravo : CRC(0);
        pFaction->_charlieGroup = 0;
        pFaction->_deltaGroup = 0;
    }
    _crcSinglePlayerFaction = cFirstFaction;
}

void CFactionManager::CreateInitialGroups() {
    CGroupManager &groupManager = CGroupManager::Get();
    for (auto iter = _factionList.GetHead(); iter; ++iter) {
        CFaction *pFaction = *iter;
        if (pFaction->_crcFactionName == SPECTATOR_FACTION)
            continue;
        if (pFaction->_bUseSquadInterface) {
            groupManager.CreateGroup(pFaction->_alphaGroup);
            groupManager.CreateGroup(pFaction->_bravoGroup);
            groupManager.CreateGroup(pFaction->_charlieGroup);
            groupManager.CreateGroup(pFaction->_deltaGroup);
            continue;
        }
        for (auto i = pFaction->_slotNames.GetHead(); i; ++i) {
            CSlot *pSlot = GetSlot(*i);
            if (!pSlot)
                continue;
            for (auto groupIter = pSlot->_GroupNames.GetHead(); groupIter; ++groupIter)
                groupManager.CreateGroup(*groupIter);
        }
    }
}

void CFactionManager::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_SAVE) {
        for (auto f = _factionList.GetHead(); f; ++f) {
            pStream->WriteCRC((*f)->_alphaGroup);
            pStream->WriteCRC((*f)->_bravoGroup);
            pStream->WriteCRC((*f)->_charlieGroup);
            pStream->WriteCRC((*f)->_deltaGroup);
            pStream->WriteBit((*f)->_bUseSquadInterface);
        }
        for (auto s = _slotList.GetHead(); s; ++s) {
            pStream->WriteI16(static_cast<unsigned short>((*s)->_GroupNames.GetCount()));
            for (auto g = (*s)->_GroupNames.GetHead(); g; ++g)
                pStream->WriteCRC(*g);
        }
    } else if (pass == LSP_LOAD) {
        for (auto f = _factionList.GetHead(); f; ++f) {
            (*f)->_alphaGroup = pStream->ReadCRC();
            (*f)->_bravoGroup = pStream->ReadCRC();
            (*f)->_charlieGroup = pStream->ReadCRC();
            (*f)->_deltaGroup = pStream->ReadCRC();
            (*f)->_bUseSquadInterface = pStream->ReadBit();
        }
        for (auto s = _slotList.GetHead(); s; ++s) {
            (*s)->_GroupNames.RemoveAll();
            for (int count = pStream->ReadI16(); count > 0; count--)
                (*s)->_GroupNames.Append(pStream->ReadCRC());
        }
    }
}

void CFactionManager::Update(float fElapsedTime) {
    _fUpdateCounter -= fElapsedTime;
    if (_fUpdateCounter > 0.0f)
        return;
    const float fUpdateTime = UPDATE_DELAY - _fUpdateCounter;
    _fUpdateCounter = UPDATE_DELAY;

    for (auto *pNode = _slotList.GetFirst(); pNode; pNode = pNode->next) {
        CSlot *pSlot = pNode->info;
        CManualTrigger::SetManualTrigger(pSlot->_cNoTicketsTrig, pSlot->_iSpawnTickets == 0, 0);
        CManualTrigger::SetManualTrigger(pSlot->_cNoSpawnsTrig, true, 0);
        pSlot->_bNoSpawns = true;
        pSlot->_bNoActiveCharacters = true;
    }
    for (auto *pNode = CSpawnManager::Get()._encounterList.GetFirst(); pNode; pNode = pNode->next) {
        CSpawnEncounter *pEncounter = pNode->info;
        ZeroList<CCore *> spawnableCoreList;
        pEncounter->GetSpawnableCoreList(spawnableCoreList);
        if (pEncounter->_pParentSlot && pEncounter->MP_CanSpawn() && spawnableCoreList.GetCount() > 0) {
            CManualTrigger::SetManualTrigger(pEncounter->_pParentSlot->_cNoSpawnsTrig, false, 0);
            pEncounter->_pParentSlot->_bNoSpawns = false;
        }
    }
    for (auto *pNode = CSpawnManager::Get()._CoreList.GetFirst(); pNode; pNode = pNode->next) {
        CCore *pCore = pNode->info;
        if (!pCore->_pActor)
            continue;
        CAISoldier *pSoldier = pCore->_pActor->GetSoldierPtr();
        if (pSoldier && pSoldier->_pSoldier->_DmgState == DMG_IMMOBILE)
            continue;
        if (pCore->_eType == CCore::CT_VEHICLE && pCore->_pActor->IsOut())
            continue;
        if (CSlot *pSlot = GetSlot(pCore))
            pSlot->_bNoActiveCharacters = false;
    }

    for (auto *pNode = _factionList.GetFirst(); pNode; pNode = pNode->next) {
        CFaction *pFaction = pNode->info;
        if (!pFaction)
            continue;
        pFaction->UpdateAttrition(fUpdateTime);
        bool bHasValidSlot = false;
        if (pFaction->_bUseSquadInterface) {
            bHasValidSlot = HasLivingMember(pFaction->_alphaGroup) || HasLivingMember(pFaction->_bravoGroup) ||
                    HasLivingMember(pFaction->_charlieGroup) || HasLivingMember(pFaction->_deltaGroup);
        } else {
            for (auto *pName = pFaction->_slotNames.GetFirst(); pName && !bHasValidSlot; pName = pName->next) {
                CSlot *pSlot = GetSlot(pName->info);
                if (pSlot && (!pSlot->_bNoSpawns || !pSlot->_bNoActiveCharacters))
                    bHasValidSlot = true;
            }
        }
        CManualTrigger::SetManualTrigger(pFaction->_cEliminatedTrig, !bHasValidSlot, 0);
    }
}

void CFactionManager::SetSinglePlayerFactionCRC(CRC crcFaction) {
    _crcSinglePlayerFaction = crcFaction;  // inlined
}

CRC CFactionManager::GetSinglePlayerFactionCRC() {
    return _crcSinglePlayerFaction;  // inlined
}

const ZeroList<CSlot *> &CFactionManager::GetSlotList() {
    return _slotList;
}

const ZeroList<CFaction *> &CFactionManager::GetFactionList() {
    return _factionList;
}

CRC CFactionManager::GetLocalAlpha() {
    CFaction *pFaction = GetLocalPlayerFaction();
    return pFaction ? pFaction->_alphaGroup : CRC(0);
}

CRC CFactionManager::GetLocalBravo() {
    CFaction *pFaction = GetLocalPlayerFaction();
    return pFaction ? pFaction->_bravoGroup : CRC(0);
}

CRC CFactionManager::GetLocalCharlie() {
    CFaction *pFaction = GetLocalPlayerFaction();
    return pFaction ? pFaction->_charlieGroup : CRC(0);
}

CRC CFactionManager::GetLocalDelta() {
    CFaction *pFaction = GetLocalPlayerFaction();
    return pFaction ? pFaction->_deltaGroup : CRC(0);
}

CRC CFactionManager::GetUSAlpha() {
    CFaction *pFaction = GetSinglePlayerFaction();
    return pFaction ? pFaction->_alphaGroup : CRC(0);
}

CRC CFactionManager::GetUSBravo() {
    CFaction *pFaction = GetSinglePlayerFaction();
    return pFaction ? pFaction->_bravoGroup : CRC(0);
}

CRC CFactionManager::GetUSCharlie() {
    CFaction *pFaction = GetSinglePlayerFaction();
    return pFaction ? pFaction->_charlieGroup : CRC(0);
}

CRC CFactionManager::GetUSDelta() {
    CFaction *pFaction = GetSinglePlayerFaction();
    return pFaction ? pFaction->_deltaGroup : CRC(0);
}

}  // namespace fswth
