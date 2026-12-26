#include "fswth/hud/hud_misc/CHUDActorDataManager.h"

#include "fswth/ai/CAIActor.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/ai/threat/CAIThreat.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_util/HUDConfig.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/network/CNetState.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/runtime/local_players.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

bool g_bHACKShowRangerKills;

static constexpr int s_CacheSize = 64;
static _UFTLCacheStats s__cacheStats;

static void UpdateCores(CHUDActorDataManager &manager, CPlayer *pPlayer) {
    for (auto iter = pPlayer->_controlledCoreList.GetHead(); iter; ++iter) {
        CCore *pCore = *iter;
        if (!pCore)
            continue;
        CHUDActorData *pData = manager.GetActorData(pCore);
        CAIActor *pActor = pCore->_pActor;
        if (!pActor || pActor->IsOut()) {
            manager.RemoveActorData(pData);
        } else {
            if (pData)
                pData->_TeamInfo[1]._bKnown = true;
            manager.MarkActorVisible(pActor, CRC());
        }
    }
}

static int HashOf(const CAIActor *lpActor, CRC crcTeam) {
    return static_cast<int>(((reinterpret_cast<uintptr_t>(lpActor) >> 4) ^ crcTeam.crc) % s_CacheSize);
}

CHUDActorDataManager &CHUDActorDataManager::Get() {
    static local_players::PerPlayer<CHUDActorDataManager> singleton;
    return *singleton;
}

void CHUDActorDataManager::Setup() {
    Cleanup();
}

void CHUDActorDataManager::Cleanup() {
    _ReconCount = 0;
    while (CHUDActorData *pData = _pActorDataHead) {
        _pActorDataHead = pData->_pNext;
        pData->Clear();
        --_Count;
    }
}

void CHUDActorDataManager::Update(float dt) {
    ClearAllVisible();
    UpdatePlayerSoldiers();
    if (CNetState::Get().IsMultiplayer())
        UpdateFriendlySoldiers();
    UpdateFromThreatLists();
    UpdateTimers(dt);
}

void CHUDActorDataManager::PreRender(float dt) {
    for (CHUDActorData *pData = _pActorDataHead; pData; pData = pData->_pNext)
        pData->_HUDIcons.Update(dt);
}

void CHUDActorDataManager::ClearAllVisible() {
    for (CHUDActorData *pData = _pActorDataHead; pData; pData = pData->_pNext)
        if (!pData->_bDead)
            for (int i = 1; i < CHUDActorData::ARRAY_SIZE; i++)
                pData->_TeamInfo[i]._bKnown = false;
}

void CHUDActorDataManager::MarkActorVisible(CAIActor *pAIActor, CRC team) {
    CHUDActorData *pData = GetActorData(pAIActor->_pCore);
    if (!pData)
        pData = CreateActorData(pAIActor->_pCore);
    if (pData)
        MarkActorDataVisible(pData, team);
}

void CHUDActorDataManager::UpdatePlayerSoldiers() {
    UpdateCores(*this, CPlayerManager::Get().GetLocalPlayer());
}

void CHUDActorDataManager::UpdateFriendlySoldiers() {
    CPlayerManager &players = CPlayerManager::Get();
    for (auto iter = players._PlayerList.GetHead(); iter; ++iter) {
        CPlayer *pPlayer = *iter;
        if (pPlayer->_cFactionName == players.GetLocalPlayer()->_cFactionName && pPlayer != players.GetLocalPlayer())
            UpdateCores(*this, pPlayer);
    }
}

[[maybe_unused]] static void AddToUFTLCache(CAIActor *lpActor, CRC crcTeam, _UFTLCacheItem *cache) {
    const int start = HashOf(lpActor, crcTeam);
    for (int i = 0; i < s_CacheSize; i++) {
        _UFTLCacheItem &item = cache[(start + i) % s_CacheSize];
        if (!item.lpActor) {
            item.lpActor = lpActor;
            item.crcTeam = crcTeam;
            return;
        }
    }
}

[[maybe_unused]] static _UFTLCacheItem *FindUFTLCacheItem(CAIActor *lpActor, CRC crcTeam, _UFTLCacheItem *cache) {
    const int start = HashOf(lpActor, crcTeam);
    for (int i = 0; i < s_CacheSize; i++) {
        _UFTLCacheItem &item = cache[(start + i) % s_CacheSize];
        if (!item.lpActor)
            return nullptr;
        if (item.lpActor == lpActor && item.crcTeam == crcTeam)
            return &item;
    }
    return nullptr;
}

