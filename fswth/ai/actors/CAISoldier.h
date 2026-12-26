#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIActor.h"
#include "fswth/ai/CAIFormationManager.h"
#include "fswth/ai/CAIGesticulator.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIOrator.h"
#include "fswth/ai/CAIScanner.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMessages.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/main/Messages.h"
#include "fswth/spawning/CAITeamHandle.h"

namespace fswth {

enum TDamageState : int {
    DMG_NONE, DMG_FLESHWOUND, DMG_IMMOBILE, DMG_AIDED, DMG_DEAD, DMG_COUNT,
};
enum TTweakPoint : int {
    HEAD_TWEAK, GUN_TWEAK,
};

class CFireSectorCone {
public:
    CFireSectorCone();
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    uint32_t HashState();
    float GetDotArc() const;
    void SetDotArc(const float fDotArc);

    ZeroVector3 _Origin;
    ZeroVector3 _CenterV;
    ZeroVector3 _FogV;
    float _FogArc;
    CCore *_pCore;
    union {
        struct {
            unsigned char _bActive : 1;
            unsigned char _bHardSector : 1;
            unsigned char _bCorner : 1;
            unsigned char _bRayOkay : 1;
        };
        unsigned int _Flags;
    };
    float _fDotArc;
};

class CAISoldier : public CAIActor {
public:
    enum TRole : int {
        ROLE_NONE, ROLE_RIFLEMAN, ROLE_GRENADIER, ROLE_AUTORIFLEMAN, ROLE_TEAMLEADER, ROLE_SQUADLEADER, ROLE_COUNT,
    };

