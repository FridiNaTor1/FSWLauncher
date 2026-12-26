#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CEntityScript.h"

namespace fswth {

class CHumanScript : public CEntityScript {
public:
    CHumanScript();
    virtual ~CHumanScript();
    static void SetActive(EntityID, bool);
    virtual void SetActive(bool Activate) override;
    virtual void SetScriptActive(bool Activate);
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual bool IsDespawning();
    virtual bool IsSpawning();
    virtual bool IsOfficer();
    virtual void ClearSpawningFlags();
    virtual void PauseAIUntilIdle();
    TIdlePosture GetIdlePosture();
    TMovePosture GetMovePosture();
    EntityID GetMe();
    float GetSightRange();
    static ZeroVector3 GetPosition(EntityID);
    virtual ZeroVector3 GetPosition() override;
    static ZeroVector3 GetFacing(EntityID);
    virtual ZeroVector3 GetFacing() override;
    int GetSpawnValue();
    int GetSpawnPriority();
    float GetSpawnDelay();
    int GetSpawnNode();
    void SetSpawnInfo(WLDCivilian *pDesc);
    void SetSpawnInfo(WLDSoldier *pDesc);
    virtual void VehicleForecast(CVehicle *pVehicle, const ZeroVector3 &areaExtents, const ZeroMatrix &areaMatrix);
    virtual void SetBehavior(CNPCBehavior *pNewBehavior);
    virtual CCivilianScript *GetCivilianScript();
    virtual CMedicScript *GetMedicScript();
    virtual CGroupMemberScript *GetGroupMemberScript();
    virtual ZeroList<ZeroVector3> *GetStrategicPath();
    virtual void SetStrategicAttackDestination(const ZeroVector3 &vAttackDestination);
    static bool IsVisible(EntityID);
    bool IsVisible();
    static bool IsFiring(EntityID);
    bool IsFiring();
    static bool IsOut(EntityID);
    bool IsOut();
    static bool IsDead(EntityID);
    bool IsDead();
    static bool IsIdle(EntityID);
    bool IsIdle();
    bool IsWithinRadius(ZeroVector3, float);
    bool IsBlocked();
    void SetBlocked(bool bBlocked);
    void SetDead(bool bDead);
    static bool IsTargetThreat(EntityID, EntityID);
    bool IsTargetThreat(EntityID);
    static bool IsTargetKnown(EntityID, EntityID);
    bool IsTargetKnown(EntityID);
    static bool IsTargetUnknown(EntityID, EntityID);
    bool IsTargetUnknown(EntityID);
    static bool IsTargetGone(EntityID, EntityID);
    bool IsTargetGone(EntityID);
    bool LineOfSight(EntityID);
    static bool FindThreat(EntityID, EntityID &, ZeroVector3 &);
    bool FindThreat(EntityID &OutWho, ZeroVector3 &OutPosition);
    static void SetHidden(EntityID, bool);
    void SetHidden(bool bHidden);
    static void SetIdlePosture(EntityID, TIdlePosture, bool);
    void SetIdlePosture(TIdlePosture Posture, bool bForce);
    static void SetPosition(EntityID, ZeroVector3);
    void SetPosition(ZeroVector3, float, TIdlePosture);
    static void SetFacing(EntityID, ZeroVector3);
    void SetFacing(ZeroVector3);
    static void SetFacingAngle(EntityID, float);
    void SetFacingAngle(float Angle);
    void ChangeScript(const char *);
    static void KillAIActions(EntityID);
    void KillAIActions();
    void KillTeamAIActions();
    static void SetInitialPosition(EntityID, ZeroVector3);
    virtual void SetInitialPosition(ZeroVector3);
    static void SetInitialOrientation(EntityID, ZeroVector3);
    virtual void SetInitialOrientation(ZeroVector3);
    void AddToTeam(EntityID, CRC);
    void AddToTeam(CRC);
    void RemoveFromTeam(EntityID);
    void RemoveFromTeam();
    static void SetInvincibility(EntityID, bool);
    void SetInvincibility(bool flag);
    static bool GetInvincibility(EntityID);
    bool GetInvincibility();
    static void SetFOVDot(EntityID, float);
    void SetFOVDot(float d);
    static float GetFOVDot(EntityID);
    float GetFOVDot();
    static void SetAllowAtEaseChange(EntityID, bool);
    void SetAllowAtEaseChange(bool flag);
    static void SetThreatMask(EntityID, int);
    void SetThreatMask(int eMask);
    int GetThreatMask();
    TDamageState GetDamageState();
    void SetDamageState(TDamageState state);
    static bool MoveAndPath(EntityID, CPath *, const float, TMovePosture, TIdlePosture, bool);
    static bool MoveAndPath(EntityID, CLocator *, const float, TMovePosture, TIdlePosture, bool);
    static bool MoveAndPath(EntityID, const char *, const float, TMovePosture, TIdlePosture, bool);
    bool MoveAndPath(const CPath *pPath, const float fOrientation, TMovePosture ePosture,
            TIdlePosture eFinalPosture, bool bThroughDoors, int nStartIndex);
    bool MoveAndPath(ZeroVector3, ZeroVector3, const float, TMovePosture, TIdlePosture, bool);
    bool MoveAndPath(const CLocator *pLocator, const float fOrientation, TMovePosture ePosture,
            TIdlePosture eFinalPosture, bool bThroughDoors);
    bool MoveAndPath(const char *pszLocator, const float fOrientation, TMovePosture ePosture,
            TIdlePosture eFinalPosture, bool bThroughDoors);
    bool StoreRemainingPath(CPath &kPath);
    void AddThreat(EntityID);
    static bool GiveThreat(EntityID, EntityID, EntityID);
    bool GiveThreat(EntityID, EntityID);
    bool MoveToCornerAndFire(bool bAutofire);
    bool Move(const ZeroVector3 &Pos, const ZeroVector3 &FinalFacing, TMovePosture Posture,
            TIdlePosture FinalPosture);
    bool Move(const ZeroVector3 &Pos, float FinalAngle, TMovePosture Posture, TIdlePosture FinalPosture);
    bool Move(const ZeroVector3 &Pos, TMovePosture Posture, TIdlePosture FinalPosture);
    bool SetDirByBase(const ZeroVector3 &base, const ZeroVector3 &dir);
    static bool PointFire(EntityID, const ZeroVector3 &, bool, bool, float, float *, int, bool, bool);
    bool PointFire(const ZeroVector3 &TargetPos, bool bStanding, bool bAutomatic, float delay, float *DotArc,
            int numShots, bool bPathFire, bool bUseRPG);
    static bool SuppressiveFire(EntityID, const ZeroVector3 &, bool, float, int, bool, float, bool);
    bool SuppressiveFire(const ZeroVector3 &TargetPos, bool bAutofire, float fDelay, int numShots, bool bPathFire,
            float fDotArc, bool bUseRPG);
    bool CornerFire(const ZeroVector3 &kTarget, float MinBurstTime, bool bFullAuto, bool bUseRPG, int numShots);
    bool CoverFire(const ZeroVector3 &kTarget, bool bFireAtPath);
    bool LowCoverFire(const ZeroVector3 &kTarget, float MinBurstTime, bool bHoldFire, int numShots, bool bPathFire,
            bool bUseRPG);
    bool ProneFire(const ZeroVector3 &kTarget);
    static bool AimAndThrowGrenade(EntityID, ZeroVector3 &, GRENADE_TYPE);
    bool AimAndThrowGrenade(const ZeroVector3 &kPosition, GRENADE_TYPE GrenadeType);
    bool ThrowGrenade(const ZeroVector3 &kVector, TUISideOffset offset, GRENADE_TYPE GrenadeType);
    ZeroVector3 AimProjectile(const ZeroVector3 &kPosition);
    static void Kill(EntityID, EntityID);
    void Kill(EntityID);
    static void AddWound(EntityID, EntityID, bool);
    void AddWound(CCore *pShooterCore, bool bForceDeath);
    void AddWound(EntityID, bool);
    static void PointAt(EntityID, const ZeroVector3 &, const char *);
    void PointAt(const ZeroVector3 &kPosition, const char *pszSound);
    static bool PlayAnimation(EntityID, const char *, TIdlePosture, const ZeroVector3 *, bool);
    static bool PlayAnimation(EntityID, TTriggerAnim, const ZeroVector3 *, bool);
    bool PlayAnimation(const char *pszAnim, TIdlePosture eEndPosture, const ZeroVector3 *pFacing,
            bool bKillCurrentActions);
    bool PlayAnimation(TTriggerAnim Anim, const ZeroVector3 *pFacing, bool bKillCurrentActions);
    static void PlaySound3D(EntityID, CRC);
    void PlaySound3D(CRC);
    static EntityID FindEntityIDByCRC(CRC);
    static EntityID FindEntityIDByKey(unsigned int);
    static int GetTeam(EntityID);
    static int GetSoundGroup(EntityID);
    static int GetHealth(EntityID);
    CAISoldier &GetSoldier();
    CAISoldier *GetSoldierPtr();
    static void Nuke();
    static void HideAllDummies(CRC);
    static void SetSoundGroup(EntityID, int);
    static void SetHealth(EntityID, int);
    static bool SprayFire(EntityID, ZeroVector3 &, ZeroVector3 &);
    static bool USAroundRay(ZeroVector3, ZeroVector3, float, float);
    static ZeroVector3 GenerateTargetPointFromRay(const ZeroVector3 &rayOrigin, const ZeroVector3 &rayDir);
    static CHumanScript *FindCharacterScriptByID(EntityID);
    static CHumanScript *FindCharacterScriptByCRC(CRC);
    static EntityID FindEntityIDByRole(CAISoldier::TRole eRole, CRC);
    static CAISoldier::TRole CRCToRole(CRC);
    unsigned short GetSide();
    void NeedAid();
    void KillNoAid();
    bool OnAided();
    bool OnTreated();
    bool OnNoAid();
    bool OnInjuredReminder1();
    bool OnInjuredReminder2();
    bool OnInjuredReminder3();
    void InitData();

    bool _bBlocked;
    bool _bDead;
    int _iSpawnValue;
    int _iSpawnNode;
    float _fSpawnDelay;
    int _iSpawnPriority;
    WLDSoldier *_pSoldierWLDInfo;
    WLDCivilian *_pCivilianWLDInfo;
    const char *_pszDisplayName;
    const char *_pszVoice;
};

}  // namespace fswth