void CHUDActorDataManager::UpdateFromThreatLists() {
    _UFTLCacheItem cache[s_CacheSize] = {};
    s__cacheStats = {};
    CPlayer *pPlayer = CPlayerManager::Get().GetLocalPlayer();
    for (auto core = pPlayer->_controlledCoreList.GetHead(); core; ++core) {
        CAIActor *pActor = (*core)->_pActor;
        if (!pActor)
            continue;
        const bool bVehicle = (*core)->_eType == CCore::CT_VEHICLE;
        CRC crcTeam;
        if (bVehicle)
            crcTeam = pActor->GetVehiclePtr()->GetVehicle()->_crcGroup;
        else if (const CAITeam *pTeam = pActor->GetTeam())
            crcTeam = pTeam->_Label;
        else
            continue;
        const int index = CHUDActorData::GetIndexFromCRC(crcTeam);
        for (auto *pNode = pActor->_ThreatTracker._Threats.GetFirst(); pNode; pNode = pNode->GetNext()) {
            const CAIThreat &threat = pNode->info;
            CAIActor *pThreat = threat._pActor ? threat._pActor->_pActor : nullptr;
            if (!pThreat)
                continue;
            if (pThreat->IsOut()) {
                if (CHUDActorData *pData = GetActorData(pThreat->_pCore))
                    pData->_TeamInfo[index]._bKnown = true;
            } else if (threat._Radius == 0.0f && !threat._bTargetLost) {
                if (FindUFTLCacheItem(pThreat, crcTeam, cache)) {
                    ++(bVehicle ? s__cacheStats.dwVehicleHits : s__cacheStats.dwSoldierHits);
                } else {
                    MarkActorVisible(pThreat, crcTeam);
                    AddToUFTLCache(pThreat, crcTeam, cache);
                    ++(bVehicle ? s__cacheStats.dwVehicleMisses : s__cacheStats.dwSoldierMisses);
                }
            }
        }
    }
}

void CHUDActorDataManager::UpdateTimers(float dt) {
    CHUDActorData *pNext;
    for (CHUDActorData *pData = _pActorDataHead; pData; pData = pNext) {
        pNext = pData->_pNext;
        if (!pData->_bDead) {
            if (CAIActor *pActor = pData->GetAIActor(); pActor && pActor->IsOut()) {
                if (g_bHACKShowRangerKills)
                    pData->_TeamInfo[3]._bKnown = true;
                pData->_DeadCDTimer = HUDConfig.Float(HUD_CFG_FLT_ENEMY_DEAD_TIME);
                pData->_bDead = true;
            }
        }
        if (pData->_bDead) {
            pData->_DeadCDTimer -= dt;
            if (pData->_DeadCDTimer < 0.0001f) {
                RemoveActorData(pData);
                continue;
            }
        }
        float shortest = std::numeric_limits<float>::max();
        for (int i = 1; i < CHUDActorData::ARRAY_SIZE; i++) {
            CHUDActorData::CTeamInfo &info = pData->_TeamInfo[i];
            shortest = std::min(shortest, info._TimeSinceLastVisible);
            if (!info._bKnown)
                info._TimeSinceLastVisible += dt;
        }
        if (shortest > HUDConfig.Float(HUD_CFG_FLT_ENEMY_INVIS_LIFETIME))
            RemoveActorData(pData);
    }
}

