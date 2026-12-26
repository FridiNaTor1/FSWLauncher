#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIActor.h"
#include "fswth/ai/CAIFormationManager.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/threat/CAIThreatPool.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/spawning/CAITeamHandle.h"

namespace fswth {

class CAITeam : public CAIActor {
public:
    CAITeam(const CAITeam &) = default;
    CAITeam(CRC);
    CAITeam(const char *sLabel);
    virtual ~CAITeam();
    virtual CAITeam *GetTeamPtr() override;
    virtual void Setup(unsigned short TeamNum) override;
    virtual void Update(float dt) override;
    virtual void Render(ZeroCamera *pCamera) override;
    virtual bool KillActions(bool bRespectAtomic, CAIAction *pSkipAction, bool bRespectLateKill, bool bAllowSP,
            TActionEndReason eAER) override;
    virtual bool IsBusyAtomic(bool bRecursive) override;
    virtual void BeginFrame() override;
    virtual void EndFrame() override;
    virtual float CalculateFirepower() override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual CLoadSave::TSaveLoadError IsReadyToSave() override;
    virtual bool Threat(CAIThreat &ioThreat) override;
    virtual bool IsHostileTo(CAIActor &Actor) override;
    void AddSoldier(CAISoldier &Soldier, bool bMakeLeader);
    void SpecifyBuddyTeams(CAIBuddyTeam *, CAIBuddyTeam *);
    static void SwapSoldiers(CAITeam *pTeamA, CAITeam *pTeamB, CAISoldier *pSoldierA, CAISoldier *pSoldierB);
    TCoverage GetLowestCoverage(ZeroVector3 *pAttackerPos);
    CAITeamHandle FindHandle();
    ZeroList<CCore *> &GetSoldiers();
    int GetSoldiersDeep(CCore **lplpOutList, int bufSize, int startIndex);
    void GetSoldiersDeep(ZeroList<CCore *> &outList, bool bAppend);
    int GetSoldierCount(bool bDeep);
    CAISoldier *GetLeader();
    virtual CAITeam *GetParent();
    virtual CAISquad *GetSquad();
    virtual void SetSquad(CAISquad *pSquad);
    CAITeamAvoider *GetTeamAvoider(bool &bOutReady);
    void SetLeader(CAISoldier *pLeader);
    CAIBuddyTeam *GetBuddyTeam(int);
    CAISoldier *GetNeighbour(CAISoldier *pSoldier, float &outDistance);
    void SetLastFormationType(CAIFormationManager::TFormationType);
    CAIFormationManager::TFormationType GetLastFormationType();
    void SetLastFormationTarget(ZeroVector3);
    ZeroVector3 GetLastFormationTarget();
    void SetLastFormationDir(ZeroVector3);
    ZeroVector3 GetLastFormationDir();
    ZeroVector3 GetCentroid();
    void SetStopFacingDeep(ZeroVector3 &dir);
    void AddVOStressDeep(float deltaStress);
    void SetSelfPreservationLockoutDeep(bool bLockout);
    void SetSelfPreservationDeep(bool bAllow);
    CAIThreatPool *GetThreatPool();
    bool IsAllowedFireOrders();
    void SetAllowedFireOrders(bool);
    bool IsAllowedOrders();
    void SetAllowedOrders(bool);
    CFireSectorCone *GetFireSectorCones(int &);
    void SetTempInvincibleDeep(bool bTemp);
    void SetWeaponsFreeDeep(bool bWF);
    void SetAllowLDRDeep(bool bLDR);
    void SetFOVDotDeep(float fFOVDot);
    bool HaveFavouredArc(bool bDeep);
    bool IsBusyDeep();
    bool IsIdleDeep();
    bool IsSelfPreservingDeep();
    bool IsUnderFireDeep();
    bool IsSuppressedDeep();
    bool IsInPostureDeep(TIdlePosture posture);
    bool IsOutOfAmmoDeep();
    bool IsFiringDeep(bool *pbOutSuppressing);
    bool HasFiringActionDeep();
    bool IsFinishedDeep(CAIAction *pSkip, TAIActionQueueType queue);
    bool IsMovingDeep();
    bool AllCarryingDeep();
    bool IsCarryingDeep();
    bool IsDefensiveSuppressingDeep();
    bool IsHoldingFireDeep();
    bool IsAllHoldingFireDeep();
    bool IsFireZoneActiveDeep();
    bool IsInCoverDeep(bool bAllowPartial);
    bool IsBusySpawnActionsDeep();
    void AddThreatRefDeep(CAIThreat &threat);
    virtual CAITeam *GetRoot();
    virtual bool IsOut() override;
    void SetPriorityTarget(CAIActor *);
    CAIActor *GetPriorityTarget();
    bool IsInventoryFullySplit();
    CAITeamFireAction *GetFireActionPtr();
    CAITeamHaltAction *GetHaltActionPtr();
    CAITeamCoverPortalAction *GetCoverPortalActionPtr();
    CAITeamMoveFormationAction *GetMoveFormationActionPtr();
    CAITeamGetLOSAction *GetGetLOSActionPtr();
    CAITeamPickupAction *GetPickupActionPtr();
    void GetAllCoverPortalActions(ZeroList<CAIActionHandle> &outList);
    void GetAllCoverWindowActions(ZeroList<CAIActionHandle> &outList);
    void CalcDirAtPos(ZeroVector3 &outExternalDir, ZeroVector3 &outInternalDir, ZeroVector3, CAICellmap::TPosCode *,
            CAICellEdge *, CAICellmap::TPosCode *);
    void CalcDirAtLoc(ZeroVector3 &outExternalDir, ZeroVector3 &outInternalDir, ZeroVector3 *pNearestCorner,
            CAICellEdge *pEdge, CAICellmap::TPosCode posCode, ZeroVector3);
    bool Split(bool bPseudo);
    virtual void Regroup();
    int ComputeBuddyTeamSize(int kBuddyTeam);
    bool IsSplit();
    bool IsPseudoSplit();
    bool IsFullySplit();
    bool IsStandGround();
    void StandGround();
    void DontStandGround();
    void ResetFormationPositions();
    void CuddleCheck(const ZeroList<ZeroVector3> &kPositions);
    CAISoldier *FindSoldierByFormationPos(unsigned short inFormationPos);
    CAISoldier *FindSoldierByRole(CAISoldier::TRole Role, bool bDeep);
    CAISoldier *FindSoldierByStartingRole(CAISoldier::TRole Role, bool bDeep);
    bool InFormation(CAIFormationManager::TFormationType type);
    bool IsSingleFile(const ZeroVector3 &Ray, const CAIFormation *pFormation);
    bool HaveRoomForFullTeamFire(const ZeroVector3 &vConeOrigin, const ZeroVector3 &vConeDir);
    void ChooseFacing(ZeroVector3 *outFacingArray, int &ioArrayLen, ZeroVector3 *pTarget,
            CAICellmap::TPosCode *pPosCode, CAICellEdge *pDestEdge);
    void ValidateFacings(CAICellmap::TPosCode *pPosCode);
    void SetPorcupineFacings();
    void PushFormation(CAIFormation &formation);
    bool PopFormation(CAIFormation &outFormation);
    bool ChooseDownrange(const ZeroVector3 &vDir, const ZeroVector3 &vOrigin, const CAIFormation *pFormation,
            int iNumShootersDesired, ZeroList<CCore *> &outDownRange, ZeroList<CCore *> &outDefensive,
            bool *pOutCorner, ZeroVector3 *pOutCornerTarget, ZeroVector3 *pOutCornerOrigin);
    CAISoldier *RayIntersect(ZeroVector3 *pPoint, ZeroVector3 *pRay, CAISoldier *pSkipSoldier);
    CAISoldier *SphereIntersect(ZeroVector3 *pSphereCenter, float radius, ZeroVector3 *pSphereVector,
            CAISoldier *pSkipSoldier);
    CAISoldier *HotdogIntersect(ZeroVector3 *pStart, ZeroVector3 *pEnd, float radius, CAISoldier *pSkipSoldier);
    void RemoveSoldier(CAISoldier *pSoldier, bool bPromote, bool bSkipSanity, bool bRestructuring);
    int GetTeamIndex();
    bool IsAlpha();
    bool IsBravo();
    bool IsCharlie();
    bool IsDelta();
    bool IsBuddyTeam();
    bool IsTalking(float comparePriority);
    CAITeam *GetOtherTeam();
    void ChooseLeader();
    bool FinishingMove();
    CAISoldier::TRole LowestRank(CAISoldier::TRole CheckFrom);
    CAISoldier::TRole HighestRank(CAISoldier::TRole CheckFrom);
    void HoldFire();
    void FreeFire();
    bool IsHoldFire();
    void NoFreeFire();
    bool TookCoverRecently();
    void TakingCover();
    void NotTakingCover();
    ZeroVector3 FindTarget(CAISoldier *pSoldier);
    void SetPeeking(bool);
    bool AllowPeeking();
    void SetScanPermission(bool p);
    CAISoldier *RandomMember(ZeroList<CCore *> *pExcludeList);
    bool HaveImmobile();
    bool IsSlowDesynced();
    void SlowSync(float);
    bool IsSuppressing();
    CInventory *GetInventory();
    void SetInventory(CInventory *, bool);
    void SetHUDTeamData(HUDTeamData *);
    HUDTeamData *GetHUDTeamData() const;
    void ForceDuck();
    bool HasSAW(bool bDeep);
    bool HaveBuddiesMoved();
    void SetBuddiesMoved(bool b);
    void UpdateFullySplit();
    void SyncForMove(TMovePosture MovePosture);
    bool IsSyncedForMove();
    bool IsSyncing();
    void DeltaMoveActionDepth(int d);
    void SetMoveActionDepth(int s);
    bool IsEnRoute();
    void SanityCheck();
    bool HasFireSectorConeDeep();
    bool IsIgnoringVehicles();
    void SetIgnoringVehicles(bool);
    CAISoldier *InvalidDefaultFacing(CAISoldier *pSoldier, ZeroVector3 &facing);
    void GatherFireSectorCones();
    void UpdateVO(float dt);
    void UpdateCuddle(float dt);
    CAITeam &operator=(const CAITeam &) = default;

