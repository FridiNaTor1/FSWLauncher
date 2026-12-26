#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/script/CNPCScript.h"

namespace fswth {

class CGroupMemberScript : public CNPCScript {
public:
    virtual void ClearSpawningFlags() override;
    virtual bool IsActive() override;
    void BeginDespawn(CSpawnNode *pNode);
    void BeginDespawn();
    void InstantDespawn();
    void BeginCaptureNode(CSpawnNode *pNode);
    virtual void BeginSpawn(CLocator *pSpawnLocator, CLocator *pLocator, bool bReplacement, bool bPlayVO);
    CRC GetAutoFireteamCRC();
    void SetFireteam(CRC, bool);
    virtual void SetupGoalTree();
    virtual void StartCoverFire(CAIActor *pActor);
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CGroupMemberScript();
    virtual ~CGroupMemberScript();
    virtual CGroupMemberScript *GetGroupMemberScript() override;
    virtual void Kill();
    bool CheckCoverPosition(const ZeroVector3 &vPosition, int iFlags);
    bool PositionClean(const ZeroVector3 &vPos);
    bool PositionClear(const ZeroVector3 &vPos);
    bool PositionNaked(const ZeroVector3 &vPos);
    bool PositionFlanksTarget(const ZeroVector3 &vPos, CAISoldier *pTarget);
    bool PositionIsInLDR(const ZeroVector3 &vPosition);
    bool PositionIsFiringPos(const ZeroVector3 &vPos, const ZeroVector3 &vTarget);
    bool PositionSafeFromTank(const ZeroVector3 &vPos);
    bool PositionInOrderArea(const ZeroVector3 &vPos);
    int FindPathPoint(CPath *pPath, int iSearchFlags);
    int FindClosestPathPoint(CPath *pPath, const ZeroVector3 &vCheckPos, int iSearchFlags);
    int QG_GetUnitCountAtLocation(const ZeroVector3 &vPosition);
    int QG_SizeOfGroup();
    int QG_UnitsCloserToPosition(const ZeroVector3 &vPosition);
    int QG_UnitsFurtherFromPosition(const ZeroVector3 &vPosition);
    int QG_UnitsMoving();
    ZeroVector3 QG_GetAveragePosition();
    CAIActor *QG_GetGroupThreat();
    bool QG_PositionTaken(ZeroVector3, float);
    bool QG_OfficerPresent();
    virtual float GetGutsFactor();
    bool AtMissionArea();
    bool OnMemberDown();
    bool OnSpawn();
    bool OnPreDespawn();
    bool OnDespawn();
    bool OnDoneScoring();
    bool OnDoneCapturing();
    CRC GetParentEncounter();
    void SetParentEncounter(CRC);
    virtual bool IsPreDespawning();
    virtual bool IsDespawning() override;
    virtual bool IsSpawning() override;
    virtual bool IsOfficer() override;
    void SetParentFaction(CRC);
    CRC GetParentFaction();
    CRC GetGroupName();
    CGroup *GetGroup();
    virtual void SetFollow(CCore *pTarget, bool bHumanShield, CRC);
    virtual void SetHold(ZeroVector3 *pTarget, CCore *pLeader);
    virtual bool IsInPosse();
    void SetStateInfo(const char *);
    virtual void FollowOrder();
    virtual CGroupOrder GetCurrentOrder();
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CRC GetSoloFireteamCRC();
    virtual bool MemberDown();
    virtual bool Spawn();
    virtual bool PreDespawn();
    virtual bool Despawn();
    bool OnCaptureNode();

    ZeroVector3 _vDestination;
    CRC _crcParentEncounter;
    CSpawnNode *_pSpawnNode;
    CRC _crcParentFaction;
    bool _bIsPreDespawning;
    bool _bIsDespawning;
    bool _bIsSpawning;
    bool _bIsOfficer;
    bool _bPlaySpawnedVO;
    static CRC crcOnSpawn;
    static CRC crcOnPreDespawn;
    static CRC crcOnDespawn;
    static CRC crcOnDoneScoring;
    static CRC crcOnDoneCapturing;
    static CRC crcOnCaptureNode;
};

}  // namespace fswth
