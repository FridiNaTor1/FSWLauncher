#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hud_misc/CHUDActorData.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

struct _UFTLCacheStats {
    uint32_t dwSoldierHits;
    uint32_t dwSoldierMisses;
    uint32_t dwVehicleHits;
    uint32_t dwVehicleMisses;
};

struct _UFTLCacheItem {
    CAIActor *lpActor;
    CRC crcTeam;
};

class CHUDActorDataManager {
public:
    enum : int {
        MAX_ACTORS = 64,
    };

    static CHUDActorDataManager &Get();
    void Setup();
    void Cleanup();
    void Update(float dt);
    void PreRender(float dt);
    void ClearAllVisible();
    void MarkActorVisible(CAIActor *pAIActor, CRC);
    const CHUDActorData *FindActorData(const CCore *);
    void RemoveActorData(CHUDActorData *pData);
    void RemoveActorData(CCore *pCore);
    unsigned int GetActorCount() const;
    CHUDActorData *GetActorDataHead() const;
    CHUDActorData *GetActorDataHeadHostile() const;
    CHUDActorData *GetActorDataHeadFriendly() const;
    void ReconArea(const ZeroVector3, float);
    unsigned int GetReconCount() const;
    const CHUDActorReconInfo *GetReconArray() const;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    CHUDActorData *GetActorData(const CCore *pCore);
    CHUDActorData *CreateActorData(CCore *pCore);
    void MarkActorDataVisible(CHUDActorData *pData, CRC);
    void UpdatePlayerSoldiers();
    void UpdateFriendlySoldiers();
    void UpdateFromThreatLists();
    void UpdateTimers(float dt);
    CHUDActorReconInfo *GetReconInfo(const CCore *pCore);
    CHUDActorReconInfo *CreateReconInfo(CCore *pCore);
    void RemoveReconInfo(CHUDActorReconInfo *pInfo);
    void MarkReconInfo(CCore *pCore);
    CHUDActorDataManager(const CHUDActorDataManager &) = default;
    CHUDActorDataManager();
    ~CHUDActorDataManager();
    const CHUDActorData *GetActorDataArray() const;
    CHUDActorDataManager &operator=(const CHUDActorDataManager &) = default;

    CHUDActorData *_pActorDataHead;
    CHUDActorData _ActorData[64];
    unsigned int _Count;
    CHUDActorReconInfo _ReconData[64];
    unsigned int _ReconCount;
};

extern bool g_bHACKShowRangerKills;

}  // namespace fswth
