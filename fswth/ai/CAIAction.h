#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/spawning/CAITeamHandle.h"

namespace fswth {

class CAIActionSetup {
public:
    CAIActionSetup(const CAIActionSetup &) = default;
    CAIActionSetup(CAIActor *pActor);
    CAIActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    CAIActionSetup &operator=(const CAIActionSetup &) = default;

    CCore *_pCore;
    CAITeamHandle _TeamHandle;
    unsigned int _ID;
    bool _bVirtual;
};

class CAIActionHandle {
public:
    CAIActionHandle();
    CAIAction *GetPtr();
    void Null();
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    uint32_t HashState() const;

    int _ResourceIndex;
    unsigned int _ID;
};

class CAIAction {
public:
    virtual ~CAIAction();
    unsigned int GetID();
    void AddRef();
    void RemoveRef();
    int GetRefCount();
    CCore *GetCore();
    CAIActor *GetActor();
    CAISoldier *GetSoldier();
    CAIVehicle *GetVehicle();
    CAITeam *GetTeam();
    CAITeamHandle GetTeamHandle();
    virtual TAIActionQueueType GetDefaultQueue();
    void SetVirtual(bool);
    bool IsVirtual();
    bool IsFinished();
    bool IsAtomic();
    bool HasStarted();
    void SetAtomic(bool);
    virtual bool IsMove();
    virtual bool IsFire();
    void SetLateKill(bool);
    bool IsLateKill();
    void SetLateKillDoomed(bool);
    bool IsLateKillDoomed();
    virtual bool PlanningToMove();
    void SetPrequeued(bool);
    bool Init(CAIActionSetup *pSetup);
    virtual bool Begin();
    virtual bool Process(float dt);
    virtual bool End(TActionEndReason kReason);
    virtual void Render(ZeroCamera *pCamera);
    virtual void Suspend();
    virtual void Resume();
    virtual void ChildDied(CAIAction *pAction, TActionEndReason kReason);
    void AddDependency(CAIActionHandle);
    void AddLightweightChild(CAIActionHandle);
    virtual CRC GetTypeName();
    virtual const char *GetDebugName() const;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    virtual bool ClearToMove(CAISoldier *pS);
    virtual CAIFormation *GetTargetFormation();
    virtual CAISoldierPathAction *GetPathAction(CAISoldier *pSoldier);
    virtual CAITeamHaltAction *GetHaltActionPtr();
    virtual CAITeamFireAction *GetTeamFirePtr();
    virtual CAITeamMoveFormationAction *GetTeamMoveFormationPtr();
    virtual CAITeamCoverPortalAction *GetCoverPortalPtr();
    virtual CAITeamCoverWindowAction *GetCoverWindowPtr();
    virtual CAISoldierCoverWindowAction *GetSoldierCoverWindowPtr();
    virtual CAISoldierSelfPreservationAction *GetSelfPreservationPtr();
    virtual CAISoldierFireAction *GetSoldierFirePtr();
    virtual CAISoldierEndFireAction *GetSoldierEndFirePtr();
    virtual CAISoldierPathAction *GetSoldierPathPtr();
    virtual CAISoldierGrenadeAction *GetSoldierGrenadePtr();
    virtual CAIAction *GetClearActionPtr();
    virtual CAIBuddyTeamMoveAction *GetBuddyTeamMovePtr();
    virtual CAIBuddyTeamDragAction *GetBuddyTeamDragPtr();
    virtual CAITeamGetLOSAction *GetTeamGetLOSPtr();
    virtual CAIVehiclePointFireAction *GetVehicleFirePtr();
    virtual CAIVehiclePathAction *GetVehiclePathPtr();
    virtual CAITeamPickupAction *GetTeamPickupPtr();
    virtual CAISoldierMapAction *GetSoldierMapPtr();
    virtual CAISoldierTakeCoverAction *GetTakeCoverPtr();
    virtual CAICivilianSelfPreservationAction *GetCivilianSelfPreservationPtr();
    CAIAction(const CAIAction &) = default;
    CAIAction();
    virtual uint32_t HashState();
    CAIAction &operator=(const CAIAction &) = default;

    unsigned int _ID;
    CCore *_pCore;
    CAITeamHandle _TeamHandle;
    int _RefCount;
    CAIActionHandle _Parent;
    ZeroList<CAIActionHandle> _Dependencies;
    union {
        struct {
            unsigned int _bSetupPerformed : 1;
            unsigned int _bFinished : 1;
            unsigned int _bAtomic : 1;
            unsigned int _bVirtual : 1;
            unsigned int _bLateKill : 1;
            unsigned int _bLateKillDoomed : 1;
            unsigned int _bStarted : 1;
            unsigned int _bPreQueued : 1;
            unsigned int _bSuspendLateKill : 1;
        };
        unsigned int _ActionFlags;
    };
};

}  // namespace fswth
