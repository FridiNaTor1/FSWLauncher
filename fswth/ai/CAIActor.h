#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/ai/CAIRulesHelper.h"
#include "fswth/ai/threat/CAIThreatTracker.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroID.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/loadsave/CLoadSave.h"

namespace fswth {

enum TAIActionTransitionState : int {
    ATS_BEGINNING, ATS_PROCESSING, ATS_ENDING, ATS_DONE,
};

class CAIActor : public CLoadSave {
public:
    CAIActor(const CAIActor &) = default;
    CAIActor(CRC);
    CAIActor(const char *sLabel);
    virtual ~CAIActor();
    ZeroID GetID();
    CRC GetLabel();
    void SetLabel(CRC);
    virtual void Setup(unsigned short TeamNum);
    virtual void Update(float dt);
    virtual void BeginFrame();
    virtual void EndFrame();
    virtual float CalculateFirepower();
    virtual bool IsHostileTo(int iSide);
    virtual bool IsHostileTo(CAIActor &Actor);
    virtual bool IsCuriousTo(CAIActor &Actor);
    virtual bool TakesFireFrom(CAIActor &Actor, TBulletType bulletType);
    virtual ZeroVector3 GetWorldPos();
    virtual ZeroVector3 GetEyePos(bool bApplyShifting, const bool bDontChangeAnything);
    virtual ZeroVector3 GetFeetPos();
    virtual float GetFOVDistance();
    virtual bool KillActions(bool bRespectAtomic, CAIAction *pSkipAction, bool bRespectLateKill, bool bAllowSP,
            TActionEndReason eAER);
    virtual void FinishLateKillActions();
    virtual void SetHidden(bool h);
    virtual bool IsHidden();
    virtual void Render(ZeroCamera *pCamera);
    virtual void SetVirtual(bool bVirtual, ZeroVector3 *pPos, ZeroVector3 *pV);
    virtual bool PointIsForward(const ZeroVector3 &point, float dotArc, bool bIncludeScanning, bool bGunOnly,
            ZeroVector3 *pRefVec);
    virtual bool HaveLOS(ZeroVector3 &point, const ZeroVector3 *pSourcePos, bool bFat, bool bApplyShifting,
            bool bCheckSmoke);
    virtual bool HasVirtualCover();
    virtual void TweakShootPos(ZeroVector3 &ioTarget, CAIActor *pShooter);
    virtual void VehicleForecast(CVehicle *pVehicle, const ZeroVector3 &areaExtents, const ZeroMatrix &areaMatrix);
    virtual bool PlanningToMove();
    virtual float CalcGuts(const ZeroVector3 &vStart, const ZeroVector3 &vEnd);
    virtual float CalcSafeDistance(float fMaxGuts);
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual CAISoldier *GetSoldierPtr();
    virtual CAITeam *GetTeamPtr();
    virtual CAIVehicle *GetVehiclePtr();
    virtual CAIProp *GetPropPtr();
    virtual CAISquad *GetSquadPtr();
    virtual CAIActionHandle GetClearAction();
    virtual CAIAction *GetClearActionPtr();
    virtual CAIBuddyTeamMoveAction *GetBuddyTeamMovePtr();
    virtual CAISoldierGrenadeAction *GetSoldierGrenadePtr();
    virtual CAIBuddyTeamDragAction *GetBuddyTeamDragPtr();
    virtual bool Threat(CAIThreat &) = 0;
    virtual ZeroVector3 GetTargetPos(ZeroVector3 *pFrom);
    // Leaves behind what GetTargetPos() does, for who would throw the answer away
    virtual void SkipTargetPos(ZeroVector3 *pFrom);
    virtual TAIActionQueueType QueueAction(CAIActionHandle &actionH, TAIActionQueueType queue,
            CAIAction *pDependency, bool bPreQueue);
    void PopAction(TAIActionQueueType queue);
    CAIActionHandle GetAction(TAIActionQueueType queue);
    TAIActionQueueType FindQueue(TAIActionQueueType queueType);
    bool QueueIsVirtual(TAIActionQueueType kQueue);
    TAIActionQueueType FindAction(CAIAction *pAction);
    int GetActionCount(TAIActionQueueType);
    virtual bool IsBusy();
    virtual bool IsBusyAtomic(bool bRecursive);
    virtual bool IsDead();
    virtual bool IsKOd();
    virtual bool IsOut();
    virtual bool IsSurrendered();
    virtual CAITeam *GetTeam();
    virtual CAITeamHandle GetTeamHandle();
    virtual CWeapon *GetWeapon();
    bool IsGroup();
    unsigned short GetSide();
    void SetSide(unsigned short);
    bool IsActive();
    void Active();
    void InActive();
    bool IsFinished(CAIAction *pSkip, TAIActionQueueType queue);
    bool IsSuspended(CAIAction *pSkip);
    void SetT(float);
    float GetT() const;
    float GetFOVDot();
    void SetFOVDot(float);
    void SetInvisible(bool);
    CAIThreatTracker &GetThreatTracker();
    CAIRulesHelper &GetRulesHelper();
    CAIRulesHelper &GetRulesHelperRoot();
    void SetUserFlag(bool);
    bool GetUserFlag() const;
    void SetAfraidOfVehicles(bool);
    bool IsAfraidOfVehicles() const;
    void SetCore(CCore *pCore);
    CCore *GetCore() const;
    bool UsesSquadControls();
    void UpdateHostilityLevel(float fElapsedTime);
    void UpdateStats(float dt);
    virtual uint32_t HashState();
    CAIActor &operator=(const CAIActor &) = default;

    ZeroID _zID;
    CRC _Label;
    float _t;
    unsigned short _Side;
    float _CurFOVDot;
    CCore *_pCore;
    float _fHostilityLevel;
    ZeroList<CAIActionHandle> _ActionQueues[6];
    TAIActionTransitionState _Transition[6];
    CAIThreatTracker _ThreatTracker;
    CAIRulesHelper _RulesHelper;
    union {
        struct {
            unsigned int _bSetupPerformed : 1;
            unsigned int _bActive : 1;
            unsigned int _bVirtual : 1;
            unsigned int _bInvisible : 1;
            unsigned int _bUserFlag : 1;
            unsigned int _bAfraidOfVehicles : 1;
        };
        unsigned int _ActorFlags;
    };
};

bool SortCompareCAIActors(CAIActor *const &a, CAIActor *const &b);
bool SortCompareCAIActors(CCore *const &a, CCore *const &b);

}  // namespace fswth
