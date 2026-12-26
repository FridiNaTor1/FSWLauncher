#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/network/CNetPlayer.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

struct CSlotManager {
    static CSlotManager &Get();
    void Initialise(CRC);
    void SetMyPriorities();
    unsigned char GetIndexFromCRC(CRC);
    CRC GetCRCFromIndex(unsigned char index);
    CSlotManager(const CSlotManager &) = default;
    CSlotManager();
    ~CSlotManager() = default;
    CSlotManager &operator=(const CSlotManager &) = default;

    CRC _levelName;
    CRC _slotsNames[33];
    unsigned char _slotCount;
};

struct CUIPlayer {
    CUIPlayer(const CUIPlayer &) = default;
    CUIPlayer();
    ~CUIPlayer();
    bool IsReady();
    int GetTicketCount();
    wchar *GetPlayerName();
    unsigned char GetAcquiredSlot(int index);
    int GetAssignedSlotCount();
    unsigned char GetNextAvailableSlotID();
    void AssignSlot(unsigned char iID);
    CUIPlayer &operator=(const CUIPlayer &) = default;

    CNetUserID _playerID;
    CRC _factionName;
    int _slotCount;
    bool _bIsReady;
    bool _bHasFlag;
    wchar _playerName[kNameSize];
    unsigned char _slotPriorites[4];
    unsigned char _acquiredSlots[4];
    bool _bIsSpectator;
    uint32_t _rank;
};

class CUIPlayerManager {
public:
    static void Initialise();
    static void Cleanup();
    static CUIPlayerManager &Get();
    void SetUpdateFlag(bool);
    void SetLevelName(CRC);
    void SetSinglePlayerLevelName(CRC);
    void InitPlayerList();
    void UpdateLocalPriorities();
    void UpdateSlotAllotment();
    void Update();
    CUIPlayer &GetLocalPlayer();
    int GetPlayerIndex(CUIPlayer *pPlayer);
    CUIPlayer *GetPlayerArray();
    CUIPlayer &GetPlayer(uint32_t index);
    CRC GetMyFactionName();
    void SetMyFactionName(CRC);
    void FreeAllMySlots();
    int GetMySlotCount();
    void AddToMySlots(unsigned char slotIdx);
    void RemoveFromMySlots(unsigned char slotIdx, bool bEvenOptional);
    void ToggleMySlot(unsigned char slotIdx);
    bool IsSlotSelected(unsigned char slotIdx);
    bool HasEverybodyHereSlots();
    bool IsSlotTaken(unsigned char slotindex);
    bool IsSlotTakenByMe(unsigned char slotindex);
    const wchar *GetSlotStatus(unsigned char slotIdx);
    const wchar *GetSpectatorSlotStatus(uint32_t index);
    bool IsSpectatorFactionMine(uint32_t index);
    void ToggleSpectatorSlot();
    int GetAvailableSpectatorSlots();
    int GetPlayerCount();
    int GetPlayerWithFactions();
    const wchar *GetPlayerGamerTag(int index);
    bool IsSelectionComplete();
    void AddTriggers();
    void AddTrigger(CRC);
    void RemoveTrigger(CRC);
    void RemoveAllTriggers();
    void ApplyTriggers();
    bool GetManualSlotSelection() const;
    void SetManualSlotSelection(bool);
    bool HasPrioritiesChanged() const;
    void SetPrioritiesChanged(bool);
    void AssignSlots();
    bool PlayerSlotsDistributed();
    int CalcMinSlotAssignement();
    bool IsGameAborted();
    bool HasHostEnded();
    void SetHostEnded(bool flag);
    bool IsSquadControls();
    void SetSelectedPlayersUserID(const CNetUserID &);
    const CNetUserID &GetSelectedPlayersUserID();
    void RemoveExtraPlayers();
    bool IsPlayersWithSlotsReady();
    bool HasFactionOrSlots();
    void SetShowOptionalSlots(bool);
    bool GetShowOptionalSlots();
    ZeroColor GetFactionColor(int index);
    CUIPlayerManager(const CUIPlayerManager &) = default;
    CUIPlayerManager();
    ~CUIPlayerManager();
    void AddPlayerInfo(CNetPlayer &netplayer);
    int GetAllotedSlotCount(CNetPlayer &player);
    int GetPrioritySlotCount(CNetPlayer &player);
    void CheckForPlayerChange();
    CUIPlayerManager &operator=(const CUIPlayerManager &) = default;