    CAISoldier(CRC, CHuman &);
    CAISoldier();
    virtual ~CAISoldier();
    virtual CAISoldier *GetSoldierPtr() override;
    virtual void Setup(CAISoldier::TRole Role, unsigned short TeamNum);
    virtual void Update(float dt) override;
    virtual void Render(ZeroCamera *pCamera) override;
    virtual bool KillActions(bool bRespectAtomic, CAIAction *pSkipAction, bool bRespectLateKill, bool bAllowSP,
            TActionEndReason eAER) override;
    virtual float CalculateFirepower() override;
    void ClearTeamHandle();
    virtual TAIActionQueueType QueueAction(CAIActionHandle &actionH, TAIActionQueueType queue,
            CAIAction *pDependency, bool bPreQueue) override;
    virtual bool Threat(CAIThreat &ioThreat) override;
    virtual ZeroVector3 GetTargetPos(ZeroVector3 *pFrom) override;
    virtual void SkipTargetPos(ZeroVector3 *pFrom) override;
    virtual bool TakesFireFrom(CAIActor &Actor, TBulletType bulletType) override;
    virtual void SetHidden(bool h) override;
    virtual bool IsHidden() override;
    virtual CAITeam *GetTeam() override;
    virtual CAITeamHandle GetTeamHandle() override;
    CAIBuddyTeam *GetBuddyTeam();
    int GetBuddyTeamIndex();
    virtual CAISquad *GetSquad();
    virtual void SetVirtual(bool bVirtual, ZeroVector3 *pPos, ZeroVector3 *pV) override;
    virtual CWeapon *GetWeapon() override;
    virtual void TweakShootPos(ZeroVector3 &ioTarget, CAIActor *pShooter) override;
    void SelfPreservation();
    virtual void VehicleForecast(CVehicle *pVehicle, const ZeroVector3 &areaExtents,
            const ZeroMatrix &areaMatrix) override;
    CRC GetLabel();
    static CLoadSave *LoadSaveCreateInstance();
    virtual int GetLoadSaveTypeID() const override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual CLoadSave::TSaveLoadError IsReadyToSave() override;
    void SetStopPosture(TIdlePosture Posture, bool bRecord, bool bCarryConversion);
    TIdlePosture GetStopPosture();
    void StopImmediately();
    virtual ZeroVector3 GetFeetPos() override;
    virtual ZeroVector3 GetWorldPos() override;
    virtual ZeroVector3 GetEyePos(bool bApplyShifting, const bool bDontChangeAnything) override;
    virtual float GetFOVDistance() override;
    void GetCurrFacing(ZeroVector3 *pOutFacing);
    void SetStopFacing(const ZeroVector3 &Dir);
    ZeroVector3 GetStopFacing();
    bool SetPath(ZeroList<ZeroVector3> &path, TMovePosture move, TIdlePosture idle, const ZeroVector3 &dir,
            bool adjust);
    void GetStopMarker(ZeroVector3 &);
    bool IsIdle(TIdlePosture p);
    bool IsIdle();
    void SetTweakDirection(TTweakPoint tp, ZeroVector3, float);
    ZeroVector3 GetTweakDirection(TTweakPoint);
    void ClearTweakDirection(TTweakPoint);
    virtual bool IsKOd() override;
    virtual bool IsDead() override;
    virtual bool IsSurrendered() override;
    bool DeathQueued();
    CCore *GetFlankedBy();
    TDamageState GetDamageState();
    void SetDamageState(TDamageState state, CCore *pShooterCore, bool bRespectDeathQueue,
            DAMAGE_SCORE_TYPE causeOfDeath);
    CCore *GetQueuedShooter();
    void Talk(const char *, bool, const ZeroVector3 &, bool, CAITeamHandle, float, bool, bool);
    void Talk(const char *, bool, TTriggerAnim, CAITeamHandle, float, bool, bool, ZeroVector3 *);
    bool IsTalking(float);
    bool IsGesticulating(bool);
    void FlushSpeech();
    bool TriggerAnim(TTriggerAnim, float &);
    void ForceCoverage(int);
    int GetForcedCoverage();
    float GetCoverBonus();
    void SetCoverBonus(float);
    float GetCornerCoverDot();
    void SetCornerCoverDot(float);
    virtual bool PointIsForward(const ZeroVector3 &point, float dotArc, bool bIncludeScanning, bool bGunOnly,
            ZeroVector3 *pRefVec) override;
    static bool CloseToPoint(const ZeroVector3 &a, const ZeroVector3 &b, float d);
    virtual bool HaveLOS(const ZeroVector3 &point, const ZeroVector3 *pSourcePos, bool bFat, bool bApplyShifting,
            bool bCheckSmoke, const bool bDontChangeAnything);
    bool HaveSafeShotAt(const ZeroVector3 &targetPos, ZeroVector3 *pSourcePos, bool bSkipLOS,
            TIdlePosture *pFuturePosture);
    void SetFireSectorCone(float dotArc, ZeroVector3, bool);
    void CancelFireSectorCone();
    const CFireSectorCone &GetFireSectorCone();
    bool IsInFireSector(bool bCalcCache, ZeroList<CCore *> **ppOutInFireSectorList, bool bVisionConeOnly,
            const bool bDontChangeAnything);
    int GetStairDepth();
    bool PointReachable(const ZeroVector3 &Point, const ZeroVector3 &From, bool bCrossThresholds, CAISoldier *pSkip,
            ZeroList<ZeroVector3> *pTakenList, float allowedEdgeDistance, bool bDoSoldierProxCheck,
            bool bDoLOSCheck, bool bIgnoreSameTeamSoldiers, float allowedSoldierDistance, bool bAllowStairs);
    ZeroVector3 FindTarget(ZeroVector3 &Target, float Distance, bool bCrossThresholds,
            ZeroList<ZeroVector3> *pTakenList);
    bool FindReachablePoint(ZeroVector3 &Point, float MaxDistance, float SearchIncrement, bool bCrossThresholds,
            ZeroList<ZeroVector3> *pTakenList);
    bool FindReachablePoints(ZeroList<ZeroVector3> &Points, float MaxDistance, float SearchIncrement,
            bool bCrossThresholds, ZeroList<ZeroVector3> *pTakenList);
    bool IsKneeling();
    bool IsProne();
    bool IsStanding();
    bool IsShifting(bool bPreCheck);
    bool IsLeaning();
    bool IsPinned();
    bool IsRecovering();
    bool IsOhCrap();
    bool IsPassing();
    bool IsStretchering();
    bool IsInSpecialPosture();
    bool IsAiding();
    bool IsReloading();
    bool IsDucking();
    bool IsSpecialRushing();
    int GetPostureHeight();
    static int CalcPostureHeight(TIdlePosture kPosture);
    bool InCover(bool bLowerCoverOnly);
    bool FratricideRisk(bool bPostureCheck);
    bool FacingIntoWall();
    static float GetFratricideDot(ZeroVector3 &ourPos, ZeroVector3 &otherPos);
    static bool IsAtEasePosture(TIdlePosture posture);
    bool HaveRoomForProne(ZeroVector3 *, ZeroVector3 *);
    bool IsSecure();
    void Secure();
    void Unsecure();
    bool IsDraggable();
    void SetDraggable(bool);
    void AidedUnsecure();
    bool IsCarrying();
    bool IsDropping();
    bool IsCarried();
    bool IsAboutToDrag();
    void SetTargetShift(const ZeroVector3 &);
    const ZeroVector3 &GetTargetShift();
    bool LineIntersect(ZeroVector3 *pPointA, ZeroVector3 *pPointB);
    bool RayIntersect(ZeroVector3 *pPoint, ZeroVector3 *pRay);
    bool SphereIntersect(ZeroVector3 *pSphereCenter, float radius, ZeroVector3 *pSphereVector);
    bool HotdogIntersect(ZeroVector3 *pStart, ZeroVector3 *pEnd, float radius);
    TIdlePosture ChooseStopPosture(CAIFormationManager::TFormationType formationType, CAICellEdge *pEdge,
            ZeroVector3 &finalPos);
    ZeroVector3 ChooseMoveFacing(CAIManager::ActionData *pData, const ZeroVector3 &vTravelDir);
    ZeroVector3 ChooseTravelDir(CAIManager::ActionData *pData);
    CRC ChooseWaveOffAnimation(TIdlePosture &outQueuePosture);
    TIdlePosture ChooseFiringPosture(bool bForceStand, bool bForceKneel, WEAPON_TYPE *pSearchWeapon, bool bGentle,
            TFiring firingType, bool bAllowProne, bool bPrecision);
    TMovePosture ChooseMovePosture(CAIManager::ActionData *pData);
    TIdlePosture ChooseDuckingPosture(bool bMedCover);
    TMovePosture ChooseSpecialRush(ZeroVector3 &source, ZeroVector3 &dest, ZeroVector3 &target);
    TMovePosture ChooseSpecialRush(ZeroVector3, ZeroVector3, bool *, bool);
    TReloadType ChooseReloadType(bool bDucking, bool bCorner, bool bFlipped);
    float ChooseShotDecayTime();
    void Stun(bool bStunned);
    bool IsStunned();
    void RequestPosture(TIdlePosture);
    CAISoldierSelfPreservationAction *GetSelfPreservationPtr();
    CAISoldierFireAction *GetFirePtr(bool bAllowFinished);
    CAISoldierEndFireAction *GetEndFirePtr();
    CAISoldierGrenadeAction *GetGrenadePtr();
    CAISoldierPathAction *GetPathActionPtr();
    CAISoldierMapAction *GetMapActionPtr();
    CAISoldierTakeCoverAction *GetTakeCoverPtr();
    CAICivilianSelfPreservationAction *GetCivilianSelfPreservationPtr();
    bool TacticalReload(float dt, bool bRespectTimer, bool bForce);
    bool IsSyncing();
    void WakeUp();
    bool ShouldEngage();
    float CalcDesyncTime();
    void SetFireZone(ZeroVector3 &dir);
    bool IsFireZoneActive() const;
    void ClearFireZone();
    CAIObstacle *GetFireZone();
    uint32_t GetGrenadeDetected();
    void SetGrenadeDetected(uint32_t);
    void LogBullet(MBulletDetected &Msg);
    void UpdateCaches(bool bForce);
    bool IsFiring();
    bool IsPrecisionFiring();
    bool Cuddle(const ZeroVector3 &vCuddlePos);
    bool CanDefensiveSuppress();
    void BeginDefensiveSuppression();
    const ZeroVector3 &GetPos();
    CAICell *GetCell();
    CAICellEdge *GetEdge();
    float GetEdgeDistance();
    CAICellmap::TPosCode GetPositionCode();
    float GetCornerDistance();
    unsigned short GetFormationPos();
    void SetFormationPos(unsigned short);
    void SetCurTarget(ZeroVector3 &);
    CHuman *GetSoldier();
    void SetTeam(CAITeamHandle);
    void SetSubmissive();
    void SetDominant();
    void SetDeclining();
    void ClearDeclining();
    bool IsDominant();
    bool IsAvoiding();
    bool IsDeclining();
    bool IsCollidable();
    void NotCollidable();
    void Collidable();
    CAISoldier *GetNeighbour();
    CAIScanner &GetScanner();
    CAIOrator &GetOrator();
    CAIGesticulator &GetGesticulator();
    bool IsSquadLeader();
    bool IsLeader();
    bool CanStartPrecisionFireZoom();
    CAISoldier::TRole GetRole();
    CAISoldier::TRole GetStartingRole();
    static const char *GetRoleKey(CAISoldier::TRole role);
    void SetRole(CAISoldier::TRole);
    bool IsAtEase();
    bool IsMyTurn();
    void MyTurn();
    void NotMyTurn();
    void SetAutoDoors(bool);
    bool IsAutoDoors();
    void SetMoving(bool);
    bool IsMovingAI();
    bool HitByFriendlyFire();
    void SetFriendlyFire(bool);
    void SetScanPermission(bool);
    static void SetGlobalScanPermission(bool);
    static bool HasGlobalScanPermission();
    bool HaveScanPermission();
    bool IsMute();
    void Mute(bool);
    void AddVOStress(float deltaStress);
    float GetVOStress();
    void SetPanicLevel(float);
    bool IsPanicked();
    float GetTeamTime();
    float GetIdleTime();
    void ResetTeamTime();
    bool IsLateMover();
    void SetLateMover(bool);
    bool CanFaceWall();
    void SetCanFaceWall(bool);
    void SetAllowAtEaseChange(bool);
    bool AllowAtEaseChange();
    bool SightingDisallowed();
    void SetSightingAllowed(bool);
    void SetSelfPreservation(bool);
    void SetSelfPreservationLockout(bool);
    bool GetSelfPreservationLockout();
    void SetVirtualCover(bool);
    virtual bool HasVirtualCover() override;
    bool HasShootPermission();
    void SetSafeShooter(bool);
    bool IsSafeShooter() const;
    bool IsPowerShooter();
    void SetPowerShooter(bool);
    bool IsCoward();
    void SetCoward(bool);
    bool IsJuicyTarget();
    void SetJuicyTarget(bool);
    void SetSloppyShooter(bool);
    bool IsSloppyShooter();
    void SetInvisibleToRecon(bool);
    bool IsInvisibleToRecon();
    void SetPlayable(bool);
    bool IsPlayable();
    void SetTempInvincible(bool);
    bool IsTempInvincible();
    void SetInCinematicSpace(bool);
    bool IsInCinematicSpace();
    void SetActingInCinematic(bool b);
    bool IsActingInCinematic();
    float GetCorpseTime();
    ZeroVector3 GetCellCheckOffset();
    void SetCellCheckOffset(const ZeroVector3 &);
    ZeroVector3 GetCellCheckPos();
    bool IsSelfPreserving();
    DAMAGE_SCORE_TYPE GetCauseOfDeath();
    void SetCantEngage(bool);
    bool CantEngage();
    void RejoinTeam();
    bool IsWaitingForTeam();
    bool BoredomAllowed();
    void SetAllowBoredom(bool);
    bool IsBaseVOAllowed();
    void SetAllowBaseVO(bool);
    void SetCanCarryComment(bool);
    bool IsHoldingFire();
    bool IsDefensiveSuppressing();
    CAISoldierFireAction *GetSoldierFireActionPtr();
    bool IsInVehicle();
    bool IsVehicleGunner();
    void SetVehicle(CVehicle *);
    CVehicle *GetVehicle();
    void DeployBipod(bool);
    bool IsBipodDeployed();
    bool HasProjectileWeapon();
    void SetWeaponsFree(bool);
    bool IsWeaponsFree();
    void ShutUp();
    void SetAllowLDR(bool);
    bool IsAllowedLDR();
    void SetStompable(bool);
    bool IsStompable();
    void SetForcePosition(bool);
    bool NeedForcePosition();
    ZeroMsgHandlerResult HandleMsg(MCharacterBulletHit &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MFiredUpon &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MAINoAmmo &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MAILowAmmo &Msg, const ZeroMsgInfo &Info);
    void PredictCollision(ZeroVector3 *pOutV, const ZeroVector3 &reqV);
    bool GetRepellerVector(ZeroVector3 &inAIPos, ZeroVector3 &inAINormal, ZeroVector3 &inAIGoalDir,
            ZeroVector3 &inRepellerPos, ZeroVector3 &outVector);
    bool DynamicAvoid_Update(ZeroVector3 &ioVector, float deltaTime);
    void AtEase(bool bAtEase);
    void SetPrePosture(TIdlePosture posture);
    void Panic();
    void Bored(float dt);
    void Mourn(float dt);
    void DetectProjectiles();
    virtual uint32_t HashState() override;

