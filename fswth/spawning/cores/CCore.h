#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/script/CGroupOrder.h"
#include "fswth/spawning/CAITeamHandle.h"

namespace fswth {

class CCoreStats {
public:
    CCoreStats();
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);

    int _iTimesSpawned;
    float _fTimeAlive;
    float _fTimeWithActiveThreats;
    float _fTimeBusy;
    float _fTimeUntilFirstContact;
    float _fTimeSuppressed;
    float _fTimeEngaged;
    float _fTimeEngagedWhileVulnerable;
    float _fTimeEngaging;
    float _fTimeEngagingVulnerableTarget;
    int _iNumMoveOrders;
    int _iNumHotMoveOrders;
    int _iNumFallbackOrders;
    int _iPrecisionShotsAttempted;
    int _iPrecisionShotsHit;
    int _iNumberOfKills;
    int _iTimesCASEVACed;
    bool _bFirstContactMade;
};

class CCore : public CLoadSave {
public:
    enum TCoreState : int {
        CSTATE_INACTIVE, CSTATE_QUEUED, CSTATE_ACTIVE,
    };
    enum CoreType : int {
        CT_UNKNOWN, CT_CIVILIAN, CT_SOLDIER, CT_VEHICLE,
    };

    CCore(const CCore &) = default;
    CCore();
    virtual ~CCore();
    virtual void Initialize();
    virtual void ClearData();
    virtual void UpdateData() = 0;
    virtual CAIActor *CreateEntity() = 0;
    virtual void DestroyEntity() = 0;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CRC GetCoreName() const;
    CCore::CoreType GetCoreType() const;
    CRC GetFactionName() const;
    void SetFactionName(CRC);
    void SetSpawnMatrix(const ZeroMatrix &matrix);
    void SetSpawnPosition(const ZeroVector3 &vPosition);
    ZeroVector3 GetSpawnPosition();
    ZeroVector3 GetSpawnDirection();
    CCore::TCoreState GetCoreState();
    void SetCoreState(CCore::TCoreState coreState);
    void SetLastRootTeam(CAITeamHandle);
    CAITeam *GetLastRootTeam() const;
    void ResetSpawnDelayCounter(float fDelay);
    void ResetSpawnDelayCounter();
    float GetSpawnDelayCounter();
    void UpdateSpawnDelayCounter(float fElapsedTime);
    void SetSpawnEncounterName(CRC);
    CRC GetSpawnEncounterName();
    virtual const char *GetDisplayName();
    int GetSpawnValue();
    int GetSpawnPriority();
    int GetSpawnNode();
    CRC GetSpawnPathName();
    bool IsSpawnNodeMandatory();
    void IncrementDeaths();
    int GetDeaths();
    const CGroupOrder &GetCurrentOrder();
    virtual bool HasGroupAI();
    bool StartsActive();
    int GetRSPIndex();
    void SetRSPIndex(int);
    CGroup *GetGroup();
    virtual void AttachToGroup(CGroup *pGroup);
    virtual void DetachFromGroup();
    virtual void GiveOrder(const CGroupOrder &order);
    virtual void ReplacementCoreCopy(CCore *pCore);
    CAIActor *GetAIActor() const;
    CAISoldier *GetAISoldier() const;
    CAIVehicle *GetAIVehicle() const;
    CSoldier *GetSoldier() const;
    CHuman *GetHuman() const;
    CCivilian *GetCivilian() const;
    CVehicle *GetVehicle() const;
    CScript *GetScript() const;
    CHumanScript *GetHumanScript() const;
    CVehicleScript *GetVehicleScript() const;
    CGroupMemberScript *GetGroupMemberScript() const;
    bool IsSpawningOrDespawning() const;
    CSoundSource *GetSoundSource() const;
    virtual unsigned short GetSide() = 0;
    virtual void SetSide(unsigned short) = 0;
    void SetActor(CAIActor *pNewActor);
    void SetScript(CScript *pNewScript);
    void SanityCheck();
    CCoreStats &GetStats();
    CSoldierStorage *GetStorage();
    void SetCanRearmExplosives(bool);
    bool GetCanRearmExplosives();
    void SetDiedPreviousLevel(bool);
    bool GetDiedPreviousLevel();
    CPlayer *GetControllingPlayer();
    void SetControllingPlayer(CPlayer *);
    CCore &operator=(const CCore &) = default;

    ZeroMatrix _mSpawnMatrix;
    CGroupOrder _currentOrder;
    CAIActor *_pActor;
    CScript *_pScript;
    CSoldierStorage *_pStorage;
    CShadowSoldier *_pShadow;
    CGroup *_pCurrentGroup;
    CPlayer *_pControllingPlayer;
    CCore::CoreType _eType;
    CCoreStats _coreStats;
    CCore::TCoreState _coreState;
    CRC _cEncounterName;
    CRC _cCoreName;
    CRC _cSpawnNodePathName;
    CRC _cFaction;
    int _iSpawnValue;
    int _iSpawnPriority;
    int _iSpawnDestinationNode;
    int _iNumberOfDeaths;
    int _RSPIndex;
    float _fSpawnDelay;
    float _fSpawnDelayCounter;
    bool _bSpawnNodeMandatory;
    bool _bStartsActive;
    bool _bCanRearmExplosives;
    bool _bDiedPreviousLevel;
    CAITeamHandle _LastRootTeam;
    static const int RANDOM_SPAWN_DESTINATION;
};

}  // namespace fswth
