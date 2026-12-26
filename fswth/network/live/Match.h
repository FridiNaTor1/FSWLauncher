#pragma once
#include "fswth/fwd.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/live_service.h"
#include "fswth/runtime/xbox_types.h"

namespace fswth {

struct XNQOS {
    unsigned int cxnqos;
    unsigned int cxnqosPending;
    XNQOSINFO axnqosinfo[1];
};

class CBlob {
public:
    CBlob(const CBlob &) = default;
    CBlob(unsigned short, void *const);
    CBlob();
    int operator==(const CBlob &) const;
    int IsNull();
    void *const GetData() const;
    void SetData(void *const);
    unsigned short GetLength() const;
    void SetLength(unsigned short);
    CBlob &operator=(const CBlob &) = default;

    unsigned short m_wLength;
    void *m_pvData;
};

class CSession {
public:
    enum : int {
        LEVEL_CRC_INDEX, GAME_TYPE_INDEX, GAME_NAME_INDEX, SETTINGS_INDEX, GAME_VERSION_INDEX, SPECTATOR_SLOTS_INDEX,
        MANUAL_SLOT_SELECTION_INDEX, AUTO_RECYCLE_GAMES_INDEX, STATUS_INDEX, NUM_ATTRIBUTES,
    };
    enum STATE : int {
        STATE_IDLE, STATE_CREATING, STATE_UPDATING, STATE_DELETING, STATE_ACTIVE,
    };
    struct QosQEntry;
    class CSessionQosQ;
    struct QosQEntry {
        XNKID SessionID;
        uint32_t dwStartTick;
        CSession::QosQEntry *pNext;
    };
    class CSessionQosQ {
    public:
        CSessionQosQ();
        void Add(XNKID &SessionID, uint32_t dwStartTick);
        void Remove(XNKID &SessionID);
        void Dequeue();
        const CSession::QosQEntry *Head() const;
        const CSession::QosQEntry *Tail() const;

        CSession::QosQEntry *m_pHead;
        CSession::QosQEntry *m_pTail;
    };

    CSession(const CSession &) = default;
    CSession();
    ~CSession();
    HRESULT Create();
    HRESULT Update();
    HRESULT Delete();
    HRESULT Process();
    void Reset();
    int IsUpdating() const;
    int IsDeleting() const;
    int IsCreating() const;
    int Exists() const;
    int IsListening() const;
    CBlob GetQosResponse();
    void SetQosResponse(CBlob);
    void Listen(int bEnable, uint32_t dwBitsPerSec);
    uint64_t GetLevelCRC();
    void SetLevelCRC(uint64_t Value);
    uint64_t GetGameType();
    void SetGameType(uint64_t Value);
    const unsigned short *GetGameName();
    void SetGameName(const unsigned short *Value);
    uint64_t GetSettings();
    void SetSettings(uint64_t Value);
    uint64_t GetGameVersion();
    void SetGameVersion(uint64_t Value);
    uint64_t GetSpectatorSlots();
    void SetSpectatorSlots(uint64_t Value);
    uint64_t GetManualSlotSelection();
    void SetManualSlotSelection(uint64_t Value);
    uint64_t GetAutoRecycleGames();
    void SetAutoRecycleGames(uint64_t Value);
    uint64_t GetStatus();
    void SetStatus(uint64_t Value);
    void PurgeSessionQ(int fRemoveAll);
    void PurgeSessionQHead();
    HRESULT ProcessStateCreateSession();
    HRESULT ProcessStateUpdateSession();
    HRESULT ProcessStateDeleteSession();
    HRESULT ProcessStateActiveSession();
    void Close();
    void SetupAttributes();
    CSession &operator=(const CSession &) = default;