// The original also looks up the entity of the alpha team's leader here, for a report that is no longer sent
void CHUDActorDataManager::ReconArea(const ZeroVector3 Center, float Radius) {
    _ReconCount = 0;
    ZeroList<CCore *> targets;
    CAIManager::Get().GetHumanTargetList(targets);
    for (auto iter = targets.GetHead(); iter; ++iter) {
        CAIActor *pActor = (*iter)->_pActor;
        CAISoldier *pSoldier = pActor ? pActor->GetSoldierPtr() : nullptr;
        if (!pSoldier || pActor->IsOut() || pSoldier->_bInvisibleToRecon)
            continue;
        const ZeroVector3 pos = pActor->GetWorldPos();
        const float dx = pos.x - Center.x;
        const float dz = pos.z - Center.z;
        if (dx * dx + dz * dz < Radius * Radius)
            MarkReconInfo(pActor->_pCore);
    }
    ZeroList<CCore *> vehicles;
    CAIManager::Get().GetVehicleTargetList(vehicles);
    for (auto iter = vehicles.GetHead(); iter; ++iter) {
        CAIActor *pActor = (*iter)->_pActor;
        CAIVehicle *pVehicle = pActor ? pActor->GetVehiclePtr() : nullptr;
        if (!pVehicle || !pVehicle->GetVehicle() || pActor->IsOut())
            continue;
        const ZeroVector3 delta = pActor->GetWorldPos() - Center;
        if (delta.x * delta.x + delta.y * delta.y + delta.z * delta.z < Radius * Radius)
            MarkReconInfo(pActor->_pCore);
    }
}

CHUDActorData *CHUDActorDataManager::GetActorData(const CCore *pCore) {
    for (CHUDActorData *pData = _pActorDataHead; pData; pData = pData->_pNext)
        if (pData->_pCore == pCore)
            return pData;
    return nullptr;
}

CHUDActorData *CHUDActorDataManager::CreateActorData(CCore *pCore) {
    if (!pCore || pCore->_coreState != CCore::CSTATE_ACTIVE || _Count >= MAX_ACTORS)
        return nullptr;
    CHUDActorData *pData = nullptr;
    for (CHUDActorData &data : _ActorData) {
        if (!data.GetAIActor()) {
            pData = &data;
            break;
        }
    }
    if (!pData)
        return nullptr;
    // The original leaves the entry of a core that lost its actor in the list and breaks the list here
    if (pData->_pCore)
        RemoveActorData(pData);
    pData->Clear();
    pData->_HUDIcons.Setup(pData);
    pData->_pCore = pCore;
    if (pCore->_eType == CCore::CT_VEHICLE)
        pData->_Type = HUD_ENEMY_TYPE_WEAPON_MOBILE;
    else if (pCore->_eType == CCore::CT_CIVILIAN || pCore->_eType == CCore::CT_SOLDIER)
        pData->_Type = HUD_ENEMY_TYPE_HUMAN_ARMED;
    else
        pData->_Type = HUD_ENEMY_TYPE_UNKNOWN;
    ++_Count;
    pData->_pNext = _pActorDataHead;
    pData->_pPrev = nullptr;
    if (_pActorDataHead)
        _pActorDataHead->_pPrev = pData;
    _pActorDataHead = pData;
    return pData;
}

void CHUDActorDataManager::RemoveActorData(CCore *pCore) {
    RemoveActorData(GetActorData(pCore));
}

void CHUDActorDataManager::RemoveActorData(CHUDActorData *pData) {
    if (!pData)
        return;
    RemoveReconInfo(GetReconInfo(pData->_pCore));
    if (pData->_pNext)
        pData->_pNext->_pPrev = pData->_pPrev;
    if (pData->_pPrev)
        pData->_pPrev->_pNext = pData->_pNext;
    else
        _pActorDataHead = pData->_pNext;
    pData->_pNext = nullptr;
    pData->_pPrev = nullptr;
    pData->Clear();
    --_Count;
}

void CHUDActorDataManager::MarkActorDataVisible(CHUDActorData *pData, CRC team) {
    CAIActor *pActor = pData ? pData->GetAIActor() : nullptr;
    if (!pActor)
        return;
    CHUDActorData::CTeamInfo &info = pData->_TeamInfo[CHUDActorData::GetIndexFromCRC(team)];
    pData->_UnderFireLevel = CHUDActorData::UNDER_FIRE_LEVEL_NONE;
    info._bKnown = true;
    info._LastKnownPos = pActor->GetWorldPos();
    info._TimeSinceLastVisible = 0.0f;
    if (CAISoldier *pSoldier = pActor->GetSoldierPtr())
        if (CAITeam *pTeam = CAIManager::Get().GetTeamByCRC(team, false))
            info._Coverage = CRulesManager::Get().GetTotalCoverage(pSoldier, pTeam, nullptr, true);
    RemoveReconInfo(GetReconInfo(pData->_pCore));
}