    CUIPlayer _players[8];
    CNetUserID _selectedPlayersUserID;
    unsigned int _playerCount;
    ZeroList<CRC> _triggers;
    CRC _levelName;
    CRC _currentfactionCRC;
    bool _spectatorVisibleFlag;
    bool _manualSlotSelectionFlag;
    bool _recycleGamesFlag;
    bool _bShowOptionalSlots;
    bool _bUpdate;
    bool _bManualSlotSelection;
    bool _bPrioritiesChanged;
    bool _bHasHostEnded;
    static CUIPlayerManager *s_playerManager;
};

class CPlayerManager {
public:
    CPlayerManager(const CPlayerManager &) = default;
    CPlayerManager();
    ~CPlayerManager();
    static CPlayerManager &Get();
    void Cleanup();
    void InitializePlayerData(CNetGame &netGame);
    void UpdateAllControlLists();
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    const ZeroList<CPlayer *> &GetPlayerList();
    CPlayer *GetPlayer(CSlot *pSlot);
    CPlayer *GetPlayer(uint32_t iNetUniqueID);
    CPlayer *GetPlayer(const CNetUserID &netUserID);
    CPlayer *GetPlayer(const CNetPlayer *pNetPlayer);
    void PlayerDisconnected(uint32_t iUniqueID);
    bool SlotTaken(CSlot *pSlot);
    CPlayer *GetLocalPlayer();
    bool IsSquadControls();
    void SetSpectatorFactionName(CRC);
    CRC GetSpectatorFactionName() const;
    const ZeroList<CCore *> &GetSpectatorControlList();
    const ZeroList<CCore *> &GetViewableCoreList(bool bIsSpectator);
    void ReassignCoopSlots();
    bool AbortConditionsMet(const CPlayer *pDroppedPlayer);
    void DespawnSlot(CSlot *pSlot);
    bool PlayerSlotsDistributed();
    int CalcMinSlotAssignement();
    void ReassignSlots();
    void TakeOverSlots(CPlayer &dropped);  // not in the original
    void UpdateSpectatorControlList();
    void AddPlayer(CNetPlayer *pNetPlayer);
    CPlayerManager &operator=(const CPlayerManager &) = default;

    ZeroList<CPlayer *> _PlayerList;
    // Whom a player watches who waits for his next man
    mutable local_players::PerPlayer<CRC> _spectatorFactionCRC;
    local_players::PerPlayer<ZeroList<CCore *>> _SpectatorControlList;
    bool _bAutomaticSlotSelection;
};

class CPlayer {
public:
    CPlayer(const CPlayer &) = default;
    CPlayer(const CNetPlayer *pNetPlayer);
    CPlayer();
    ~CPlayer();
    bool HasSlot(CSlot *pSlot);
    void AddSlot(CSlot *pSlot);
    void ClearSlotList();
    CSlot *GetNextAvailableRequestedSlot();
    const CNetUserID &GetNetUserID() const;
    CRC GetFaction() const;
    const wchar *GetPlayerName() const;
    int GetTicketCount();
    const ZeroList<CCore *> &GetControlledCoreList();
    const ZeroList<CSlot *> &GetSlotList();
    bool IsSpectator() const;
    void SetInGame(bool);
    bool IsInGame() const;
    void SetHasFlag(bool);
    bool GetHasFlag() const;
    void UpdateControlledCoreList();
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    CPlayer &operator=(const CPlayer &) = default;

    unsigned char _slotPriorites[4];
    CNetUserID _playerID;
    ZeroList<CSlot *> _slotList;
    ZeroList<CCore *> _controlledCoreList;
    CRC _cFactionName;
    wchar _playerName[kNameSize];
    bool _bHasFlag;
    bool _bIsSpectator;
    bool _bInGame;
};

inline CRC SPECTATOR_FACTION("SpectatorFaction");
extern CSlotManager g_SlotManager;

}  // namespace fswth
