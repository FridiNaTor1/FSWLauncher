#include "fswth/loadsave/coop_save.h"

#include <algorithm>
#include <iterator>
#include <map>
#include <utility>
#include <vector>

#include "engine/platform/whole_file.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CLoadSaveManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/network/CNetGame.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/CNetState.h"
#include "fswth/runtime/as_original.h"
#include "fswth/runtime/files.h"
#include "fswth/runtime/saves.h"
#include "fswth/runtime/strings.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/utility/CBitStream.h"

namespace fswth::coop_save {

static std::vector<int> g_Order;
static std::vector<unsigned char> g_Kept;
static bool g_bGuest;

bool IsActive() {
    return CNetState::Get().IsMultiplayer() && !CCampaignManager::Get().IsVSMultiplayer();
}

static CRC GetLevelOf(CRC campaign, CBitStream &stream) {
    CRC saved, level;
    stream.ReadData(&saved.crc, sizeof saved.crc);
    stream.ReadData(&level.crc, sizeof level.crc);
    return saved == campaign && CCampaignManager::Get().CampaignExistsFromLevel(level) ? level : CRC();
}

static fsw::FileRead ReadFile(CRC campaign, CBitStream &stream) {
    std::vector<unsigned char> data;
    const fsw::FileRead read = CProfileManager::Get().ReadSave(GetFileName(campaign).c_str(), data);
    return read == fsw::FileRead::Whole && !CProfileManager::Unpack(data, &stream) ? fsw::FileRead::Missing : read;
}

static bool OwnIsFurther() {
    const CSettings &settings = CSettings::Get();
    CBitStream stream(320000);
    if (!g_bGuest)
        return false;
    if (const fsw::FileRead read = ReadFile(settings._currentCampaign, stream); read != fsw::FileRead::Whole)
        return read == fsw::FileRead::Failed;  // it may be
    const CRC own = GetLevelOf(settings._currentCampaign, stream);
    const CCampaign &campaign = CCampaignManager::Get().GetCampaign(settings._currentCampaign);
    return own != CRC() && campaign.GetLevelIndex(own) > campaign.GetLevelIndex(settings._currentLevel);
}

bool IsWriter() {
    return IsActive() && !AsOriginal() && (!CNetState::Get()._bNetworking || (CNetManager::Get()._isHost && !OwnIsFurther()));
}

void Enter(bool bGuest) {
    g_bGuest = bGuest;
    g_Kept.clear();
}

void TakeOver() {
    CBitStream stream(320000);
    if (HasKept() && IsWriter() && CProfileManager::Unpack(g_Kept, &stream)) {
        stream.SeekBit(static_cast<int>((g_Kept.size() - sizeof(XCALCSIG_SIGNATURE)) * 8));
        CProfileManager::Get().SaveSavedGame(&stream);
    }
}

std::string GetFileName(CRC campaign) {
    const std::string name = CCampaignManager::Get().GetCampaign(campaign)._Data->_Campaign.saveName;
    return AsOriginal() ? name : name + "_C";
}

bool Exists(CRC campaign) {
    return CProfileManager::Get().Look(GetFileName(campaign).c_str()) != files::Found::No;
}

bool Read(CRC campaign, std::vector<unsigned char> &data) {
    if (HasKept()) {
        data = g_Kept;
        return true;
    }
    return CProfileManager::Get().ReadSave(GetFileName(campaign).c_str(), data) == fsw::FileRead::Whole;
}

void SetKept(std::vector<unsigned char> data) {
    g_Kept = std::move(data);
}

bool HasKept() {
    return !g_Kept.empty() && IsActive() && CNetState::Get()._bNetworking;
}

const std::vector<unsigned char> &GetKept() {
    return g_Kept;
}

CRC GetLevel(CRC campaign) {
    CBitStream stream(320000);
    const bool bRead = HasKept() ? CProfileManager::Unpack(g_Kept, &stream) : ReadFile(campaign, stream) == fsw::FileRead::Whole;
    return bRead ? GetLevelOf(campaign, stream) : CRC();
}

bool IsReadable(CRC campaign) {
    CBitStream stream(320000);
    const fsw::FileRead read = !HasKept() ? ReadFile(campaign, stream)
            : CProfileManager::Unpack(g_Kept, &stream) ? fsw::FileRead::Whole : fsw::FileRead::Missing;
    CLoadSaveManager::s_Last = read == fsw::FileRead::Failed ? CLoadSaveManager::UNREADABLE : CLoadSaveManager::DAMAGED;
    return read == fsw::FileRead::Whole && GetLevelOf(campaign, stream) != CRC() &&
           CLoadSaveManager::Check(&stream) == CLoadSaveManager::READABLE;
}

void Delete(CRC campaign) {
    // The file is this machine's own, and not of this session, as long as another one stands for it; unless this machine is
    // the one that writes: then it is an older save of the session, and the newer one couldn't be written.
    if (HasKept()) {
        const bool bOwn = !IsWriter();
        g_Kept.clear();
        if (bOwn)
            return;
    }
    CProfileManager &profiles = CProfileManager::Get();
    const std::string name = GetFileName(campaign);
    if (!Exists(campaign) || !profiles.DeleteProfileFile(name.c_str(), profiles._currentProfile))
        return;
    profiles._currentProfile.RemoveSave(name.c_str());
    profiles.SaveSelectedProfile();
}

void SetOrder(std::span<const int> order) {
    g_Order.assign(order.begin(), order.end());
}

bool Load(CRC campaign) {
    const CRC level = GetLevel(campaign);
    if (level == CRC() || !IsActive())
        return false;
    CSettings &settings = CSettings::Get();
    settings._currentCampaign = campaign;
    settings.SetCurrentLevel(level);
    return settings.LoadSave(true);
}

// By the names, then the places left over in their order: the same on every machine
static std::vector<int> FindOrder(CNetGame &game, const std::vector<CPlayer *> &saved) {
    std::vector<int> order(game._NumPlayers, -1);
    std::vector<bool> taken(saved.size());
    for (uint32_t i = 0; i < game._NumPlayers; i++) {
        wchar name[kNameSize];
        str::Copy(name, game.GetPlayerByIndex(i)->_szPlayerName, kNameSize);
        for (size_t k = 0; k < saved.size() && order[i] < 0; k++)
            if (!taken[k] && !str::Compare(saved[k]->_playerName, name)) {
                order[i] = static_cast<int>(k);
                taken[k] = true;
            }
    }
    for (int &place : order) {
        if (place >= 0)
            continue;
        const size_t left = static_cast<size_t>(std::find(taken.begin(), taken.end(), false) - taken.begin());
        place = static_cast<int>(left);
        if (left < taken.size())
            taken[left] = true;
    }
    return order;
}

static int Count(const CPlayer &player) {
    return player._slotList.count;
}

void TakePlayers() {
    std::vector<int> order;
    order.swap(g_Order);
    if (!IsActive())
        return;
    CPlayerManager &manager = CPlayerManager::Get();
    CNetGame &game = CNetManager::Get()._game;
    std::vector<CPlayer *> saved, players;
    for (auto *pNode = manager._PlayerList.first; pNode; pNode = pNode->next)
        saved.push_back(pNode->info);
    if (order.empty())
        order = FindOrder(game, saved);
    std::map<uint32_t, CNetUserID> ids;
    for (uint32_t i = 0; i < game._NumPlayers; i++) {
        const CNetPlayer &here = *game.GetPlayerByIndex(i);
        const size_t place = i < order.size() ? static_cast<size_t>(order[i]) : i;
        CPlayer *pPlayer = place < saved.size() ? std::exchange(saved[place], nullptr) : nullptr;
        if (pPlayer) {
            ids.emplace(pPlayer->_playerID._UniqueID, here._UserID);
        } else {
            pPlayer = new CPlayer(&here);
            pPlayer->_slotList.RemoveAll();
        }
        pPlayer->_playerID = here._UserID;
        str::Copy(pPlayer->_playerName, here._szPlayerName, kNameSize);
        pPlayer->_bInGame = true;
        players.push_back(pPlayer);
    }
    manager._PlayerList.RemoveAll();
    for (CPlayer *pPlayer : players)
        manager._PlayerList.Append(pPlayer);
    for (auto *pNode = CScoreManager::Get()._scoreTargetList.first; pNode; pNode = pNode->next)
        if (pNode->info->_type == CScoreTarget::PLAYER) {
            CNetUserID &id = static_cast<CST_Player *>(pNode->info)->_netUserID;
            if (const auto it = ids.find(id._UniqueID); it != ids.end())
                id = it->second;
        }

    bool bChanged = false;
    for (CPlayer *pMissing : saved) {
        if (!pMissing)
            continue;
        pMissing->_playerID = {};
        pMissing->_bInGame = false;
        manager._PlayerList.Append(pMissing);
        manager.TakeOverSlots(*pMissing);
        bChanged = true;
    }
    for (CPlayer *pPlayer : players) {
        CPlayer *pMost = *std::max_element(players.begin(), players.end(), [](const CPlayer *a, const CPlayer *b) { return Count(*a) < Count(*b); });
        if (pPlayer->_bIsSpectator || Count(*pPlayer) || Count(*pMost) < 2)
            continue;
        CSlot *pSlot = pMost->_slotList.last->info;
        pMost->_slotList.Remove(pSlot);
        pPlayer->_cFactionName = pMost->_cFactionName;
        pPlayer->AddSlot(pSlot);
        bChanged = true;
    }
    if (bChanged)
        manager.UpdateAllControlLists();

    // A recording made from here on begins with the save and the session's own list of the players
    for (CNetGame *pGame : {&game, &CNetState::Get()._GameCopy})
        for (const CPlayer *pPlayer : players)
            if (CNetPlayer *pHere = pGame->GetPlayerByUniqueID(pPlayer->_playerID._UniqueID)) {
                std::fill(std::begin(pHere->_SlotID), std::end(pHere->_SlotID), 0xff);
                size_t i = 0;
                for (auto *pNode = pPlayer->_slotList.first; pNode && i < std::size(pHere->_SlotID); pNode = pNode->next)
                    pHere->_SlotID[i++] = CSlotManager::Get().GetIndexFromCRC(pNode->info->_crcSlotName);
            }
}

}  // namespace fswth::coop_save
