#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/script/CGroupOrder.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/groupai/membergoals/CMemberGoal.h"

namespace fswth {

class CMemberSoldier : public CGroupMemberScript {
public:
    enum TMemberCurrentCover : int {
        MC_LOW, MC_CORNER, MC_NONE,
    };

    void KillBehavior();
    virtual void SetBehavior(CNPCBehavior *pNewBehavior) override;
    virtual void ChangeBehavior(CNPCBehavior *pNew) override;
    virtual void FollowOrder() override;
    virtual void SetupGoalTree() override;
    virtual void StartCoverFire(CAIActor *pActor) override;
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CMemberSoldier();
    virtual ~CMemberSoldier();
    virtual bool Setup() override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    bool AtMissionArea();
    bool OnIdle();
    bool OnFlanked();
    bool OnGrenadeDetected();
    bool OnEnemyClose();
    bool OnKeepMoving();
    bool OnMoveToSearchArea();
    bool OnDown();
    bool OnFallback();
    bool OnDeathImminent();
    bool OnHACK();
    bool OnStealDespawn();
    bool OnPauseAIUntilIdle();
    virtual float GetGutsFactor() override;
    bool PositionSafeFromThreats(ZeroVector3);
    bool IsUsingEmplacedWeapon();
    virtual void PauseAIUntilIdle() override;
    void UpdateOrder();
    virtual void VehicleForecast(CVehicle *pVehicle, const ZeroVector3 &areaExtents,
            const ZeroMatrix &areaMatrix) override;
    virtual ZeroList<ZeroVector3> *GetStrategicPath() override;
    virtual void SetStrategicAttackDestination(const ZeroVector3 &vAttackDestination) override;
    void InitializeGroupAI();
    virtual bool UpdateGoal();
    bool PositionInAirStrike(const ZeroVector3 &vPos);
    int GetPathNodeByPosition(CPath *pPath, float fCloseDist);
    int GetClosestPathNode(CPath *pPath, const ZeroVector3 &vPos);
    CProjectile *FindNearestHostileGrenade();
    CMemberSoldier::TMemberCurrentCover GetCurrentCover();
    float GetMyLDR();
    CLocator *GetClosestFiringPosition(CPath *pPath, const ZeroVector3 &vTarget);
    CLocator *GetRandomFiringPosition(CPath *pPath, const ZeroVector3 &vTarget);
    void AddGroupThreatsToTracker();
    float GetGrenadeReactionDelay();
    float GetFlankedReactionDelay();
    CAITakeCoverSearchShape GetCoverSearchShape(bool bUseOrderArea, bool bLimitByGuts);
    ZeroVector3 GetCoverSearchCenter(bool bUseOrderArea);
    virtual void SetFollow(CCore *pTarget, bool bHumanShield, CRC) override;
    virtual void SetHold(ZeroVector3 *pTarget, CCore *pLeader) override;
    virtual bool IsInPosse() override;
    CMemberStatus &GetMemberStatus();
    bool FindCoverInArea(ZeroVector3, float, ZeroVector3, ZeroVector3 &);
    bool FindCoverInArea(const ZeroOBB &searchArea, ZeroVector3, ZeroVector3 &);
    void SetupFireSector();
    bool StealSoldier();
    virtual void PauseAI() override;
    virtual void UnpauseAI() override;
    virtual const char *GetDebugName() const override;
    static CLoadSave *LoadSaveCreateInstance();
    virtual int GetLoadSaveTypeID() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    void FleeFromPoint(ZeroVector3);
    virtual bool SeekCoverFromPosition(ZeroVector3, TSearchType, bool, bool, bool, bool);
    virtual bool SeekCoverInDirection(ZeroVector3, ZeroVector3);
    virtual bool SeekCoverAtLocation(ZeroVector3, ZeroVector3, float);
    bool LongDistanceMove(const ZeroVector3 &vDestination);
    void ResetIdleTrigger(float fDelay);
    void ResetDownTrigger();
    void ResetLDRTrigger();
    void ResetKeepMovingTrigger();
    void ResetGrenadeDetectedTrigger();
    void ResetDeathImminentTrigger();
    void ResetFlankedTrigger();
    void UpdateLastTarget();
    virtual bool Idle();
    virtual bool Flanked();
    virtual bool GrenadeDetected();
    virtual bool EnemyClose();
    virtual bool KeepMoving(bool bCheckGuts);
    virtual bool MoveToSearchArea();
    virtual bool Down();
    virtual bool Fallback();
    virtual bool Spawn() override;
    virtual bool StealDespawn();

    CAIActionHandle _hFireSector;
    int _iUpdateGoalCount;
    CTrigger _tDeathImminent;
    CTrigger _tThreat;
    CTrigger _tEnemyProximity;
    CTrigger _tGrenadeDetected;
    CTrigger _tFlanked;
    CTrigger _tBusy;
    CMemberGoal *_pPrimaryGoal;
    bool _bUseGrenades;
    float _fGrenadeReactionDistance;
    float _fEnemyReactionDistance;
    float _fGrenadeReactionDelay;
    float _fFlankedReactionDelay;
    float _fDeathImminentReactionDelay;
    float _fLDRReactionDelay;
    ZeroList<ZeroVector3> _strategicPath;
    ZeroVector3 _vStrategicAttackDestination;
    float _fActionTokens;
    bool _bNewOrder;
    bool _bInitialized;
    CAIActionHandle _hEngaging;
    CAIActionHandle _hAvoidingVehicle;
    CGroupOrder _prePosseOrder;
    CRC _prePosseGroup;
    CMemberStatus _memberStatus;
    CCore *_pLastTarget;
    CTrigger _tDown;
    float _fMaxGroupRadius;
    float _fCoverSearchRadius;
    int _iCurrentPathPoint;
    bool _bFlankWithoutOfficer;
    float _fDeathDetectionTime;
    float _fGrenadeThrowRange;
    float _fInitialGoalUpdateTime;
    static const int _LoadSaveType;
    static CRC crcOnIdle;
    static CRC crcOnFlanked;
    static CRC crcOnGrenadeDetected;
    static CRC crcOnEnemyClose;
    static CRC crcOnKeepMoving;
    static CRC crcOnMoveToSearchArea;
    static CRC crcOnDown;
    static CRC crcOnFallback;
    static CRC crcOnDeathImminent;
    static CRC crcOnHACK;
    static CRC crcOnStealDespawn;
    static CRC crcOnPauseAIUntilIdle;
    static CRC crcUpdateGoal;
};

}  // namespace fswth