CHUDActorReconInfo *CHUDActorDataManager::GetReconInfo(const CCore *pCore) {
    for (unsigned int i = 0; i < _ReconCount; i++)
        if (_ReconData[i]._pCore && _ReconData[i]._pCore == pCore)
            return &_ReconData[i];
    return nullptr;
}

CHUDActorReconInfo *CHUDActorDataManager::CreateReconInfo(CCore *pCore) {
    if (!pCore || !pCore->_pActor || _ReconCount >= MAX_ACTORS)
        return nullptr;
    CHUDActorReconInfo &info = _ReconData[_ReconCount++];
    info._ReconPos = pCore->_pActor->GetWorldPos();
    info._pCore = pCore;
    return &info;
}

void CHUDActorDataManager::RemoveReconInfo(CHUDActorReconInfo *pInfo) {
    if (pInfo)
        *pInfo = _ReconData[--_ReconCount];
}

void CHUDActorDataManager::MarkReconInfo(CCore *pCore) {
    if (pCore->_coreState != CCore::CSTATE_ACTIVE)
        return;
    CHUDActorReconInfo *pInfo = GetReconInfo(pCore);
    if (!pInfo)
        pInfo = CreateReconInfo(pCore);
    if (pInfo)
        pInfo->_ReconPos = pCore->_pActor->GetWorldPos();
}

void CHUDActorDataManager::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    const uint32_t countBits = CBitStream::CalcBitSize(MAX_ACTORS);
    if (pass == LSP_LINK_SAVE) {
        pStream->WriteBits(_ReconCount, countBits);
        for (unsigned int i = 0; i < _ReconCount; i++) {
            pStream->WriteVector3(_ReconData[i]._ReconPos);
            CLoadSave::SavePtr(pStream, _ReconData[i]._pCore);
        }
    } else if (pass == LSP_LINK_LOAD) {
        _ReconCount = std::min<unsigned int>(pStream->ReadBits(countBits), MAX_ACTORS);
        for (unsigned int i = 0; i < _ReconCount; i++) {
            _ReconData[i]._ReconPos = pStream->ReadVector3();
            _ReconData[i]._pCore = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
        }
    }
}

CHUDActorData *CHUDActorDataManager::GetActorDataHeadHostile() const {
    CCore *pViewed = CHUDCmd::Get()._pViewedCore;
    CAISoldier *pSoldier = pViewed ? pViewed->GetAISoldier() : nullptr;
    if (!_pActorDataHead || !pSoldier)
        return nullptr;
    CAIActor *pActor = _pActorDataHead->GetAIActor();
    if (pActor && pActor->IsHostileTo(static_cast<int>(pSoldier->_Side)))
        return _pActorDataHead;
    return _pActorDataHead->GetNextHostile();
}

// Returns a hostile head too, as in the original. Nothing calls it.
CHUDActorData *CHUDActorDataManager::GetActorDataHeadFriendly() const {
    CCore *pViewed = CHUDCmd::Get()._pViewedCore;
    CAISoldier *pSoldier = pViewed ? pViewed->GetAISoldier() : nullptr;
    if (!_pActorDataHead)
        return nullptr;
    CAIActor *pActor = _pActorDataHead->GetAIActor();
    if (pActor && pSoldier && pActor->IsHostileTo(static_cast<int>(pSoldier->_Side)))
        return _pActorDataHead;
    return _pActorDataHead->GetNextFriendly();
}

const CHUDActorData *CHUDActorDataManager::FindActorData(const CCore *pCore) {
    return GetActorData(pCore);
}

unsigned int CHUDActorDataManager::GetActorCount() const {
    return _Count;
}

CHUDActorData *CHUDActorDataManager::GetActorDataHead() const {
    return _pActorDataHead;  // inlined
}

unsigned int CHUDActorDataManager::GetReconCount() const {
    return _ReconCount;  // inlined
}

const CHUDActorReconInfo *CHUDActorDataManager::GetReconArray() const {
    return _ReconData;
}

const CHUDActorData *CHUDActorDataManager::GetActorDataArray() const {
    return _ActorData;
}

CHUDActorDataManager::CHUDActorDataManager() : _pActorDataHead(nullptr), _Count(0), _ReconCount(0) {}

CHUDActorDataManager::~CHUDActorDataManager() {}

}  // namespace fswth