    uint32_t PublicFilled;
    uint32_t PublicOpen;
    uint32_t PrivateFilled;
    uint32_t PrivateOpen;
    XNKEY KeyExchangeKey;
    XNKID SessionID;
    _XONLINE_ATTRIBUTE m_Attributes[9];
    unsigned short m_strGameName[33];
    CSession::CSessionQosQ m_SessionQosQ;
    int m_bListening;
    CBlob m_QosResponse;
    XONLINETASK_HANDLE__ *m_hSessionTask;
    CSession::STATE m_State;
    int m_bKeyRegistered;
    int m_bUpdate;
    static const uint32_t NO_WAIT;
};

class CQuickMatchQueryResults {
public:
    CQuickMatchQueryResults();
    uint32_t Size();
    CQuickMatchResult &operator[](uint32_t);
    void Clear();
    void Remove(uint32_t i);
    void SetSize(uint32_t);

    CQuickMatchResult v[8];
    uint32_t m_dwSize;
};

class COptiMatchQueryResults {
public:
    COptiMatchQueryResults();
    uint32_t Size();
    COptiMatchResult &operator[](uint32_t);
    void Clear();
    void Remove(uint32_t i);
    void SetSize(uint32_t);

    COptiMatchResult v[16];
    uint32_t m_dwSize;
};

// What a search asks for. Xbox Live's servers compared that; the queries do it here with the whole list.
struct CMatchAttributes {
    bool Fits(const live_service::Game &game) const;

    uint64_t LevelCRC, AutoRecycleGames, ManualSlotSelection, SpectatorSlots, Settings, GameVersion, GameType, Status;
};

class CQuickMatchQuery {
public:
    enum STATE : int {
        STATE_IDLE, STATE_RUNNING, STATE_PROBING_CONNECTIVITY, STATE_PROBING_BANDWIDTH, STATE_DONE,
    };

    CQuickMatchQuery();
    ~CQuickMatchQuery();
    HRESULT Process();
    void Cancel();
    void Clear();
    int Done() const;
    int Succeeded() const;
    HRESULT Query(uint64_t LevelCRC, uint64_t Status, uint64_t GameVersion, uint64_t GameType);
    int IsRunning() const;
    int IsProbing() const;
    HRESULT Probe();

    CQuickMatchQueryResults Results;
    const XNADDR *m_rgpXnAddr[8];
    const XNKID *m_rgpXnKid[8];
    const XNKEY *m_rgpXnKey[8];
    XNQOS *m_pXnQos;
    CQuickMatchQuery::STATE m_State;
    HRESULT m_hrQuery;
    XONLINETASK_HANDLE__ *m_hSearchTask;
    CMatchAttributes _Wanted;
    XNQOSINFO _Probes[8];
};

class COptiMatchQuery {
public:
    enum STATE : int {
        STATE_IDLE, STATE_RUNNING, STATE_PROBING_CONNECTIVITY, STATE_PROBING_BANDWIDTH, STATE_DONE,
    };

    COptiMatchQuery();
    ~COptiMatchQuery();
    HRESULT Process();
    void Cancel();
    void Refresh();
    void Clear();
    int Done() const;
    int Succeeded() const;
    HRESULT Query(uint64_t LevelCRC, uint64_t AutoRecycleGames, uint64_t ManualSlotSelection,
            uint64_t SpectatorSlots, uint64_t Settings, uint64_t GameVersion, uint64_t GameType, uint64_t Status);
    int IsRunning() const;
    int IsProbing() const;
    HRESULT Probe();

    COptiMatchQueryResults Results;
    const XNADDR *m_rgpXnAddr[16];
    const XNKID *m_rgpXnKid[16];
    const XNKEY *m_rgpXnKey[16];
    XNQOS *m_pXnQos;
    COptiMatchQuery::STATE m_State;
    HRESULT m_hrQuery;
    XONLINETASK_HANDLE__ *m_hSearchTask;
    CMatchAttributes _Wanted;
    XNQOSINFO _Probes[16];
    bool _bRefreshing;
};

extern const char *g_MatchURLs[3];

}  // namespace fswth