    ZeroList<CCore *> _Soldiers;
    CCore *_pLeaderAI;
    CAISquad *_pSquad;
    CAIBuddyTeam *_pBuddyTeams[2];
    float _DistanceMatrix[5][5];
    int _MoveActionDepth;
    float _SlowDesyncTimeLeft;
    float _CuddleTime;
    ZeroList<ZeroVector3> _CuddleSpots;
    ZeroVector3 _LastFormationTarget;
    ZeroVector3 _LastFormationDir;
    CAIFormationManager::TFormationType _LastFormationType;
    CAIThreatPool _ThreatPool;
    CFireSectorCone _FireSectorCones[5];
    CAIActor *_pPriorityTarget;
    TIdlePosture _SyncIdle;
    bool _bMoved[5];
    CInventory *_pInventory;
    HUDTeamData *_pHUDTeamData;
    ZeroList<CAITeamHandle> _TeamsGreeted;
    float _TimeAwayFromAlpha;
    float _TimeAwayFromBravo;
    float _TimeAwayFromCharlie;
    float _TimeAwayFromDelta;
    float _VOCheckTime;
    union {
        struct {
            unsigned int _bSynced : 1;
            unsigned int _bSyncing : 1;
            unsigned int _bSplit : 1;
            unsigned int _bStandGround : 1;
            unsigned int _bHoldFire : 1;
            unsigned int _bNoFreeFire : 1;
            unsigned int _bTookCover : 1;
            unsigned int _bAllowPeeking : 1;
            unsigned int _bAllowFireOrders : 1;
            unsigned int _bAllowOrders : 1;
            unsigned int _bBuddiesMoved : 1;
            unsigned int _bIgnoreVehicles : 1;
            unsigned int _bFullySplit : 1;
            unsigned int _bOwnInventory : 1;
        };
        unsigned int _Flags;
    };
};

}  // namespace fswth