    ZeroMsgHandler<CAISoldier,MAILowAmmo> _MAILowAmmo;
    ZeroMsgHandler<CAISoldier,MAINoAmmo> _MAINoAmmo;
    ZeroMsgHandler<CAISoldier,MFiredUpon> _MFiredUpon;
    ZeroMsgHandler<CAISoldier,MCharacterBulletHit> _MCharacterBulletHit;
    union {
        struct {
            unsigned int _bDominant : 1;
            unsigned int _bAvoiding : 1;
            unsigned int _bDecliningMove : 1;
            unsigned int _bNoCollision : 1;
            unsigned int _bTakingFire : 1;
            unsigned int _bMyTurn : 1;
            unsigned int _bSecure : 1;
            unsigned int _bAutoDoors : 1;
            unsigned int _bMoving : 1;
            unsigned int _bFriendlyFire : 1;
            unsigned int _bScanPermission : 1;
            unsigned int _bMute : 1;
            unsigned int _bLateMover : 1;
            unsigned int _bNoSighted : 1;
            unsigned int _bCanFaceWall : 1;
            unsigned int _bAllowSelfPreservation : 1;
            unsigned int _bSelfPreservationLockout : 1;
            unsigned int _bAllowAtEaseChange : 1;
            unsigned int _bVirtualCover : 1;
            unsigned int _bSafeShooter : 1;
            unsigned int _bPowerShooter : 1;
            unsigned int _bCoward : 1;
            unsigned int _bJuicyTarget : 1;
            unsigned int _bSloppyShooter : 1;
            unsigned int _bInvisibleToRecon : 1;
            unsigned int _bPlayable : 1;
            unsigned int _bFireZoneActive : 1;
            unsigned int _bTempInvincible : 1;
            unsigned int _bTired : 1;
            unsigned int _bCantEngage : 1;
            unsigned int _bRejoinTeam : 1;
            unsigned int _bAllowBoredom : 1;
            unsigned int _bAllowBaseVO : 1;
            unsigned int _bCanCarryComment : 1;
            unsigned int _bInFireSector : 1;
            unsigned int _bInViewCone : 1;
            unsigned int _bDraggable : 1;
            unsigned int _bStunned : 1;
            unsigned int _bBipodDeployed : 1;
            unsigned int _bWeaponsFree : 1;
            unsigned int _bAllowLDR : 1;
            unsigned int _bStompable : 1;
            unsigned int _bForcePosition : 1;
            unsigned int _bInCinematicSpace : 1;
        };
        uint64_t _Flags;
    };
    char _bActingInCinematic;
    ZeroVector3 _Pos;
    CAICell *_pCell;
    CAICellEdge *_pCellEdge;
    float _EdgeDistance;
    float _CornerDistance;
    ZeroVector3 _CellCheckOffset;
    ZeroVector3 _Facing;
    CAICellmap::TPosCode _PositionCode;
    unsigned short _FormationPos;
    CAITeamHandle _TeamHandle;
    ZeroVector3 _CurTarget;
    ZeroVector3 _LastRequestedFacing;
    int _ForcedCoverage;
    float _CoverBonus;
    float _CornerCoverDot;
    float _LastVehicleClearTimer;
    CAIObstacle *_pFireZone;
    ZeroVector3 _TargetShift;
    CFireSectorCone _FireSectorCone;
    CHuman *_pSoldier;
    CVehicle *_pVehicle;
    TIdlePosture _RequestedPosture;
    CAICellEdge *_pAvoidanceEdge;
    ZeroVector3 _AvoidanceV;
    CAISoldier *_pNeighbour;
    float _NeighbourDistance;
    TIdlePosture _PrePosture;
    ZeroVector3 _VirtualFacing;
    ZeroVector3 _VirtualEyePos;
    CAISoldier::TRole _Role;
    float _IdleCoverTime;
    float _LazyTime;
    float _VOStress;
    float _ReloadTime;
    float _PanicLevel;
    float _TeamTime;
    float _BoredTime;
    float _IdleTime;
    float _DeathTime;
    TDamageState _DeathQueue;
    TDamageState _PreSecure;
    CCore *_pShooterQueue;
    float _CorpseTime;
    uint32_t _GrenadeDetected;
    uint32_t _GetTotalCoverageID;
    uint32_t _SelfPreservationID;
    uint32_t _UnderFireID;
    uint32_t _FireSectorID;
    DAMAGE_SCORE_TYPE _CauseOfDeath;
    ZeroList<CCore *> _InFireSectorList;
    ZeroList<CCore *> _InViewConeList;
    int _SelfPreservationIdleFrames;
    float _DefensiveSuppressionDelay;
    CAIScanner _Scanner;
    CAIGesticulator _Gesticulator;
    CAIOrator _Orator;
    static const int _LoadSaveType;
    static unsigned int _bGlobalScanPermission;
};

CAISoldier::TRole operator+(const CAISoldier::TRole &l, const int &r);
bool IsShiftedPosture(TIdlePosture idle);

extern const float FRATRICIDEARC;
extern const float FRATRICIDEDIST;
extern const float CAISOLDIERFEETEYEDIFF;

}  // namespace fswth
